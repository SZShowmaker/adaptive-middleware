#pragma once
#include <amw/cm/vsomeip_binding.hpp>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vsomeip/vsomeip.hpp>

namespace amw::cm::someip::detail {
using Data = std::vector<uint8_t>;
using Message = std::shared_ptr<vsomeip::message>;
using Return = vsomeip::return_code_e;
using Kind = vsomeip::message_type_e;
using Application = std::shared_ptr<vsomeip::application>;

struct Field {
    Route route;
    Data value;
    std::mutex mutex;
    void announce(const Application &app) {
        std::lock_guard<std::mutex> lock(mutex);
        notify(app, value);
    }
    void update(const Application &app, Data data) {
        std::lock_guard<std::mutex> lock(mutex);
        notify(app, data);
        value = std::move(data);
    }

  private:
    void notify(const Application &app, const Data &data) {
        auto payload = vsomeip::runtime::get()->create_payload();
        payload->set_data(data);
        app->notify(route.service, route.instance, route.event, payload);
    }
};

class Rpc {
    struct Operation {
        Method method;
        std::chrono::milliseconds minimum{};
        std::optional<std::chrono::steady_clock::time_point> last;
        Codec input, output;
        MethodHandler handler;
        std::shared_ptr<Field> field;
    };
    struct Pending {
        Message reply;
        Code code{Code::ok};
        const Operation *operation;
        explicit Pending(const Operation &op) : operation(&op) {}
    };
    struct Job {
        const Operation *operation;
        Message request;
        size_t bytes;
    };
    // Map nodes remain stable from registration through SDK shutdown.
    std::map<std::string, Operation> operations;
    std::map<vsomeip::request_t, Pending *> pending;
    std::deque<Job> work;
    std::mutex mutex;
    std::condition_variable changed, ready;
    MethodDispatch mode{MethodDispatch::sequential};
    CallIntervals intervals;
    std::vector<std::thread> workers;
    bool closing{};
    size_t queued{}, budget{}, limit{};
    static constexpr size_t max_calls = 64;
    Application app;

    void error(const Message &request, Return code) noexcept {
        try {
            auto response = vsomeip::runtime::get()->create_response(request);
            response->set_message_type(Kind::MT_ERROR);
            response->set_return_code(code);
            app->send(response);
        } catch (...) {
        } // The client still has its own deadline.
    }
    void serve(const Operation &op, const Message &msg) {
        auto payload = msg->get_payload();
        size_t n = payload ? payload->get_length() : 0;
        std::any input;
        try {
            if (n > limit || (op.method.request_type.empty() ? n != 0 : n == 0))
                throw std::invalid_argument("invalid payload length");
            if (n)
                input = op.input.unpack(payload->get_data(), n);
        } catch (...) {
            return error(msg, Return::E_MALFORMED_MESSAGE);
        }
        Data out;
        if (!op.field) {
            out = op.output.pack(op.handler(input), limit);
        } else if (op.method.request_type.empty()) {
            auto result = op.handler ? op.handler(input) : std::any{};
            if (result.has_value())
                out = op.output.pack(result, limit);
            else {
                std::lock_guard<std::mutex> lock(op.field->mutex);
                out = op.field->value;
            }
        } else {
            out = op.output.pack(op.handler ? op.handler(input) : input, limit);
            op.field->update(app, out);
        }
        auto response = vsomeip::runtime::get()->create_response(msg);
        auto data = vsomeip::runtime::get()->create_payload();
        data->set_data(out);
        response->set_payload(data);
        app->send(response);
    }
    bool dispatch(bool wait) {
        std::unique_lock<std::mutex> lock(mutex);
        if (wait)
            ready.wait(lock, [&] { return closing || !work.empty(); });
        if (closing || work.empty())
            return false;
        auto job = std::move(work.front());
        work.pop_front();
        queued -= job.bytes;
        lock.unlock();
        try {
            serve(*job.operation, job.request);
        } catch (...) {
            error(job.request, Return::E_NOT_OK);
        }
        return true;
    }
    void receive(const Operation &op, const Message &msg) {
        auto kind = msg->get_message_type();
        if (!op.method.provider) {
            if (kind != Kind::MT_RESPONSE && kind != Kind::MT_ERROR)
                return;
            std::lock_guard<std::mutex> lock(mutex);
            auto it = pending.find(msg->get_request());
            if (it == pending.end() || it->second->operation != &op || it->second->reply ||
                it->second->code != Code::ok || msg->get_interface_version() != op.method.major)
                return;
            it->second->reply = msg;
            changed.notify_all();
            return;
        }
        if (kind != Kind::MT_REQUEST)
            return;
        if (msg->get_return_code() != Return::E_OK)
            return error(msg, Return::E_MALFORMED_MESSAGE);
        if (msg->get_interface_version() != op.method.major)
            return error(msg, Return::E_WRONG_INTERFACE_VERSION);
        auto payload = msg->get_payload();
        const size_t n = payload ? payload->get_length() : 0;
        if (n > limit)
            return error(msg, Return::E_MALFORMED_MESSAGE);
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!closing && work.size() < max_calls && n + 16 <= budget - queued) {
                work.push_back({&op, msg, n + 16});
                queued += n + 16;
                ready.notify_one();
                return;
            }
        }
        error(msg, Return::E_NOT_READY);
    }

  public:
    void configure(MethodDispatch dispatch, const CallIntervals &limits) {
        mode = dispatch;
        intervals = limits;
    }
    bool poll() {
        return mode == MethodDispatch::poll && dispatch(false);
    }
    void setup(Application application, const Config &config, const TypeRegistry &types,
               const Handlers &handlers, std::map<std::string, std::shared_ptr<Field>> &fields) {
        app = std::move(application);
        limit = config.max_payload_bytes;
        budget = config.rpc_queue_bytes;
        auto required = [&](const std::string &key) {
            auto it = handlers.find(key);
            if (it == handlers.end())
                throw std::invalid_argument("missing handler or field initializer: " + key);
            return it->second;
        };
        bool server = false;
        auto add = [&](Method m, std::shared_ptr<Field> field) {
            auto [entry, ok] = operations.try_emplace(m.key);
            if (!ok)
                throw std::invalid_argument("duplicate operation " + m.key);
            auto &op = entry->second;
            op.method = m;
            if (auto limit = intervals.find(m.key); limit != intervals.end())
                op.minimum = limit->second;
            op.field = std::move(field);
            if (!m.request_type.empty())
                op.input = types.at(m.request_type);
            op.output = types.at(m.response_type);
            if (m.provider && (!op.field || handlers.count(m.key)))
                op.handler = required(m.key);
            server |= m.provider;
            app->register_message_handler(m.service, m.instance, m.id, [this, &op](const Message &msg) {
                try {
                    receive(op, msg);
                } catch (...) {
                    if (op.method.provider)
                        error(msg, Return::E_NOT_OK);
                }
            });
        };
        for (auto &m : config.methods)
            add(m, {});
        for (auto &r : config.routes) {
            if (!r.getter)
                continue;
            auto field = std::make_shared<Field>();
            field->route = r;
            if (r.publication) {
                field->value = types.at(r.type_id).pack(required(r.key + ".init")({}), limit);
                fields.emplace(r.key, field);
            }
            add({r.key + ".get", "", r.type_id, r.service, r.instance, r.getter, r.major, r.publication,
                 r.reliable},
                field);
            if (r.setter)
                add({r.key + ".set", r.type_id, r.type_id, r.service, r.instance, r.setter, r.major,
                     r.publication, r.reliable},
                    field);
        }
        if (server && mode != MethodDispatch::poll) {
            const int count = mode == MethodDispatch::concurrent ? 2 : 1;
            for (int i = 0; i < count; ++i)
                workers.emplace_back([this] {
                    while (dispatch(true)) {
                    }
                });
        }
    }
    Result call(const std::string &key, const std::any &input, std::any &output,
                std::chrono::milliseconds timeout, const std::atomic<bool> &available,
                const std::atomic<bool> *cancelled) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        auto it = operations.find(key);
        if (it == operations.end() || it->second.method.provider)
            return {Code::invalid_configuration, key};
        auto &op = it->second;
        auto &m = op.method;
        auto msg = vsomeip::runtime::get()->create_request(m.reliable);
        msg->set_service(m.service);
        msg->set_instance(m.instance);
        msg->set_method(m.id);
        msg->set_interface_version(m.major);
        if (!m.request_type.empty()) {
            auto payload = vsomeip::runtime::get()->create_payload();
            try {
                payload->set_data(op.input.pack(input, limit));
            } catch (const std::exception &ex) {
                return {Code::invalid_sample, ex.what()};
            }
            msg->set_payload(payload);
        } else if (input.has_value())
            return {Code::invalid_sample, key};
        Pending p(op);
        std::unique_lock<std::mutex> lock(mutex);
        if (closing)
            return {Code::not_running, key};
        if (cancelled && *cancelled)
            return {Code::not_running, key};
        if (!available)
            return {Code::unavailable, key};
        if (std::chrono::steady_clock::now() >= deadline)
            return {Code::timeout, key};
        if (pending.size() >= max_calls)
            return {Code::queue_full, key};
        // vSomeIP assigns client/session during send. A fast response must see the entry.
        if (op.last && std::chrono::steady_clock::now() - *op.last < op.minimum)
            return {Code::minimum_interval, key};
        app->send(msg);
        if (op.minimum.count())
            op.last = std::chrono::steady_clock::now();
        auto [slot, ok] = pending.emplace(msg->get_request(), &p);
        if (!ok) {
            slot->second->code = Code::transport_error;
            changed.notify_all();
            return {Code::transport_error, "duplicate request id"};
        }
        try {
            auto done = [&] { return closing || p.reply || p.code != Code::ok; };
            if (!cancelled)
                changed.wait_until(lock, deadline, done);
            else {
                // Only cancellable proxy calls need to recheck the future's lifetime.
                while (!done() && !*cancelled && std::chrono::steady_clock::now() < deadline)
                    changed.wait_until(lock, std::min(deadline, std::chrono::steady_clock::now() +
                                                                    std::chrono::milliseconds(5)));
            }
        } catch (...) {
            pending.erase(slot);
            throw;
        }
        pending.erase(slot);
        if (closing || (cancelled && *cancelled))
            return {Code::not_running, key};
        if (p.code != Code::ok)
            return {p.code, key};
        if (!p.reply)
            return {Code::timeout, key};
        lock.unlock();
        if (p.reply->get_message_type() == Kind::MT_ERROR || p.reply->get_return_code() != Return::E_OK)
            return {Code::remote_error,
                    key + " return code " +
                        std::to_string(static_cast<unsigned>(p.reply->get_return_code()))};
        auto data = p.reply->get_payload();
        if (!data || !data->get_length() || data->get_length() > limit)
            return {Code::invalid_sample, key};
        try {
            output = op.output.unpack(data->get_data(), data->get_length());
        } catch (const std::exception &ex) {
            return {Code::invalid_sample, ex.what()};
        }
        return {};
    }
    void lost(uint16_t service, uint16_t instance) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto &item : pending) {
            auto &m = item.second->operation->method;
            if (service == m.service && instance == m.instance && !item.second->reply)
                item.second->code = Code::unavailable;
        }
        changed.notify_all();
    }
    void cancel() noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        closing = true;
        changed.notify_all();
        ready.notify_all();
    }
    void stop() {
        cancel();
        for (auto &worker : workers)
            if (worker.joinable())
                worker.join();
    }
};
} // namespace amw::cm::someip::detail
