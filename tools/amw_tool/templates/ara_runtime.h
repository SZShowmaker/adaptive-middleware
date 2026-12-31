#pragma once
// AMW C++17 source compatibility subset. Do not combine with another ARA runtime.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// Include Winsock 2 first so windows.h cannot pull in the legacy Winsock declarations.
#include <winsock2.h>
#include <windows.h>
#elif defined(__linux__)
#include <cerrno>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <amw/cm/cm.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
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
class ErrorCode;
class ErrorDomain {
  public:
    using CodeType = std::int32_t;
    using IdType = std::uint64_t;
    using SupportDataType = std::int32_t;
    virtual IdType Id() const noexcept = 0;
    virtual const char *Name() const noexcept = 0;
    virtual const char *Message(CodeType) const noexcept = 0;
    virtual void ThrowAsException(const ErrorCode &) const = 0;
    bool operator==(const ErrorDomain &other) const noexcept {
        return Id() == other.Id();
    }

  protected:
    ~ErrorDomain() = default;
};
} // namespace ara::core
namespace ara::com {
enum class MethodCallProcessingMode : std::uint8_t { kPoll, kEvent, kEventSingleThread };
enum class ComErrc : core::ErrorDomain::CodeType {
    kServiceNotAvailable = 1,
    kMaxSamplesExceeded = 2,
    kCommunicationFailure = 3,
    kFieldValueNotInitialized = 6,
    kFieldSetHandlerNotSet = 7,
    kServiceNotOffered = 11,
    kInstanceIDNotResolvable = 15,
    kMaxSampleCountNotRealizable = 16,
    kUnknownApplicationError = 22,
    kMinimumSendIntervalViolationError = 23
};
class ComException;
class ComErrorDomain final : public core::ErrorDomain {
  public:
    using Errc = ComErrc;
    using Exception = ComException;
    IdType Id() const noexcept override {
        return 0x8000000000001267ULL;
    }
    const char *Name() const noexcept override {
        return "Com";
    }
    const char *Message(CodeType code) const noexcept override {
        switch (static_cast<Errc>(code)) {
        case Errc::kServiceNotAvailable:
            return "service unavailable";
        case Errc::kMaxSamplesExceeded:
            return "sample quota exceeded";
        case Errc::kFieldValueNotInitialized:
            return "Field.Update required before OfferService";
        case Errc::kFieldSetHandlerNotSet:
            return "missing field set handler";
        case Errc::kServiceNotOffered:
            return "service not offered";
        case Errc::kInstanceIDNotResolvable:
            return "unresolved service instance";
        case Errc::kMaxSampleCountNotRealizable:
            return "invalid sample count";
        case Errc::kUnknownApplicationError:
            return "unknown application error";
        case Errc::kMinimumSendIntervalViolationError:
            return "minimum send interval violated";
        default:
            return "communication failure";
        }
    }
    void ThrowAsException(const core::ErrorCode &) const override;
};
inline constexpr ComErrorDomain comDomain{};
inline constexpr const core::ErrorDomain &GetComErrorDomain() noexcept {
    return comDomain;
}
inline ComErrc translate(amw::cm::Code code) noexcept {
    using amw::cm::Code;
    switch (code) {
    case Code::not_running:
        return ComErrc::kServiceNotOffered;
    case Code::unavailable:
        return ComErrc::kServiceNotAvailable;
    case Code::minimum_interval:
        return ComErrc::kMinimumSendIntervalViolationError;
    default:
        return ComErrc::kCommunicationFailure;
    }
}
} // namespace ara::com
namespace ara::core {
class ErrorCode {
    com::ComErrc code_;
    ErrorDomain::SupportDataType data_;
    String detail_;

  public:
    ErrorCode(com::ComErrc code, ErrorDomain::SupportDataType data = 0, String detail = {})
        : code_(code), data_(data), detail_(std::move(detail)) {}
    explicit ErrorCode(amw::cm::Result r)
        : ErrorCode(com::translate(r.code), static_cast<int>(r.code), std::move(r.detail)) {}
    ErrorDomain::CodeType Value() const noexcept {
        return static_cast<ErrorDomain::CodeType>(code_);
    }
    const ErrorDomain &Domain() const noexcept {
        return com::GetComErrorDomain();
    }
    ErrorDomain::SupportDataType SupportData() const noexcept {
        return data_;
    }
    String Message() const {
        String message = Domain().Message(Value());
        return detail_.empty() ? message : message + ": " + detail_;
    }
    bool operator==(const ErrorCode &other) const noexcept {
        return code_ == other.code_;
    }
    bool operator!=(const ErrorCode &other) const noexcept {
        return !(*this == other);
    }
    void ThrowAsException() const {
        Domain().ThrowAsException(*this);
    }
};
class Exception : public std::runtime_error {
    ErrorCode error_;

  public:
    explicit Exception(const ErrorCode &e) : std::runtime_error(e.Message()), error_(e) {}
    const ErrorCode &Error() const noexcept {
        return error_;
    }
};
} // namespace ara::core
namespace ara::com {
class ComException final : public core::Exception {
  public:
    using core::Exception::Exception;
};
inline void ComErrorDomain::ThrowAsException(const core::ErrorCode &e) const {
    throw ComException(e);
}
inline core::ErrorCode MakeErrorCode(ComErrc code, core::ErrorDomain::SupportDataType data = 0) noexcept {
    return {code, data};
}
} // namespace ara::com
namespace ara::core {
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
template <class T> class Future;
template <class T> struct ContinuationValue { using type = T; };
template <class T> struct ContinuationValue<Result<T>> { using type = T; };
template <class T> struct ContinuationValue<Future<T>> { using type = T; };

template <class T> class Future {
    // Signal cancellation before the async state's destructor joins its worker.
    std::shared_ptr<std::atomic<bool>> cancelled_;
    void cancel() noexcept {
        if (cancelled_)
            *cancelled_ = true;
    }
    std::future<Result<T>> future_;

  public:
    Future() = default;
    explicit Future(std::future<Result<T>> f, std::shared_ptr<std::atomic<bool>> flag = {})
        : cancelled_(std::move(flag)), future_(std::move(f)) {}
    Future(Future &&) = default;
    Future &operator=(Future &&other) noexcept {
        if (this != &other) {
            cancel();
            future_ = std::move(other.future_);
            cancelled_ = std::move(other.cancelled_);
        }
        return *this;
    }
    ~Future() {
        cancel();
    }
    template <class F> auto then(F &&fn) {
        using U = std::invoke_result_t<std::decay_t<F>, Result<T>>;
        using V = typename ContinuationValue<U>::type;
        auto flag = std::make_shared<std::atomic<bool>>(false);
        auto task = [flag, source = std::move(*this), cb = std::forward<F>(fn)]() mutable -> Result<V> {
            auto waitReady = [&](auto &pending) {
                while (!*flag &&
                       pending.wait_for(std::chrono::milliseconds(5)) == std::future_status::timeout) {
                }
                return !*flag;
            };
            if (!waitReady(source))
                return Result<V>::FromError(com::ComErrc::kCommunicationFailure);
            if constexpr (std::is_void_v<U>) {
                std::move(cb)(source.GetResult());
                return {};
            } else if constexpr (std::is_same_v<U, Future<V>>) {
                auto next = std::move(cb)(source.GetResult());
                if (!waitReady(next))
                    return Result<V>::FromError(com::ComErrc::kCommunicationFailure);
                return next.GetResult();
            } else {
                return std::move(cb)(source.GetResult());
            }
        };
        return Future<V>(std::async(std::launch::async, std::move(task)), flag);
    }
    bool valid() const noexcept {
        return future_.valid();
    }
    void wait() const {
        future_.wait();
    }
    template <class D> auto wait_for(D d) const {
        return future_.wait_for(d);
    }
    template <class Time> auto wait_until(Time time) const {
        return future_.wait_until(time);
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
            r.Error().ThrowAsException();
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
    void SetResult(Result<T> result) {
        promise_.set_value(std::move(result));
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
enum class ServiceState : std::uint8_t { kNotAvailable = 0, kAvailable = 1 };
using ServiceStateHandler = std::function<void(ServiceState)>;
enum class SubscriptionState { kNotSubscribed, kSubscriptionPending, kSubscribed };
// AMW extension. GetNewSamples retains its count-only result.
enum class SampleTakeStatus { kTaken, kBusy, kEmpty, kQuotaExhausted, kZeroLimit };
struct SampleTakeResult {
    size_t count;
    SampleTakeStatus status;
};
using EventReceiveHandler = std::function<void()>;
using SubscriptionStateChangeHandler = std::function<void(SubscriptionState)>;
template <class T> using SampleAllocateePtr = std::unique_ptr<T>;
template <class T> class SamplePtr {
    std::shared_ptr<T> sample_;

  public:
    SamplePtr() = default;
    SamplePtr(std::nullptr_t) noexcept {}
    SamplePtr &operator=(std::nullptr_t) noexcept {
        reset();
        return *this;
    }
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
template <class T = void> core::Result<T> fail(std::string reason, ComErrc code) {
    return core::Result<T>::FromError(core::ErrorCode(code, 0, std::move(reason)));
}
// Shared across all event types, service states and discovery watches. A callback
// must never wait for another callback which may itself be calling back into us.
struct CallbackScope {
    inline static thread_local unsigned depth{};
    CallbackScope() {
        ++depth;
    }
    ~CallbackScope() {
        --depth;
    }
    CallbackScope(const CallbackScope &) = delete;
    CallbackScope &operator=(const CallbackScope &) = delete;
};

// Serialize delivery per inbox, including same-thread reentry. Only the reservation
// is held across application code. Registration from a callback can always proceed.
struct Dispatch {
    std::mutex lock;
    std::condition_variable idle;
    std::thread::id owner;

    void wait(std::unique_lock<std::mutex> &guard) {
        if (!CallbackScope::depth)
            idle.wait(guard, [&] { return owner == std::thread::id{}; });
    }
    bool busy() const {
        return owner != std::thread::id{} && owner != std::this_thread::get_id();
    }
    struct Invocation : CallbackScope {
        Dispatch &dispatch;
        std::unique_lock<std::mutex> &guard;
        const std::thread::id previous;
        Invocation(Dispatch &d, std::unique_lock<std::mutex> &g) : dispatch(d), guard(g), previous(d.owner) {
            d.owner = std::this_thread::get_id();
        }
        ~Invocation() {
            if (!guard.owns_lock())
                guard.lock();
            dispatch.owner = previous;
            if (previous == std::thread::id{})
                dispatch.idle.notify_all();
        }
    };
    template <class F, class... Args>
    bool invoke(std::unique_lock<std::mutex> &guard, const std::shared_ptr<F> &handler, Args... args) {
        Invocation active(*this, guard);
        auto snapshot = handler;
        guard.unlock();
        // Handle exceptions before relocking so the remaining notifications can run.
        try {
            (*snapshot)(args...);
            return true;
        } catch (...) {
            return false;
        }
    }
};

// The worker owns its stop flag independently of the watch. Callback cancellation
// only signals it. External callers serialize the join, including after self-stop.
class Watch {
    // Callback captures and thread-local objects can call stop during thread teardown,
    // after the callback scope ends and while a controller is joining this worker.
    inline static thread_local bool worker_{};
    std::shared_ptr<std::atomic<bool>> stopped_ = std::make_shared<std::atomic<bool>>(false);
    std::thread thread_;
    std::mutex join_;

  public:
    template <class F> void start(F f) {
        std::lock_guard<std::mutex> guard(join_);
        thread_ = std::thread([stopped = stopped_, f = std::move(f)]() mutable {
            worker_ = true;
            while (!*stopped) {
                try {
                    f();
                } catch (...) {
                }
                if (!*stopped)
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        });
    }
    void stop() {
        *stopped_ = true;
        if (worker_ || CallbackScope::depth)
            return;
        std::lock_guard<std::mutex> guard(join_);
        if (thread_.joinable())
            thread_.join();
    }
    ~Watch() {
        *stopped_ = true;
        if (thread_.joinable()) {
            if (thread_.get_id() == std::this_thread::get_id())
                thread_.detach();
            else
                thread_.join();
        }
    }
};
struct Session {
    std::shared_ptr<amw::cm::Runtime> runtime;
    std::string port;
    bool someip{};
    amw::cm::CallIntervals intervals;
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
// Each proxy tracks its own callback, including when several proxies share a session.
class ServiceStatus {
    struct State : Dispatch {
        std::shared_ptr<Session> session;
        std::shared_ptr<ServiceStateHandler> callback;
        ServiceState previous{};
        ServiceState current() const {
            return session->online() ? ServiceState::kAvailable : ServiceState::kNotAvailable;
        }
    };
    std::shared_ptr<State> status_ = std::make_shared<State>();

  protected:
    auto amw_status_pump(const std::shared_ptr<Session> &session) {
        status_->session = session;
        return [s = status_] {
            std::unique_lock<std::mutex> guard(s->lock);
            if (!s->callback)
                return;
            auto now = s->current();
            if (now == s->previous)
                return;
            s->previous = now;
            s->invoke(guard, s->callback, now);
        };
    }

  public:
    core::Result<ServiceState> GetServiceState() const noexcept {
        try {
            return status_->current();
        } catch (...) {
            return core::Result<ServiceState>::FromError(ComErrc::kCommunicationFailure);
        }
    }
    void SetServiceStateChangeHandler(ServiceStateHandler handler) {
        if (!handler)
            throw std::invalid_argument("empty ServiceStateHandler");
        auto next = std::make_shared<ServiceStateHandler>(std::move(handler));
        std::unique_lock<std::mutex> guard(status_->lock);
        status_->wait(guard);
        status_->previous = status_->current();
        status_->callback.swap(next);
    }
    void UnsetServiceStateChangeHandler() noexcept {
        std::shared_ptr<ServiceStateHandler> old;
        std::unique_lock<std::mutex> guard(status_->lock);
        status_->wait(guard);
        status_->callback.swap(old);
    }
};
template <class T> struct Inbox : Dispatch {
    size_t quota{}, capacity{}, generation{};
    std::shared_ptr<std::atomic<size_t>> held = std::make_shared<std::atomic<size_t>>(0);
    std::deque<std::shared_ptr<const T>> queue;
    std::shared_ptr<const T> latest;
    bool field{}, changed{};
    struct Retry {
        std::chrono::steady_clock::time_point due{};
        std::chrono::milliseconds delay{};
        void schedule() {
            using namespace std::chrono;
            delay = delay.count() ? std::min(delay * 2, milliseconds(1000)) : milliseconds(100);
            due = steady_clock::now() + delay;
        }
    } retry;
    size_t receive_failures{}, receive_revision{};
    std::shared_ptr<EventReceiveHandler> receive;
    std::shared_ptr<SubscriptionStateChangeHandler> state;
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
        std::unique_lock<std::mutex> l(lock);
        if (busy())
            return; // Keep pending notifications for the next poll.
        auto now = status();
        if (now != previous) {
            previous = now;
            if (state)
                invoke(l, state, now);
        }
        if (!receive || !changed || queue.empty() || held->load() >= quota ||
            (retry.delay.count() && std::chrono::steady_clock::now() < retry.due))
            return;
        changed = false;
        const auto revision = receive_revision;
        const bool delivered = invoke(l, receive);
        if (!delivered)
            ++receive_failures;
        // A replacement or resubscription owns its own pending notification.
        if (revision != receive_revision)
            return;
        if (delivered || queue.empty()) {
            retry = {};
        } else {
            changed = true;
            retry.schedule();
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
        // Channel::push can release the last inbox on a CM receive thread. Keep
        // session ownership with the proxy so that thread cannot destroy its Runtime.
        box_->ready = [weak = std::weak_ptr<Session>(s), key] {
            auto session = weak.lock();
            return session && session->runtime->subscription_ready(key);
        };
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
            return fail("invalid sample count or unmapped event", ComErrc::kMaxSampleCountNotRealizable);
        if (!b.quota && b.latest) {
            b.queue.push_back(b.latest);
            b.changed = true;
        }
        b.quota = n;
        return {};
    }
    void Unsubscribe() noexcept {
        auto &b = *box_;
        std::unique_lock<std::mutex> l(b.lock);
        b.wait(l);
        ++b.generation;
        ++b.receive_revision;
        b.retry = {};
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
    size_t GetReceiveHandlerFailureCount() const noexcept {
        std::lock_guard<std::mutex> l(box_->lock);
        return box_->receive_failures;
    }
    void SetReceiveHandler(EventReceiveHandler h) {
        auto next = h ? std::make_shared<EventReceiveHandler>(std::move(h)) : nullptr;
        std::unique_lock<std::mutex> l(box_->lock);
        box_->wait(l);
        box_->receive.swap(next);
        ++box_->receive_revision;
        box_->retry = {};
        box_->changed = true;
    }
    void UnsetReceiveHandler() noexcept {
        SetReceiveHandler({});
    }
    void SetSubscriptionStateChangeHandler(SubscriptionStateChangeHandler h) {
        auto next = h ? std::make_shared<SubscriptionStateChangeHandler>(std::move(h)) : nullptr;
        std::unique_lock<std::mutex> l(box_->lock);
        box_->wait(l);
        box_->state.swap(next);
    }
    void UnsetSubscriptionStateChangeHandler() noexcept {
        SetSubscriptionStateChangeHandler({});
    }
    template <class F>
    core::Result<size_t> GetNewSamples(F &&fn, size_t limit = std::numeric_limits<size_t>::max()) {
        auto result = GetNewSamplesWithStatus(std::forward<F>(fn), limit);
        if (!result)
            return core::Result<size_t>::FromError(result.Error());
        return result->count;
    }
    template <class F>
    core::Result<SampleTakeResult>
    GetNewSamplesWithStatus(F &&fn, size_t limit = std::numeric_limits<size_t>::max()) {
        auto b = box_;
        std::unique_lock<std::mutex> l(b->lock);
        b->wait(l);
        if (!b->quota)
            return fail<SampleTakeResult>("not subscribed");
        if (b->busy())
            return SampleTakeResult{0, SampleTakeStatus::kBusy};
        if (!limit)
            return SampleTakeResult{0, SampleTakeStatus::kZeroLimit};
        if (b->queue.empty())
            return SampleTakeResult{0, SampleTakeStatus::kEmpty};
        Dispatch::Invocation active(*b, l);
        const auto generation = b->generation;
        size_t n = 0;
        limit = std::min(limit, b->queue.size());
        while (generation == b->generation && n < limit && !b->queue.empty() && b->held->load() < b->quota) {
            auto sample = std::move(b->queue.front());
            b->queue.pop_front();
            if (b->queue.empty())
                b->retry = {};
            ++*b->held;
            l.unlock();
            auto ptr = sample.get();
            SamplePtr<const T> loan(std::shared_ptr<const T>(
                ptr, [sample = std::move(sample), held = b->held](const T *) { --*held; }));
            fn(std::move(loan));
            ++n;
            l.lock();
        }
        return SampleTakeResult{n, n ? SampleTakeStatus::kTaken : SampleTakeStatus::kQuotaExhausted};
    }
};
// Serialized with each output's submission. Only successful CM queue admission starts a window.
class SendInterval {
    std::chrono::milliseconds minimum_{};
    std::optional<std::chrono::steady_clock::time_point> last_;
    std::weak_ptr<amw::cm::Runtime> target_;

  public:
    void reset(std::weak_ptr<amw::cm::Runtime> target, unsigned ms) {
        target_ = std::move(target);
        minimum_ = std::chrono::milliseconds(ms);
        last_.reset();
    }
    template <class F> amw::cm::Result submit(F send) {
        auto runtime = target_.lock();
        if (!runtime || !runtime->running())
            return {amw::cm::Code::not_running, "inactive publisher"};
        if (last_ && std::chrono::steady_clock::now() - *last_ < minimum_)
            return {amw::cm::Code::minimum_interval, "output"};
        auto result = send();
        if (result && minimum_.count())
            last_ = std::chrono::steady_clock::now();
        return result;
    }
};
template <class T> class Output {
    std::mutex mutex_;
    SendInterval interval_;
    std::function<amw::cm::Result(T)> send_;

  public:
    using SampleType = T;
    template <class F> void bind(F f, std::weak_ptr<amw::cm::Runtime> target, unsigned ms) {
        std::lock_guard<std::mutex> l(mutex_);
        interval_.reset(std::move(target), ms);
        send_ = std::move(f);
    }
    core::Result<void> Send(const T &v) {
        std::lock_guard<std::mutex> l(mutex_);
        return send_ ? core::Result<void>(interval_.submit([&] { return send_(v); }))
                     : fail("not offered", amw::cm::Code::not_running);
    }
    core::Result<SampleAllocateePtr<T>> Allocate() {
        return std::make_unique<T>();
    }
    core::Result<void> Send(SampleAllocateePtr<T> v) {
        if (!v)
            return fail("empty sample");
        std::lock_guard<std::mutex> l(mutex_);
        return send_ ? core::Result<void>(interval_.submit([&] { return send_(std::move(*v)); }))
                     : fail("not offered", amw::cm::Code::not_running);
    }
};
template <class T, bool Writable> class OutputField {
    using Getter = std::function<core::Future<T>()>;
    using Setter = std::function<core::Future<T>(const T &)>;
    Getter get_;
    Setter set_;
    std::mutex mutex_;
    std::optional<T> value_;
    SendInterval interval_;
    std::function<amw::cm::Result(T)> send_;

  public:
    using FieldType = T;
    void RegisterGetHandler(Getter handler) {
        if (!handler)
            throw std::invalid_argument("empty GetHandler");
        std::lock_guard<std::mutex> lock(mutex_);
        get_ = std::move(handler);
    }
    template <bool B = Writable, std::enable_if_t<B && Writable, int> = 0>
    void RegisterSetHandler(Setter handler) {
        if (!handler)
            throw std::invalid_argument("empty SetHandler");
        std::lock_guard<std::mutex> lock(mutex_);
        set_ = std::move(handler);
    }
    // Do not hold the field mutex across application code or a future wait.
    std::any read() {
        Getter handler;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            handler = get_;
        }
        if (!handler)
            return {}; // default Get reads the binding's current value
        return handler().get();
    }
    std::any write(const std::any &input) {
        Setter handler;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            handler = set_;
        }
        auto effective = handler(std::any_cast<const T &>(input)).get();
        std::lock_guard<std::mutex> lock(mutex_);
        value_ = effective;
        return effective;
    }
    core::Result<void> Update(const T &value) {
        std::lock_guard<std::mutex> l(mutex_);
        if (send_) {
            auto r = interval_.submit([&] { return send_(value); });
            if (!r && r.code != amw::cm::Code::not_running)
                return core::Result<void>(r);
        }
        value_ = value;
        return {};
    }
    template <class F, class G>
    void bind(F init, G send, std::weak_ptr<amw::cm::Runtime> target, unsigned ms) {
        std::lock_guard<std::mutex> l(mutex_);
        if (!value_)
            throw ComException(MakeErrorCode(ComErrc::kFieldValueNotInitialized));
        if (Writable && !set_)
            throw ComException(MakeErrorCode(ComErrc::kFieldSetHandlerNotSet));
        init(*value_);
        interval_.reset(std::move(target), ms);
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
    std::string offer_key;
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
            auto result = s->runtime->start_service(amw::cm::MethodDispatch::sequential, s->intervals);
            if (!result)
                throw std::runtime_error(result.detail);
            ref = s;
        }
        return {route, std::move(s)};
    }
    static List candidates(const std::vector<Route> &routes) {
        List result;
        for (auto &r : routes)
            result.push_back(connect(r));
        return result;
    }
    static List online(const List &all) {
        List result;
        for (auto &h : all)
            if (h.session->online())
                result.push_back(h);
        return result;
    }
    template <class I> static core::Result<List> find(const I &instance) {
        try {
            auto all = candidates(Derived::Find(instance));
            auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            for (;;) {
                auto visible = online(all);
                if (visible.size() == all.size() || std::chrono::steady_clock::now() >= deadline)
                    return visible;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        } catch (const std::invalid_argument &e) {
            return fail<List>(e.what(), ComErrc::kInstanceIDNotResolvable);
        } catch (const std::exception &e) {
            return fail<List>(e.what(), amw::cm::Code::transport_error);
        }
    }
    template <class I>
    static core::Result<FindServiceHandle> watch(FindServiceHandler<H> cb, const I &instance) {
        if (!cb)
            return fail<FindServiceHandle>("empty find handler");
        try {
            auto all = candidates(Derived::Find(instance));
            auto watcher = std::make_shared<Watch>();
            watcher->start([weak = std::weak_ptr<Watch>(watcher), cb = std::move(cb), all = std::move(all),
                            previous = std::optional<List>{}]() mutable {
                auto available = online(all);
                if (previous && available == *previous)
                    return;
                previous = available;
                if (auto token = weak.lock()) {
                    CallbackScope active;
                    cb(std::move(available), FindServiceHandle(token));
                }
            });
            return FindServiceHandle(watcher);
        } catch (const std::invalid_argument &e) {
            return fail<FindServiceHandle>(e.what(), ComErrc::kInstanceIDNotResolvable);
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
        auto cancelled = std::make_shared<std::atomic<bool>>(false);
        return core::Future<T>(
            std::async(std::launch::async,
                       [session, cancelled, key = std::move(key), input = std::move(input)] {
                           struct Release {
                               Session &s;
                               ~Release() {
                                   --s.calls;
                               }
                           } release{*session};
                           std::any output;
                           auto result = session->runtime->call_cancellable(
                               key, input, output, std::chrono::seconds(2), cancelled.get());
                           if (!result)
                               return core::Result<T>::FromError(core::ErrorCode(std::move(result)));
                           return core::Result<T>::FromValue(std::any_cast<T>(std::move(output)));
                       }),
            cancelled);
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
// Kernel lifetime prevents stale registrations after a process exits.
class OfferLease {
#ifdef __linux__
    int fd_ = -1;
#elif defined(_WIN32)
    HANDLE event_ = nullptr;
#else
    static inline std::mutex mutex_;
    static inline std::set<std::string> registry_;
    std::string held_;
#endif
  public:
    OfferLease() = default;
    OfferLease(const OfferLease &) = delete;
    OfferLease &operator=(const OfferLease &) = delete;
    bool acquire(const std::string &key) {
        std::uint64_t hash = 14695981039346656037ULL;
        for (unsigned char c : key)
            hash = (hash ^ c) * 1099511628211ULL;
        auto name = "amw.offer." + std::to_string(hash);
#ifdef __linux__
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::copy(name.begin(), name.end(), address.sun_path + 1);
        fd_ = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd_ < 0)
            throw std::runtime_error("cannot allocate offer socket");
        if (::bind(fd_, reinterpret_cast<sockaddr *>(&address),
                   offsetof(sockaddr_un, sun_path) + 1 + name.size()) != 0) {
            int reason = errno;
            release();
            if (reason == EADDRINUSE)
                return false;
            throw std::runtime_error("cannot register local offer");
        }
#elif defined(_WIN32)
        event_ = CreateEventA(nullptr, TRUE, FALSE, name.c_str());
        if (!event_)
            throw std::runtime_error("cannot register local offer");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            release();
            return false;
        }
#else
        std::lock_guard<std::mutex> lock(mutex_);
        if (!registry_.insert(name).second)
            return false;
        held_ = std::move(name);
#endif
        return true;
    }
    void release() noexcept {
#ifdef __linux__
        if (fd_ >= 0)
            ::close(std::exchange(fd_, -1));
#elif defined(_WIN32)
        if (event_)
            CloseHandle(std::exchange(event_, nullptr));
#else
        std::lock_guard<std::mutex> lock(mutex_);
        registry_.erase(held_);
        held_.clear();
#endif
    }
    ~OfferLease() {
        release();
    }
};
class Provider {
    OfferLease lease_;
    MethodCallProcessingMode mode_;
    std::shared_ptr<amw::cm::Runtime> runtime_;
    std::mutex lifecycle_;
    static inline thread_local const Provider *executing_{};

  protected:
    Route route_;
    explicit Provider(Route route, MethodCallProcessingMode mode) : mode_(mode), route_(std::move(route)) {}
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
        try {
            if (!lease_.acquire(route_.offer_key))
                return {};
            runtime_ = create();
            using amw::cm::MethodDispatch;
            auto dispatch = mode_ == MethodCallProcessingMode::kPoll    ? MethodDispatch::poll
                            : mode_ == MethodCallProcessingMode::kEvent ? MethodDispatch::concurrent
                                                                        : MethodDispatch::sequential;
            auto result = runtime_->start_service(dispatch, {});
            if (result)
                return {};
            clear();
            return core::Result<void>(std::move(result));
        } catch (const ComException &e) {
            clear();
            return core::Result<void>::FromError(e.Error());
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
        lease_.release();
    }

  public:
    bool ProcessNextMethodCall() noexcept {
        if (mode_ != MethodCallProcessingMode::kPoll || executing_ == this)
            return false;
        std::shared_ptr<amw::cm::Runtime> runtime;
        {
            std::lock_guard<std::mutex> lock(lifecycle_);
            runtime = runtime_;
        }
        return runtime && runtime->process_next_method_call();
    }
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
