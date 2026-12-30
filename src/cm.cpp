#include <amw/cm/cm.hpp>
#ifdef AMW_CM_LOGGING
#include <amw/log/log.hpp>
#else
#define AMW_LOG_DEBUG(...) ((void)0)
#define AMW_LOG_WARN(...) ((void)0)
#define AMW_LOG_ERROR(...) ((void)0)
#endif
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace amw::cm {
namespace {
thread_local const void *active_runtime = nullptr;
bool ipv4(const std::string &address) {
    size_t begin = 0;
    for (int part = 0; part != 4; ++part) {
        const auto end = address.find('.', begin);
        const auto length = (end == std::string::npos ? address.size() : end) - begin;
        if (!length || length > 3 || (length > 1 && address[begin] == '0'))
            return false;
        unsigned value = 0;
        for (size_t i = begin; i != begin + length; ++i) {
            if (address[i] < '0' || address[i] > '9')
                return false;
            value = value * 10 + unsigned(address[i] - '0');
        }
        if (value > 255 || ((part == 3) != (end == std::string::npos)))
            return false;
        begin += length + 1;
    }
    return true;
}
}
TransportConfig apply_network_options(TransportConfig config, const NetworkOptions &options) {
    if (options.interface_address)
        config.interface_address = *options.interface_address;
    if (options.peers)
        config.peers = *options.peers;
    if (!config.interface_address.empty() && !ipv4(config.interface_address))
        throw std::invalid_argument("invalid network interface IPv4: " + config.interface_address);
    for (const auto &peer : config.peers)
        if (!ipv4(peer))
            throw std::invalid_argument("invalid network peer IPv4: " + peer);
    return config;
}
class Endpoint {
  public:
    struct Item {
        Sample sample;
        SampleInfo info;
        size_t bytes;
    };
    Event event;
    Receive receive;
    bool publication{false}, accepting{false};
    std::thread worker;
    std::atomic<uint64_t> generation{0};
    const void *owner{};
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::deque<Item> queue;
    Metrics count;
    void receive_error(uint64_t source, const std::string& detail) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!accepting || source != generation) return;
        ++count.receive_failed;
        count.last_error = detail.substr(0, 512);
    }
    std::shared_ptr<Writer> writer;
    std::shared_ptr<Reader> reader;
    Result enqueue(Sample sample, SampleInfo info, uint64_t source) {
        size_t bytes{};
        try {
            if (!sample || !event.validate(sample.get()))
                return {Code::invalid_sample, event.key};
            bytes = event.size(sample.get());
        } catch (...) {
            return {Code::invalid_sample, event.key};
        }
        std::lock_guard<std::mutex> lock(mutex);
        if (source != generation) return {Code::not_running, event.key};
        ++count.submitted;
        if (!accepting) {
            ++count.rejected;
            return {Code::not_running, event.key};
        }
        if (bytes > event.policy.queue_bytes) {
            ++count.rejected;
            return {Code::invalid_sample, "sample exceeds queue byte budget"};
        }
        auto full = [&] {
            return queue.size() >= event.policy.queue_samples ||
                   bytes > event.policy.queue_bytes - count.queued_bytes;
        };
        if (full() && !event.policy.discard_oldest) {
            ++count.rejected;
            return {Code::queue_full, event.key};
        }
        while (full() && !queue.empty()) {
            count.queued_bytes -= queue.front().bytes;
            queue.pop_front();
            ++count.replaced;
        }
        queue.push_back({std::move(sample), info, bytes});
        count.queued_bytes += bytes;
        ++count.accepted;
        if (!publication)
            ++count.received;
        count.queue_high_water = std::max<uint64_t>(count.queue_high_water, queue.size());
        count.queue_bytes_high_water = std::max(count.queue_bytes_high_water, count.queued_bytes);
        if (queue.size() == 1) changed.notify_one();
        return {};
    }
    void request_stop() {
        std::lock_guard<std::mutex> lock(mutex);
        accepting = false;
        count.rejected += queue.size();
        queue.clear();
        count.queued_bytes = 0;
        changed.notify_all();
    }
    void launch() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            accepting = true;
            if (publication) ++generation;
        }
        worker = std::thread([this] { work(); });
    }
    void work() {
        active_runtime = owner;
        for (;;) {
            Item item;
            {
                std::unique_lock<std::mutex> lock(mutex);
                changed.wait(lock, [&] { return !accepting || !queue.empty(); });
                if (!accepting)
                    break;
                item = std::move(queue.front());
                queue.pop_front();
                count.queued_bytes -= item.bytes;
            }
            if (publication) {
                Result result;
                try {
                    result = writer->write(item.sample.get());
                } catch (...) {
                    result = {Code::transport_error, "binding threw"};
                }
                std::lock_guard<std::mutex> lock(mutex);
                if (result)
                    ++count.sent;
                else {
                    ++count.send_failed;
                    count.last_error = result.detail.substr(0, 512);
                    if (count.send_failed == 1 || (count.send_failed & (count.send_failed - 1)) == 0)
                        AMW_LOG_WARN("cm.send", "endpoint=" << event.key << " topic=" << event.topic
                            << " failures=" << count.send_failed << " detail=" << result.detail);
                }
            } else {
                bool ok = true;
                std::string error;
                try {
                    receive(std::move(item.sample), item.info);
                } catch (const std::exception& ex) {
                    ok = false;
                    error = ex.what();
                } catch (...) {
                    ok = false;
                    error = "receive callback threw a non-standard exception";
                }
                std::lock_guard<std::mutex> lock(mutex);
                if (ok)
                    ++count.delivered;
                else {
                    ++count.callback_failed;
                    count.last_error = error.substr(0, 512);
                    if (count.callback_failed == 1 || (count.callback_failed & (count.callback_failed - 1)) == 0)
                        AMW_LOG_ERROR("cm.receive", "callback threw: endpoint=" << event.key
                            << " topic=" << event.topic << " failures=" << count.callback_failed);
                }
            }
        }
        active_runtime = nullptr;
    }
    // Only the lifecycle owner launches and joins. This also waits for thread-local destructors.
    void wait() {
        if (worker.joinable()) worker.join();
    }
    Metrics snapshot() const {
        std::lock_guard<std::mutex> lock(mutex);
        return count;
    }
    bool subscription_ready() const {
        std::shared_ptr<Reader> r;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (accepting) r = reader;
        }
        // An unavailable status must keep a noexcept subscription poll pending.
        try {
            return r && r->ready();
        } catch (...) {
            return false;
        }
    }
    int matches() const {
        std::shared_ptr<Writer> w;
        std::shared_ptr<Reader> r;
        {
            std::lock_guard<std::mutex> lock(mutex);
            w = writer;
            r = reader;
        }
        // A binding may hold its own reader lock while enqueueing a sample.
        // Never enter it with the queue mutex held. Keep the endpoint alive if
        // stop() detaches it while this status query is in flight.
        return w ? w->matches() : r ? r->matches() : 0;
    }
};
class Runtime::Impl {
  public:
    explicit Impl(BindingFactory f) : factory(std::move(f)) {}
    BindingFactory factory;
    Handlers handlers;
    std::condition_variable idle;
    size_t calls{};
    struct CallGuard {
        Impl& impl;
        ~CallGuard() {
            std::lock_guard<std::mutex> lock(impl.activation);
            if (!--impl.calls) impl.idle.notify_all();
        }
    };
    // Under activation, running gates new users. Release the lock while the SDK drains.
    void shutdown() {
        if (!binding) return;
        binding->cancel_calls();
        std::unique_lock<std::mutex> lock(activation);
        idle.wait(lock, [&]{return calls == 0;});
        lock.unlock();
        binding->shutdown();
    }
    std::shared_ptr<NetworkBinding> binding;
    std::vector<std::shared_ptr<Endpoint>> endpoints;
    mutable std::mutex lifecycle;
    std::mutex activation;
    std::atomic<bool> running{false};
    bool sealed{false};
    std::vector<std::string> required;
    uint64_t stop_epoch{0}; // guarded by activation
    std::shared_ptr<Endpoint> add(Event event, bool publication, Receive receive = {}) {
        if (active_runtime == this) throw std::logic_error("cannot configure endpoints from callback");
        std::lock_guard<std::mutex> lock(lifecycle);
        std::lock_guard<std::mutex> guard(activation);
        if (sealed) throw std::logic_error("configure endpoints before first start");
        for (const auto& e : endpoints)
            if (e->event.key == event.key) throw std::invalid_argument("duplicate endpoint key");
        auto e = std::make_shared<Endpoint>();
        e->event = std::move(event);
        e->publication = publication;
        e->receive = std::move(receive);
        e->owner = this;
        endpoints.push_back(e);
        return e;
    }
};
Runtime::Runtime(BindingFactory f) : impl_(new Impl(std::move(f))) {}
Runtime::~Runtime() {
    // Destruction inside a callback is a programming error; request_stop is the callback-safe operation.
    if (active_runtime == impl_.get())
        std::terminate();
    stop();
}
PublisherBase Runtime::add_publisher(Event event) {
    return PublisherBase(impl_->add(std::move(event), true));
}
void Runtime::add_subscription(Event event, Receive receive) {
    if (!receive) throw std::invalid_argument("empty receive handler");
    impl_->add(std::move(event), false, std::move(receive));
}
void Runtime::expect_subscription(std::string key) {
    if (active_runtime == impl_.get()) throw std::logic_error("cannot configure expectations from callback");
    std::lock_guard<std::mutex> lock(impl_->lifecycle);
    if (impl_->sealed)
        throw std::logic_error("configure expectations before first start");
    impl_->required.push_back(std::move(key));
}
void Runtime::set_handler(std::string key, MethodHandler handler) {
    if (active_runtime == impl_.get()) throw std::logic_error("cannot configure from callback");
    std::lock_guard<std::mutex> lock(impl_->lifecycle);
    if (impl_->sealed) throw std::logic_error("configure before first start");
    if (!handler || impl_->handlers.count(key)) throw std::invalid_argument("empty or duplicate handler");
    impl_->handlers.emplace(std::move(key), [owner=impl_.get(), fn=std::move(handler)](const std::any& input) {
        struct Guard {
            const void* previous = active_runtime;
            ~Guard() { active_runtime = previous; }
        } guard;
        active_runtime = owner;
        return fn(input);
    });
}
bool Runtime::available(const std::string& port) const {
    std::lock_guard<std::mutex> lock(impl_->activation);
    return impl_->running && impl_->binding->available(port);
}
Result Runtime::call(const std::string& key, const std::any& request, std::any& reply,
                     std::chrono::milliseconds timeout) {
    return call_cancellable(key, request, reply, timeout, nullptr);
}
Result Runtime::call_cancellable(const std::string& key, const std::any& request, std::any& reply,
                                  std::chrono::milliseconds timeout, const std::atomic<bool>* cancelled) {
    if (active_runtime == impl_.get()) return {Code::would_deadlock, "RPC from own callback"};
    if (timeout.count() <= 0 || timeout > std::chrono::hours(24))
        return {Code::invalid_configuration, "invalid RPC timeout"};
    {
        std::lock_guard<std::mutex> lock(impl_->activation);
        if (!impl_->running) return {Code::not_running, key};
        ++impl_->calls;
    }
    Impl::CallGuard guard{*impl_};
    try {
        if (cancelled) {
            if (auto* service = dynamic_cast<ServiceBinding*>(impl_->binding.get()))
                return service->call_cancellable(key, request, reply, timeout, cancelled);
        }
        return impl_->binding->call(key, request, reply, timeout);
    }
    catch (const std::exception& e) { return {Code::transport_error, e.what()}; }
    catch (...) { return {Code::transport_error, "binding threw during RPC"}; }
}
bool Runtime::process_next_method_call() {
    {
        std::lock_guard<std::mutex> lock(impl_->activation);
        if (!impl_->running) return false;
        ++impl_->calls;
    }
    Impl::CallGuard guard{*impl_};
    auto* service = dynamic_cast<ServiceBinding*>(impl_->binding.get());
    return service && service->process_next_method_call();
}
Result Runtime::start() {
    return start_service(MethodDispatch::sequential, {});
}
Result Runtime::start_service(MethodDispatch dispatch, const CallIntervals& intervals) {
    if (active_runtime == impl_.get())
        return {Code::would_deadlock, "start from callback"};
    std::lock_guard<std::mutex> lock(impl_->lifecycle);
    if (impl_->running)
        return {};
    if (impl_->binding)
        return {Code::invalid_configuration, "complete stop() before restarting after request_stop()"};
    impl_->sealed = true;
    uint64_t epoch;
    {
        std::lock_guard<std::mutex> activation(impl_->activation);
        epoch = impl_->stop_epoch;
    }
    bool cancelled = false;
    try {
        for (const auto &key : impl_->required) {
            bool found = false;
            for (const auto &e : impl_->endpoints)
                if (!e->publication && e->event.key == key)
                    found = true;
            if (!found)
                throw std::invalid_argument("missing subscription handler: " + key);
        }
        for (auto &e : impl_->endpoints) {
            e->wait();
            if (!e->event.validate || !e->event.size || !e->event.policy.queue_samples ||
                !e->event.policy.queue_bytes)
                throw std::invalid_argument("invalid event policy: " + e->event.key);
        }
        impl_->binding = impl_->factory();
        if (!impl_->binding)
            throw std::runtime_error("null network binding");
        for (auto &e : impl_->endpoints) {
            if (e->publication) {
                auto w = impl_->binding->writer(e->event);
                if (!w)
                    throw std::runtime_error("null binding writer");
                std::lock_guard<std::mutex> el(e->mutex);
                e->writer = std::move(w);
            } else {
                uint64_t source;
                {
                    std::lock_guard<std::mutex> el(e->mutex);
                    source = ++e->generation;
                    e->accepting = true;
                }
                std::weak_ptr<Endpoint> weak = e;
                Event binding_event = e->event;
                binding_event.report_receive_error = [weak,source](const std::string& detail) {
                    if (auto p = weak.lock()) p->receive_error(source,detail);
                };
                auto r = impl_->binding->reader(binding_event, [weak,source](Sample s, SampleInfo i) {
                    if (auto p = weak.lock())
                        p->enqueue(std::move(s), i, source);
                });
                if (!r)
                    throw std::runtime_error("null binding reader");
                std::lock_guard<std::mutex> el(e->mutex);
                e->reader = std::move(r);
            }
        }
        if (dispatch != MethodDispatch::sequential || !intervals.empty()) {
            if (auto* service = dynamic_cast<ServiceBinding*>(impl_->binding.get()))
                service->configure_service(dispatch, intervals);
        }
        impl_->binding->activate(impl_->handlers);
        {
            // A retained sample may trigger a callback immediately on launch. Its
            // request_stop must not be overwritten by the remaining activation.
            std::lock_guard<std::mutex> activation(impl_->activation);
            if (epoch != impl_->stop_epoch) {
                cancelled = true;
                throw std::runtime_error("startup cancelled by request_stop()");
            }
            for (auto &e : impl_->endpoints)
                e->launch();
            impl_->running = true;
        }
        AMW_LOG_DEBUG("cm.lifecycle", "runtime activated, endpoints=" << impl_->endpoints.size());
        return {};
    } catch (...) {
        request_stop();
        for (auto &e : impl_->endpoints) {
            e->wait();
            std::shared_ptr<Reader> r;
            std::shared_ptr<Writer> w;
            {
                std::lock_guard<std::mutex> el(e->mutex);
                r = std::move(e->reader);
                w = std::move(e->writer);
            }
        }
        impl_->shutdown();
        impl_->binding.reset();
        try { throw; }
        catch (const std::invalid_argument &ex) { return {Code::invalid_configuration, ex.what()}; }
        catch (const std::exception &ex) {
            AMW_LOG_ERROR("cm.lifecycle", "runtime start failed: " << ex.what());
            return {cancelled ? Code::not_running : Code::transport_error, ex.what()};
        } catch (...) {
            return {Code::transport_error, "non-standard exception during startup"};
        }
    }
}
void Runtime::request_stop() {
    std::lock_guard<std::mutex> activation(impl_->activation);
    ++impl_->stop_epoch;
    if (impl_->running) impl_->binding->cancel_calls();
    impl_->running = false;
    for (auto &e : impl_->endpoints)
        e->request_stop();
}
Result Runtime::stop() {
    if (active_runtime == impl_.get()) {
        request_stop();
        return {Code::would_deadlock, "request accepted; owner must complete stop"};
    }
    std::lock_guard<std::mutex> lock(impl_->lifecycle);
    request_stop();
    for (auto &e : impl_->endpoints)
        e->wait();
    for (auto &e : impl_->endpoints) {
        std::shared_ptr<Reader> r;
        std::shared_ptr<Writer> w;
        {
            std::lock_guard<std::mutex> el(e->mutex);
            r = std::move(e->reader);
            w = std::move(e->writer);
        }
    }
    impl_->shutdown();
    impl_->binding.reset();
    return {};
}
bool Runtime::running() const {
    return impl_->running;
}
Metrics Runtime::metrics(const std::string &key) const {
    std::lock_guard<std::mutex> guard(impl_->activation);
    for (auto &e : impl_->endpoints)
        if (e->event.key == key)
            return e->snapshot();
    return {};
}
int Runtime::matches(const std::string &key) const {
    std::shared_ptr<Endpoint> endpoint;
    {
        std::lock_guard<std::mutex> guard(impl_->activation);
        for (const auto& e : impl_->endpoints)
            if (e->event.key == key) { endpoint = e; break; }
    }
    return endpoint ? endpoint->matches() : 0;
}
bool Runtime::subscription_ready(const std::string &key) const {
    std::shared_ptr<Endpoint> endpoint;
    {
        std::lock_guard<std::mutex> guard(impl_->activation);
        if (!impl_->running) return false;
        for (const auto &e : impl_->endpoints)
            if (e->event.key == key) { endpoint = e; break; }
    }
    return endpoint && endpoint->subscription_ready();
}
Result PublisherBase::submit(Sample s) {
    return state_ ? state_->enqueue(std::move(s), {}, state_->generation.load()) : Result{Code::not_running, "empty publisher"};
}
Metrics PublisherBase::metrics() const {
    return state_ ? state_->snapshot() : Metrics{};
}
int PublisherBase::matches() const {
    return state_ ? state_->matches() : 0;
}
} // namespace amw::cm
