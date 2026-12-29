#pragma once
// AMW C++17 source compatibility subset. Do not combine with another ARA runtime.
#include <algorithm>
#include <amw/cm/cm.hpp>
#include <atomic>
#include <deque>
#include <future>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace ara::core {
using String = std::string;
using StringView = std::string_view;
class InstanceSpecifier {
    String value_;

  public:
    explicit InstanceSpecifier(StringView value) : value_(value) {
        if (value.empty())
            throw std::invalid_argument("empty instance specifier");
    }
    StringView ToString() const noexcept {
        return value_;
    }
};
class ErrorCode {
    amw::cm::Result result_;

  public:
    explicit ErrorCode(amw::cm::Result r) : result_(std::move(r)) {}
    int Value() const noexcept {
        return static_cast<int>(result_.code);
    }
    String Message() const {
        return result_.detail;
    }
};
template <class T> class Result {
    std::optional<T> value_;
    std::optional<ErrorCode> error_;
    explicit Result(ErrorCode e) : error_(std::move(e)) {}

  public:
    Result(T value) : value_(std::move(value)) {}
    static Result FromValue(T value) {
        return Result(std::move(value));
    }
    static Result FromError(ErrorCode e) {
        return Result(std::move(e));
    }
    bool HasValue() const noexcept {
        return value_.has_value();
    }
    explicit operator bool() const noexcept {
        return HasValue();
    }
    T &Value() & {
        return value_.value();
    }
    const T &Value() const & {
        return value_.value();
    }
    T &&Value() && {
        return std::move(value_).value();
    }
    T &operator*() {
        return Value();
    }
    const T &operator*() const {
        return Value();
    }
    T *operator->() {
        return &Value();
    }
    const T *operator->() const {
        return &Value();
    }
    const ErrorCode &Error() const {
        return error_.value();
    }
};
template <> class Result<void> {
    std::optional<ErrorCode> error_;

  public:
    Result() = default;
    explicit Result(amw::cm::Result r) {
        if (!r)
            error_.emplace(std::move(r));
    }
    static Result FromValue() {
        return {};
    }
    static Result FromError(ErrorCode e) {
        Result r;
        r.error_ = std::move(e);
        return r;
    }
    bool HasValue() const noexcept {
        return !error_;
    }
    explicit operator bool() const noexcept {
        return HasValue();
    }
    void Value() const {
        if (error_)
            throw std::logic_error(error_->Message());
    }
    const ErrorCode &Error() const {
        return error_.value();
    }
};
template <class T> class Future {
    std::future<Result<T>> future_;

  public:
    Future() = default;
    explicit Future(std::future<Result<T>> f) : future_(std::move(f)) {}
    bool valid() const noexcept {
        return future_.valid();
    }
    void wait() const {
        future_.wait();
    }
    template <class D> auto wait_for(D d) const {
        return future_.wait_for(d);
    }
    bool is_ready() const {
        return wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
    }
    Result<T> GetResult() {
        return future_.get();
    }
    T get() {
        auto r = GetResult();
        if (!r)
            throw std::runtime_error(r.Error().Message());
        return std::move(r).Value();
    }
};
template <class T> class Promise {
    std::promise<Result<T>> promise_;

  public:
    Future<T> get_future() {
        return Future<T>(promise_.get_future());
    }
    void set_value(T value) {
        promise_.set_value(Result<T>::FromValue(std::move(value)));
    }
    void SetError(ErrorCode e) {
        promise_.set_value(Result<T>::FromError(std::move(e)));
    }
};
} // namespace ara::core
namespace ara::com {
class InstanceIdentifier {
    std::string id_;

  public:
    explicit InstanceIdentifier(core::StringView id) : id_(id) {}
    static InstanceIdentifier Create(core::StringView id) {
        return InstanceIdentifier(id);
    }
    core::StringView toString() const noexcept {
        return id_;
    }
    core::StringView ToString() const noexcept {
        return id_;
    }
    bool operator==(const InstanceIdentifier &b) const {
        return id_ == b.id_;
    }
    bool operator<(const InstanceIdentifier &b) const {
        return id_ < b.id_;
    }
};
using InstanceIdentifierContainer = std::vector<InstanceIdentifier>;
template <class H> using ServiceHandleContainer = std::vector<H>;
enum class SubscriptionState { kNotSubscribed, kSubscriptionPending, kSubscribed };
using EventReceiveHandler = std::function<void()>;
using SubscriptionStateChangeHandler = std::function<void(SubscriptionState)>;
template <class T> using SampleAllocateePtr = std::unique_ptr<T>;
template <class T> class SamplePtr {
    std::shared_ptr<T> sample_;

  public:
    SamplePtr() = default;
    explicit SamplePtr(std::shared_ptr<T> value) : sample_(std::move(value)) {}
    SamplePtr(SamplePtr &&) = default;
    SamplePtr &operator=(SamplePtr &&) = default;
    T *Get() const noexcept {
        return get();
    }
    void Reset() noexcept {
        reset();
    }
    T *get() const noexcept {
        return sample_.get();
    }
    T *operator->() const noexcept {
        return get();
    }
    T &operator*() const {
        return *sample_;
    }
    explicit operator bool() const noexcept {
        return bool(sample_);
    }
    void reset() noexcept {
        sample_.reset();
    }
};
namespace detail {
template <class T = void>
core::Result<T> fail(std::string reason, amw::cm::Code code = amw::cm::Code::invalid_configuration) {
    return core::Result<T>::FromError(core::ErrorCode({code, std::move(reason)}));
}
// Thread state is independent of the owner, including cancellation from its own handler.
class Watch {
    struct Control {
        std::atomic<bool> stopped{false};
        std::recursive_mutex dispatch;
    };
    std::shared_ptr<Control> control_ = std::make_shared<Control>();
    std::thread thread_;
    std::mutex join_;

  public:
    template <class F> void start(F f) {
        std::lock_guard<std::mutex> guard(join_);
        thread_ = std::thread([control = control_, f = std::move(f)]() mutable {
            while (!control->stopped) {
                try {
                    std::lock_guard<std::recursive_mutex> dispatch(control->dispatch);
                    if (control->stopped)
                        break;
                    f();
                } catch (...) {
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        });
    }
    void stop() {
        control_->stopped = true;
        // A concurrent stop may already own the join, or a handler may have
        // stopped itself. Every external caller still waits for dispatch.
        { std::lock_guard<std::recursive_mutex> dispatch(control_->dispatch); }
        std::unique_lock<std::mutex> lock(join_);
        if (thread_.joinable()) {
            if (thread_.get_id() == std::this_thread::get_id()) {
                thread_.detach();
                return;
            }
            auto t = std::move(thread_);
            lock.unlock();
            t.join();
        }
    }
    ~Watch() {
        stop();
    }
};
struct Session {
    std::shared_ptr<amw::cm::Runtime> runtime;
    std::string port;
    bool someip{};
    std::vector<std::string> keys;
    std::map<std::string, std::any> channels;
    std::atomic<unsigned> calls{};
    bool online() const {
        if (someip)
            return runtime->available(port);
        for (auto &key : keys)
            if (runtime->matches(key) > 0)
                return true;
        return false;
    }
};
template <class T> struct Inbox {
    std::mutex lock;
    std::recursive_mutex dispatch;
    size_t quota{}, capacity{}, generation{};
    std::shared_ptr<std::atomic<size_t>> held = std::make_shared<std::atomic<size_t>>(0);
    std::deque<std::shared_ptr<const T>> queue;
    std::shared_ptr<const T> latest;
    bool field{}, changed{};
    EventReceiveHandler receive;
    SubscriptionStateChangeHandler state;
    SubscriptionState previous = SubscriptionState::kNotSubscribed;
    std::function<bool()> ready;
    SubscriptionState status() const {
        return !quota    ? SubscriptionState::kNotSubscribed
               : ready() ? SubscriptionState::kSubscribed
                         : SubscriptionState::kSubscriptionPending;
    }
    void push(std::shared_ptr<const T> v) {
        std::lock_guard<std::mutex> l(lock);
        if (field)
            latest = v;
        if (!quota)
            return;
        if (queue.size() == quota)
            queue.pop_front();
        queue.push_back(std::move(v));
        changed = true;
    }
    void poll() {
        std::lock_guard<std::recursive_mutex> guard(dispatch);
        std::unique_lock<std::mutex> l(lock);
        auto now = status();
        if (now != previous) {
            previous = now;
            auto cb = state;
            if (cb) {
                l.unlock();
                cb(now);
                l.lock();
            }
        }
        if (receive && changed && !queue.empty() && held->load() < quota) {
            changed = false;
            auto cb = receive;
            l.unlock();
            cb();
        }
    }
};
template <class T> struct Channel {
    std::mutex mutex;
    std::vector<std::weak_ptr<Inbox<T>>> sinks;
    std::shared_ptr<const T> latest;
    bool field{};
    size_t capacity{};
    void push(std::shared_ptr<const T> v) {
        std::lock_guard<std::mutex> lock(mutex);
        if (field)
            latest = v;
        for (auto it = sinks.begin(); it != sinks.end();) {
            if (auto sink = it->lock()) {
                sink->push(v);
                ++it;
            } else
                it = sinks.erase(it);
        }
    }
};
template <class T> auto listener(Session &session, std::string key, bool field, size_t capacity) {
    auto c = std::make_shared<Channel<T>>();
    c->field = field;
    c->capacity = capacity;
    session.channels.emplace(key, c);
    session.keys.push_back(key);
    return [c](std::shared_ptr<const T> v, amw::cm::SampleInfo) { c->push(std::move(v)); };
}
template <class T> class Event {
    std::shared_ptr<Inbox<T>> box_ = std::make_shared<Inbox<T>>();

  public:
    using SampleType = T;
    Event(const Event &) = delete;
    Event &operator=(const Event &) = delete;
    Event() = default;
    void bind(const std::shared_ptr<Session> &s, const std::string &key) {
        auto it = s->channels.find(key);
        if (it == s->channels.end())
            return;
        auto c = std::any_cast<std::shared_ptr<Channel<T>>>(it->second);
        std::lock_guard<std::mutex> guard(c->mutex);
        box_->ready = [s, key] { return s->runtime->subscription_ready(key); };
        box_->capacity = c->capacity;
        box_->field = c->field;
        box_->latest = c->latest;
        auto &sinks = c->sinks;
        sinks.erase(std::remove_if(sinks.begin(), sinks.end(), [](const auto &v) { return v.expired(); }),
                    sinks.end());
        sinks.emplace_back(box_);
    }
    auto pump() {
        return [b = box_] { b->poll(); };
    }
    core::Result<void> Subscribe(size_t n) {
        auto &b = *box_;
        std::lock_guard<std::mutex> l(b.lock);
        if (!n || n > b.capacity || (b.quota && n != b.quota))
            return fail("invalid sample count or unmapped event");
        if (!b.quota && b.latest) {
            b.queue.push_back(b.latest);
            b.changed = true;
        }
        b.quota = n;
        return {};
    }
    void Unsubscribe() noexcept {
        auto &b = *box_;
        std::lock_guard<std::recursive_mutex> guard(b.dispatch);
        std::lock_guard<std::mutex> l(b.lock);
        ++b.generation;
        b.quota = 0;
        b.queue.clear();
        b.changed = false;
    }
    SubscriptionState GetSubscriptionState() const noexcept {
        std::lock_guard<std::mutex> l(box_->lock);
        return box_->status();
    }
    size_t GetFreeSampleCount() const noexcept {
        std::lock_guard<std::mutex> l(box_->lock);
        return box_->quota - std::min(box_->quota, box_->held->load());
    }
    void SetReceiveHandler(EventReceiveHandler h) {
        std::lock_guard<std::recursive_mutex> guard(box_->dispatch);
        std::lock_guard<std::mutex> l(box_->lock);
        box_->receive = std::move(h);
        box_->changed = true;
    }
    void UnsetReceiveHandler() noexcept {
        SetReceiveHandler({});
    }
    void SetSubscriptionStateChangeHandler(SubscriptionStateChangeHandler h) {
        std::lock_guard<std::recursive_mutex> guard(box_->dispatch);
        std::lock_guard<std::mutex> l(box_->lock);
        box_->state = std::move(h);
    }
    void UnsetSubscriptionStateChangeHandler() noexcept {
        SetSubscriptionStateChangeHandler({});
    }
    template <class F>
    core::Result<size_t> GetNewSamples(F &&fn, size_t limit = std::numeric_limits<size_t>::max()) {
        auto b = box_;
        std::lock_guard<std::recursive_mutex> guard(b->dispatch);
        std::unique_lock<std::mutex> l(b->lock);
        if (!b->quota)
            return fail<size_t>("not subscribed");
        const auto generation = b->generation;
        size_t n = 0;
        limit = std::min(limit, b->queue.size());
        while (generation == b->generation && n < limit && !b->queue.empty() && b->held->load() < b->quota) {
            auto sample = std::move(b->queue.front());
            b->queue.pop_front();
            ++*b->held;
            l.unlock();
            auto ptr = sample.get();
            SamplePtr<const T> loan(std::shared_ptr<const T>(
                ptr, [sample = std::move(sample), held = b->held](const T *) { --*held; }));
            fn(std::move(loan));
            ++n;
            l.lock();
        }
        return n;
    }
};
template <class T> class Output {
    std::mutex mutex_;
    std::function<amw::cm::Result(T)> send_;

  public:
    using SampleType = T;
    template <class F> void bind(F f) {
        std::lock_guard<std::mutex> l(mutex_);
        send_ = std::move(f);
    }
    core::Result<void> Send(const T &v) {
        std::lock_guard<std::mutex> l(mutex_);
        return send_ ? core::Result<void>(send_(v)) : fail("not offered", amw::cm::Code::not_running);
    }
    core::Result<SampleAllocateePtr<T>> Allocate() {
        return std::make_unique<T>();
    }
    core::Result<void> Send(SampleAllocateePtr<T> v) {
        if (!v)
            return fail("empty sample");
        std::lock_guard<std::mutex> l(mutex_);
        return send_ ? core::Result<void>(send_(std::move(*v)))
                     : fail("not offered", amw::cm::Code::not_running);
    }
};
template <class T> class OutputField {
    std::mutex mutex_;
    std::optional<T> value_;
    std::function<amw::cm::Result(T)> send_;

  public:
    using FieldType = T;
    core::Result<void> Update(const T &value) {
        std::lock_guard<std::mutex> l(mutex_);
        if (send_) {
            auto r = send_(value);
            if (!r && r.code != amw::cm::Code::not_running)
                return core::Result<void>(r);
        }
        value_ = value;
        return {};
    }
    template <class F, class G> void bind(F init, G send) {
        std::lock_guard<std::mutex> l(mutex_);
        if (!value_)
            throw std::invalid_argument("Field.Update required before OfferService");
        init(*value_);
        send_ = std::move(send);
    }
};
} // namespace detail
} // namespace ara::com
namespace ara::com {
class FindServiceHandle {
    std::shared_ptr<detail::Watch> watch_;

  public:
    explicit FindServiceHandle(std::shared_ptr<detail::Watch> w) : watch_(std::move(w)) {}
    void stop() const noexcept {
        if (watch_)
            watch_->stop();
    }
    bool operator<(const FindServiceHandle &other) const noexcept {
        return watch_ < other.watch_;
    }
    bool operator==(const FindServiceHandle &other) const {
        return watch_ == other.watch_;
    }
};
template <class H>
using FindServiceHandler = std::function<void(ServiceHandleContainer<H>, FindServiceHandle)>;
namespace detail {
struct Route {
    std::string specifier, id;
    size_t index;
};
inline Route resolve(std::initializer_list<Route> entries, core::StringView value, bool byId) {
    std::optional<Route> found;
    for (auto &r : entries)
        if ((byId ? r.id : r.specifier) == value) {
            if (found)
                throw std::invalid_argument("ambiguous instance; use local InstanceSpecifier");
            found = r;
        }
    if (!found)
        throw std::invalid_argument("unmapped service instance");
    return *found;
}
template <class Tag> class Handle {
    friend Tag;
    template <class> friend class Discovery;
    Route route_;
    InstanceIdentifier id_;
    std::shared_ptr<Session> session;
    Handle(Route route, std::shared_ptr<Session> s)
        : route_(std::move(route)), id_(route_.id), session(std::move(s)) {}

  public:
    const InstanceIdentifier &GetInstanceId() const noexcept {
        return id_;
    }
    bool operator==(const Handle &h) const noexcept {
        return route_.specifier == h.route_.specifier;
    }
    bool operator<(const Handle &h) const noexcept {
        return route_.specifier < h.route_.specifier;
    }
};
template <class Derived> class Discovery {
    using H = Handle<Derived>;
    using List = ServiceHandleContainer<H>;
    static H connect(const Route &route) {
        static std::mutex mutex;
        static std::map<std::string, std::weak_ptr<Session>> sessions;
        std::lock_guard<std::mutex> lock(mutex);
        auto &ref = sessions[route.specifier];
        auto s = ref.lock();
        if (!s) {
            s = Derived::Open(route.index);
            auto result = s->runtime->start();
            if (!result)
                throw std::runtime_error(result.detail);
            ref = s;
        }
        return {route, std::move(s)};
    }
    template <class I> static core::Result<List> find(const I &instance) {
        try {
            auto handle = connect(Derived::Find(instance));
            for (int i = 0; i < 50 && !handle.session->online(); ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (handle.session->online())
                return List{handle};
            return List{};
        } catch (const std::invalid_argument &e) {
            return fail<List>(e.what());
        } catch (const std::exception &e) {
            return fail<List>(e.what(), amw::cm::Code::transport_error);
        }
    }
    template <class I>
    static core::Result<FindServiceHandle> watch(FindServiceHandler<H> cb, const I &instance) {
        if (!cb)
            return fail<FindServiceHandle>("empty find handler");
        try {
            auto handle = connect(Derived::Find(instance));
            auto watcher = std::make_shared<Watch>();
            watcher->start(
                [weak = std::weak_ptr<Watch>(watcher), cb = std::move(cb), handle, previous = -1]() mutable {
                    int available = handle.session->online();
                    if (available == previous)
                        return;
                    previous = available;
                    if (auto token = weak.lock())
                        cb(available ? List{handle} : List{}, FindServiceHandle(token));
                });
            return FindServiceHandle(watcher);
        } catch (const std::invalid_argument &e) {
            return fail<FindServiceHandle>(e.what());
        } catch (const std::exception &e) {
            return fail<FindServiceHandle>(e.what(), amw::cm::Code::transport_error);
        }
    }

  public:
    using HandleType = H;
    static core::Result<List> FindService(core::InstanceSpecifier i) {
        return find(i);
    }
    static core::Result<List> FindService(InstanceIdentifier i) {
        return find(i);
    }
    static core::Result<FindServiceHandle> StartFindService(FindServiceHandler<H> h,
                                                            core::InstanceSpecifier i) {
        return watch(std::move(h), i);
    }
    static core::Result<FindServiceHandle> StartFindService(FindServiceHandler<H> h, InstanceIdentifier i) {
        return watch(std::move(h), i);
    }
    static void StopFindService(FindServiceHandle h) noexcept {
        h.stop();
    }
};
template <class T>
core::Future<T> request(const std::shared_ptr<Session> &session, std::string key, std::any input) {
    if (session->calls.fetch_add(1) >= 64) {
        --session->calls;
        core::Promise<T> p;
        auto f = p.get_future();
        p.SetError(core::ErrorCode({amw::cm::Code::queue_full, "too many calls"}));
        return f;
    }
    try {
        return core::Future<T>(
            std::async(std::launch::async, [session, key = std::move(key), input = std::move(input)] {
                struct Release {
                    Session &s;
                    ~Release() {
                        --s.calls;
                    }
                } release{*session};
                std::any output;
                auto result = session->runtime->call(key, input, output, std::chrono::seconds(2));
                if (!result)
                    return core::Result<T>::FromError(core::ErrorCode(std::move(result)));
                return core::Result<T>::FromValue(std::any_cast<T>(std::move(output)));
            }));
    } catch (...) {
        --session->calls;
        throw;
    }
}
template <class In, class Out> class Method {
    std::shared_ptr<Session> session_;
    std::string key_;

  public:
    using Output = Out;
    void bind(std::shared_ptr<Session> session, std::string key) {
        session_ = std::move(session);
        key_ = std::move(key);
    }
    core::Future<Out> operator()(const In &input) const {
        return request<Out>(session_, key_, input);
    }
};
template <class T, bool Writable> class Field : public Event<T> {
    std::shared_ptr<Session> session_;
    std::string key_;

  public:
    using FieldType = T;
    void bind(std::shared_ptr<Session> session, std::string key) {
        Event<T>::bind(session, key);
        session_ = std::move(session);
        key_ = std::move(key);
    }
    core::Future<T> Get() const {
        return request<T>(session_, key_ + ".get", {});
    }
    template <bool B = Writable, std::enable_if_t<B && Writable, int> = 0>
    core::Future<T> Set(const T &value) const {
        return request<T>(session_, key_ + ".set", value);
    }
};
// Track provided instances independently of the local application and binding.
class Provider {
    static inline std::mutex registry_mutex_;
    static inline std::set<std::string> offered_;
    std::shared_ptr<amw::cm::Runtime> runtime_;
    std::string key_;
    std::mutex lifecycle_;
    static inline thread_local const Provider *executing_{};

  protected:
    Route route_;
    explicit Provider(Route route) : key_(route.id), route_(std::move(route)) {}
    template <class F> auto invoke(F f) {
        struct Restore {
            const Provider *previous;
            ~Restore() {
                executing_ = previous;
            }
        } restore{executing_};
        executing_ = this;
        return f();
    }
    template <class F> core::Result<void> offer(F create) {
        if (executing_ == this)
            return fail("cannot offer inside a method");
        std::lock_guard<std::mutex> lifecycle(lifecycle_);
        if (runtime_)
            return runtime_->running() ? core::Result<void>{}
                                       : fail("finish StopOfferService before restarting");
        {
            std::lock_guard<std::mutex> lock(registry_mutex_);
            if (!offered_.insert(key_).second)
                return fail("duplicate service instance");
        }
        try {
            runtime_ = create();
            auto result = runtime_->start();
            if (result)
                return {};
            clear();
            return core::Result<void>(std::move(result));
        } catch (const std::exception &e) {
            clear();
            return fail(e.what());
        } catch (...) {
            clear();
            throw;
        }
    }
    void clear() {
        runtime_.reset();
        std::lock_guard<std::mutex> lock(registry_mutex_);
        offered_.erase(key_);
    }

  public:
    void StopOfferService() noexcept {
        if (executing_ == this)
            return; // stop waits for method dispatch to finish
        std::lock_guard<std::mutex> lifecycle(lifecycle_);
        if (runtime_ && runtime_->stop())
            clear();
    }
    ~Provider() {
        StopOfferService();
    }
};
template <class App, class Publisher> auto sender(const std::shared_ptr<App> &app, Publisher App::*member) {
    return [weak = std::weak_ptr<App>(app), member](auto sample) -> amw::cm::Result {
        auto target = weak.lock();
        if (!target)
            return {amw::cm::Code::not_running, "service not offered"};
        return ((*target).*member).try_publish(std::move(sample));
    };
}
} // namespace detail
} // namespace ara::com
