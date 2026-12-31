#include <ara/com/com_error_domain.h>
#include <ara/com/runtime.h>
#ifdef __linux__
#include <sys/wait.h>
#endif
#include <ara/com/service/sample_ptr.h>
#include <ara/core/promise.h>
#include <cassert>
#include <chrono>
#include <demo/perception_proxy.h>
#include <demo/perception_skeleton.h>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
using ara::com::ComErrc;
using ara::com::InstanceIdentifier;
using Mode = ara::com::MethodCallProcessingMode;
using ara::com::SampleTakeStatus;
using ara::com::SubscriptionState;
using ara::core::InstanceSpecifier;
using Proxy = demo::proxy::PerceptionProxy;
using Frame = amw_generated::demo_Frame;
using Health = amw_generated::demo_Health;
struct Service final : demo::skeleton::PerceptionSkeleton {
    using PerceptionSkeleton::PerceptionSkeleton;
    ~Service() override {
        StopOfferService();
    }
#ifdef AMW_TEST_RPC
    static ara::core::Future<Health> ready(Health value) {
        ara::core::Promise<Health> promise;
        auto future = promise.get_future();
        promise.set_value(value);
        return future;
    }
    void install_setter() {
        health.RegisterSetHandler([](Health value) {
            value.code += 1;
            return ready(value);
        });
    }
    std::atomic<unsigned> active{}, peak{};
    std::atomic<bool> release{};
    std::thread::id caller;
    ara::core::Future<checkOutput> check(const Health &request) override {
        ara::core::Promise<checkOutput> response;
        auto future = response.get_future();
        if (request.code == 88) {
            auto n = ++active;
            auto previous = peak.load();
            while (previous < n && !peak.compare_exchange_weak(previous, n)) {
            }
            auto deadline = std::chrono::steady_clock::now() + 1s;
            while (!release && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(1ms);
            --active;
        }
        if (request.code == 77)
            caller = std::this_thread::get_id();
        if (request.code == 501)
            throw std::runtime_error("injected");
        response.set_value({!request.healthy, request.code + 1});
        return future;
    }
#endif
};
template <class F> void until(F condition) {
    auto deadline = std::chrono::steady_clock::now() + 5s;
    do {
        if (condition())
            return;
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < deadline);
    assert(false && "timed out");
}
// P4 dispatch. Two client ports give independent call windows.
#ifdef AMW_TEST_RPC
void exercise_dispatch(Mode mode) {
    Service service(InstanceSpecifier("camera_front/perception"), mode);
    service.install_setter();
    assert(service.health.Update({true, 8}));
    assert(service.OfferService());
    auto a = Proxy::FindService(InstanceSpecifier("monitor/perception"));
    auto b = Proxy::FindService(InstanceSpecifier("recorder/perception"));
    assert(a && a->size() == 1 && b && b->size() == 1);
    Proxy first(a->front()), second(b->front());
    auto x = first.check({false, 88});
    until([&] { return service.active == 1; });
    auto y = second.check({false, 88});
    if (mode == Mode::kEvent)
        until([&] { return service.active == 2; });
    else {
        assert(y.wait_for(150ms) == std::future_status::timeout);
        assert(service.peak == 1);
    }
    service.release = true;
    assert(x.get().code == 89 && y.get().code == 89);
    assert(service.peak == (mode == Mode::kEvent ? 2u : 1u));
    service.StopOfferService();
}
#endif

void exercise_discovery() {
    InstanceSpecifier fleet("fleet/all");
    auto ids = ara::com::ResolveInstanceIDs(fleet);
    assert(ids && ids->size() == 2 && ids->front().ToString() == "front" && ids->back().ToString() == "rear");
    auto blocked = Proxy::FindService(InstanceSpecifier("fleet/blocked"));
    assert(blocked && blocked->empty());
    std::atomic<int> visible{-1};
    auto watch = Proxy::StartFindService(
        [&](auto handles, auto) {
            int mask = 0;
            for (auto &h : handles)
                mask |= h.GetInstanceId().ToString() == "front" ? 1 : 2;
            visible = mask;
        },
        fleet);
    assert(watch);
    until([&] { return visible == 1; });
    Service rear(InstanceSpecifier("camera_rear/perception"), Mode::kPoll);
    assert(!rear.ProcessNextMethodCall());
#ifdef AMW_TEST_RPC
    rear.install_setter();
    rear.health.RegisterGetHandler([] { return Service::ready({true, 66}); });
    assert(rear.health.Update({true, 19}));
#endif
    assert(rear.OfferService());
    until([&] { return visible == 3; });
    auto both = Proxy::FindService(fleet);
    assert(both && both->size() == 2);
    auto selected = Proxy::FindService(InstanceSpecifier("fleet/new"));
    assert(selected && selected->size() == 1 && selected->front() == both->back());
#ifdef AMW_TEST_RPC
    Proxy client(selected->front());
    auto pending = client.check({true, 77});
    assert(pending.wait_for(60ms) == std::future_status::timeout);
    until([&] { return rear.ProcessNextMethodCall(); });
    assert(rear.caller == std::this_thread::get_id() && pending.get().code == 78);
    auto field = client.health.Get();
    until([&] { return rear.ProcessNextMethodCall(); });
    assert(field.get().code == 66);
    auto set = client.health.Set({false, 20});
    until([&] { return rear.ProcessNextMethodCall(); });
    assert(set.get().code == 21);
    assert(!rear.ProcessNextMethodCall());
    // Drop an in-flight poll request. Its late reply must not satisfy the next request.
    std::this_thread::sleep_for(150ms);
    auto start = std::chrono::steady_clock::now();
    {
        auto cancelled = client.check({true, 75});
        assert(cancelled.wait_for(60ms) == std::future_status::timeout);
    }
    assert(std::chrono::steady_clock::now() - start < 1s);
    until([&] { return rear.ProcessNextMethodCall(); });
    // Stop must wait for a user-triggered dispatch without holding the RPC queue lock.
    std::this_thread::sleep_for(150ms);
    auto slow = client.check({true, 88});
    auto processing =
        std::async(std::launch::async, [&] { until([&] { return rear.ProcessNextMethodCall(); }); });
    until([&] { return rear.active == 1; });
    auto stop = std::async(std::launch::async, [&] { rear.StopOfferService(); });
    assert(stop.wait_for(50ms) == std::future_status::timeout);
    rear.release = true;
    processing.get();
    stop.get();
    assert(!rear.ProcessNextMethodCall());
    slow.wait();
#endif
    rear.StopOfferService();
    until([&] { return visible == 1; });
    Proxy::StopFindService(*watch);
    Proxy::StopFindService(*watch);
}

// Two different payload types must share the same callback context. Feed the
// real inboxes directly to keep both second samples queued at the barrier.
void exercise_inboxes() {
    using namespace ara::com::detail;
    auto session = std::make_shared<Session>();
    auto sendA = listener<int>(*session, "a", false, 2);
    auto sendB = listener<long>(*session, "b", false, 2);
    Event<int> a;
    Event<long> b;
    a.bind(session, "a");
    b.bind(session, "b");
    assert(a.Subscribe(2) && b.Subscribe(2));
    for (int value : {1, 2}) {
        sendA(std::make_shared<int>(value), {});
        sendB(std::make_shared<long>(value), {});
    }
    std::atomic<int> entered{}, finished{};
    auto take = [&](auto &source, auto &other) {
        auto n = source.GetNewSamples(
            [&](auto sample) {
                assert(*sample == 1);
                ++entered;
                until([&] { return entered == 2; });
                other.UnsetReceiveHandler();
                other.UnsetSubscriptionStateChangeHandler();
                auto busy = other.GetNewSamplesWithStatus([](auto) { assert(false); });
                assert(busy && busy->count == 0 && busy->status == SampleTakeStatus::kBusy);
                assert(other.GetNewSamples([](auto) { assert(false); }).Value() == 0);
                ++finished;
                until([&] { return finished == 2; });
            },
            1);
        assert(n && *n == 1);
    };
    std::thread first([&] { take(a, b); });
    take(b, a);
    first.join();
    auto ignore = [](auto) { assert(false); };
    assert(a.GetNewSamplesWithStatus(ignore, 0)->status == SampleTakeStatus::kZeroLimit);
    auto taken = a.GetNewSamplesWithStatus([](auto v) { assert(*v == 2); });
    assert(taken && taken->count == 1 && taken->status == SampleTakeStatus::kTaken);
    assert(a.GetNewSamplesWithStatus(ignore)->status == SampleTakeStatus::kEmpty);
    a.Unsubscribe();
    assert(!a.GetNewSamplesWithStatus(ignore) && !a.GetNewSamples(ignore));
    assert(a.Subscribe(1));
    ara::com::SamplePtr<const int> held;
    sendA(std::make_shared<int>(3), {});
    assert(a.GetNewSamples([&](auto v) { held = std::move(v); }).Value() == 1);
    sendA(std::make_shared<int>(4), {});
    auto full = a.GetNewSamplesWithStatus(ignore);
    assert(full && full->count == 0 && full->status == SampleTakeStatus::kQuotaExhausted);
    held.Reset();
    assert(a.GetNewSamples([](auto v) { assert(*v == 4); }).Value() == 1);
    try {
        b.GetNewSamples([](auto v) {
            assert(*v == 2);
            throw std::runtime_error("injected sample failure");
        });
        assert(false);
    } catch (const std::runtime_error &) {
    }
    assert(a.GetFreeSampleCount() == 1 && b.GetFreeSampleCount() == 2);
    sendB(std::make_shared<long>(3), {});
    sendB(std::make_shared<long>(4), {});
    auto n = b.GetNewSamples([&](auto v) {
        assert(*v == 3);
        b.Unsubscribe();
        assert(b.Subscribe(2));
        sendB(std::make_shared<long>(5), {});
    });
    assert(n && *n == 1);
    assert(b.GetNewSamples([](auto v) { assert(*v == 5); }).Value() == 1);
}

// Drive the real inbox without a polling thread so expiry, reentry and handler
// changes can be checked without relying on the speed of the test host.
void exercise_receive_retry() {
    using namespace ara::com::detail;
    auto session = std::make_shared<Session>();
    auto send = listener<int>(*session, "event", false, 3);
    Event<int> event;
    event.bind(session, "event");
    auto channel = std::any_cast<std::shared_ptr<Channel<int>>>(session->channels.at("event"));
    auto box = channel->sinks.front().lock();
    box->ready = [] { return true; };
    assert(event.Subscribe(3));
    auto pump = event.pump();
    unsigned calls = 0;
    event.SetSubscriptionStateChangeHandler([](auto) { throw std::runtime_error("state"); });
    event.SetReceiveHandler([&] {
        if (++calls == 1)
            assert(event.GetNewSamples([](auto v) { assert(*v == 1); }, 1).Value() == 1);
        throw std::runtime_error("receive");
    });
    for (int i : {1, 2})
        send(std::make_shared<int>(i), {});
    // Even a throwing state handler must leave the receive notification runnable.
    for (auto delay : {100ms, 200ms, 400ms, 800ms, 1000ms, 1000ms}) {
        box->retry.due = std::chrono::steady_clock::now();
        pump();
        assert(box->retry.delay == delay && box->changed);
        assert(event.GetReceiveHandlerFailureCount() == calls);
        box->retry.due = std::chrono::steady_clock::now() + 1h;
        pump();
        assert(event.GetReceiveHandlerFailureCount() == calls);
    }
    assert(calls == 6);
    event.SetReceiveHandler([&] {
        assert(event.GetNewSamples([](auto v) { assert(*v == 2); }).Value() == 1);
        throw 1; // Nothing left to retry.
    });
    pump();
    assert(!box->changed && box->retry.delay == 0ms && event.GetReceiveHandlerFailureCount() == 7);
    bool received = false;
    event.SetReceiveHandler([&] {
        event.SetReceiveHandler([&] { received = true; });
        throw 2;
    });
    send(std::make_shared<int>(3), {});
    pump();
    assert(box->retry.delay == 0ms);
    pump();
    assert(received);
    event.SetReceiveHandler([&] {
        event.Unsubscribe();
        assert(event.Subscribe(3));
        send(std::make_shared<int>(4), {});
        throw 3;
    });
    pump();
    assert(box->retry.delay == 0ms && box->changed);
    event.UnsetReceiveHandler();
    pump();
    assert(event.GetNewSamples([](auto v) { assert(*v == 4); }).Value() == 1);
    assert(event.GetReceiveHandlerFailureCount() == 9);
}

void exercise_inbox_lifetime() {
    using namespace ara::com::detail;
    auto session = std::make_shared<Session>();
    std::weak_ptr<Session> lifetime = session;
    listener<int>(*session, "a", false, 1);
    auto channel = std::any_cast<std::shared_ptr<Channel<int>>>(session->channels.at("a"));
    std::shared_ptr<Inbox<int>> in_flight;
    {
        Event<int> event;
        event.bind(session, "a");
        assert(event.Subscribe(1));
        // Model Channel::push paused after locking its weak sink.
        in_flight = channel->sinks.front().lock();
        assert(in_flight);
        event.Unsubscribe();
    }
    session.reset();
    assert(lifetime.expired());
    assert(!in_flight->ready());
    in_flight->push(std::make_shared<int>(1));
    assert(in_flight->queue.empty());
}

void exercise_watch_cleanup(bool self_stop) {
    struct Cleanup {
        std::optional<ara::com::FindServiceHandle> handle;
        std::atomic<bool> &finished;
        explicit Cleanup(std::atomic<bool> &flag) : finished(flag) {}
        ~Cleanup() {
            assert(handle);
            Proxy::StopFindService(*handle);
            finished = true;
        }
    };
    std::atomic<bool> ready{}, invoked{}, finished{};
    auto cleanup = std::make_shared<Cleanup>(finished);
    auto watch = Proxy::StartFindService(
        [&, cleanup](auto, auto token) {
            until([&] { return ready.load(); });
            cleanup->handle = token;
            if (self_stop)
                Proxy::StopFindService(token);
            invoked = true;
        },
        InstanceSpecifier("fleet/blocked"));
    assert(watch);
    cleanup.reset(); // Release the last capture on the worker during teardown.
    ready = true;
    until([&] { return invoked && (!self_stop || finished); });
    Proxy::StopFindService(*watch);
    assert(finished);
}

void exercise_cross_stop() {
    InstanceSpecifier required("monitor/perception");
    std::atomic<bool> ready{}, release{};
    std::atomic<int> entered{}, stopped{};
    std::vector<ara::com::FindServiceHandle> handles;
    for (int i : {0, 1}) {
        auto watch = Proxy::StartFindService(
            [&, i](auto, auto) {
                ++entered;
                until([&] { return ready && entered == 2; });
                Proxy::StopFindService(handles[1 - i]);
                ++stopped;
                until([&] { return release.load(); });
            },
            required);
        assert(watch);
        handles.push_back(watch.Value());
    }
    ready = true;
    until([&] { return stopped == 2; });
    auto stop = std::async(std::launch::async, [&] { Proxy::StopFindService(handles[0]); });
    assert(stop.wait_for(50ms) == std::future_status::timeout);
    release = true;
    stop.get();
    Proxy::StopFindService(handles[1]);
}

void exercise_callback_cycle() {
    using State = ara::com::ServiceState;
    Service server(InstanceSpecifier("camera_front/perception"));
#ifdef AMW_TEST_RPC
    server.install_setter();
    assert(server.health.Update({true, 7}));
#endif
    assert(server.OfferService());
    auto handles = Proxy::FindService(InstanceSpecifier("monitor/perception"));
    assert(handles && handles->size() == 1);
    exercise_cross_stop(); // The vSomeIP routing host must still be running.
    std::atomic<int> notifications{};
    std::thread::id poll_thread;
    std::atomic<bool> ready{}, paused{}, resume{}, sampling{}, offline{}, replaced{}, release{};
    Proxy client(handles->front());
    assert(client.GetServiceState().Value() == State::kAvailable);
    client.SetServiceStateChangeHandler([&](State state) {
        assert(state == State::kNotAvailable);
        assert(poll_thread == std::this_thread::get_id());
        offline = true;
        assert(client.frame.GetNewSamples([](auto) { assert(false); }).Value() == 0);
        until([&] { return replaced.load(); });
        until([&] { return release.load(); });
    });
    client.frame.SetReceiveHandler([&] {
        if (++notifications == 1) {
            poll_thread = std::this_thread::get_id();
            throw std::runtime_error("retry without a second frame");
        }
        assert(poll_thread == std::this_thread::get_id());
        ready = true;
    });
    assert(client.frame.Subscribe(2));
    until([&] { return client.frame.GetSubscriptionState() == SubscriptionState::kSubscribed; });
    Frame frame{};
    frame.frame_id = 77;
    assert(server.frame.Send(frame));
    until([&] { return ready.load(); });
    assert(notifications == 2 && client.frame.GetReceiveHandlerFailureCount() == 1);
    // Pause between poll passes so the next service change overlaps a business take.
    client.health.SetSubscriptionStateChangeHandler([&](auto state) {
        if (state == SubscriptionState::kSubscribed) {
            assert(poll_thread == std::this_thread::get_id());
            paused = true;
            until([&] { return resume.load(); });
        }
    });
    assert(client.health.Subscribe(2));
    until([&] { return paused.load(); });
    std::thread sample([&] {
        auto n = client.frame.GetNewSamples([&](auto v) {
            assert(poll_thread != std::this_thread::get_id());
            assert(v->frame_id == 77);
            sampling = true;
            until([&] { return offline.load(); });
            client.SetServiceStateChangeHandler([](State) { assert(false); });
            client.UnsetServiceStateChangeHandler();
            replaced = true;
        });
        assert(n && *n == 1);
    });
    until([&] { return sampling.load(); });
    server.StopOfferService();
    until([&] { return client.GetServiceState().Value() == State::kNotAvailable; });
    resume = true;
    until([&] { return replaced.load(); });
    sample.join();
    // Even after callback-side removal, external unregister drains the old invocation.
    auto unset = std::async(std::launch::async, [&] { client.UnsetServiceStateChangeHandler(); });
    assert(unset.wait_for(50ms) == std::future_status::timeout);
    release = true;
    unset.get();
    assert(client.frame.GetFreeSampleCount() == 2);
}

int main(int argc, char **argv) {
    if (argc > 1) {
        if (std::string(argv[1]) == "callbacks") {
            exercise_inboxes();
            exercise_receive_retry();
            exercise_inbox_lifetime();
            exercise_watch_cleanup(true);
            exercise_watch_cleanup(false);
            exercise_callback_cycle();
            return 0;
        }
        if (std::string(argv[1]) == "duplicate") {
            Service other(InstanceSpecifier("camera_front/perception"));
#ifdef AMW_TEST_RPC
            assert(other.health.Update({true, 7}));
#endif
            assert(other.OfferService());
            assert(other.frame.Send(Frame{}).Error() == ComErrc::kServiceNotOffered);
            return 0;
        }
#ifdef AMW_TEST_RPC
        exercise_dispatch(std::string(argv[1]) == "concurrent" ? Mode::kEvent : Mode::kEventSingleThread);
#endif
        return 0;
    }
    ara::core::Promise<int> source;
    auto before = source.get_future();
    auto chain =
        before.then([](auto r) { return ara::core::Result<int>::FromValue(r.Value() + 1); }).then([](auto r) {
            ara::core::Promise<int> p;
            p.set_value(*r + 1);
            return p.get_future();
        });
    assert(!before.valid() && !chain.is_ready());
    source.set_value(40);
    assert(chain.get() == 42);
    ara::core::Promise<int> pending;
    {
        auto dropped = pending.get_future().then([](auto) { assert(false); });
    }
    pending.set_value(1);
    auto code = ara::com::MakeErrorCode(ComErrc::kServiceNotOffered, 17);
    assert(code.Value() == 11 && code.SupportData() == 17 && code.Domain().Id() == 0x8000000000001267ULL);
    assert(code.Domain() == ara::com::GetComErrorDomain() && std::string(code.Domain().Name()) == "Com");
    ara::core::Promise<int> promise;
    auto failed = promise.get_future();
    promise.SetError(code);
    assert(failed.is_ready());
    try {
        failed.get();
        assert(false);
    } catch (const ara::com::ComException &e) {
        assert(e.Error() == code);
    }

    InstanceSpecifier required("monitor/perception");
    auto resolved = ara::com::runtime::ResolveInstanceIDs(required);
    assert(resolved && resolved->size() == 1 && resolved->front().ToString() == "front");
    assert(ara::com::runtime::ResolveInstanceIDs(InstanceSpecifier("bad/port")).Error() ==
           ComErrc::kInstanceIDNotResolvable);
    assert(!Proxy::FindService(InstanceSpecifier("camera_front/perception")));
    assert(!Proxy::FindService(InstanceIdentifier::Create("front"))); // two local client ports
    Service server(InstanceSpecifier("camera_front/perception"));
    Service duplicate(InstanceIdentifier::Create("front"));
    assert(!server.frame.Send(Frame{}));
#ifdef AMW_TEST_RPC
    assert(server.OfferService().Error() == ComErrc::kFieldValueNotInitialized);
    assert(server.health.Update({true, 7}));
    assert(server.OfferService().Error() == ComErrc::kFieldSetHandlerNotSet);
    server.install_setter();
    duplicate.install_setter();
    assert(duplicate.health.Update({true, 8}));
#endif
    assert(server.OfferService());
    assert(server.OfferService());
    assert(duplicate.OfferService());
    assert(duplicate.frame.Send(Frame{}).Error() == ComErrc::kServiceNotOffered);
    duplicate.StopOfferService();
#ifdef __linux__
    auto pid = fork();
    assert(pid >= 0);
    if (!pid) {
        execl("/proc/self/exe", "ara_service_test", "duplicate", nullptr);
        _exit(127);
    }
    int status = 0;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
#endif
    exercise_discovery();
    std::atomic<int> visible{-1};
    auto watching = Proxy::StartFindService(
        [&](auto handles, auto) { visible = static_cast<int>(handles.size()); }, required);
    assert(watching);
    until([&] { return visible == 1; });
    {
        auto result = Proxy::FindService(required);
        assert(result && result->size() == 1);
        Proxy client(result->front());
        using State = ara::com::ServiceState;
        assert(client.GetServiceState().Value() == State::kAvailable);
        std::atomic<State> state{State::kAvailable};
        client.SetServiceStateChangeHandler([&](auto s) { state = s; });
        assert(client.GetHandle().GetInstanceId().toString() == "front");
        std::atomic<unsigned> notified{}, subscribed{};
        client.frame.SetReceiveHandler([&] { ++notified; });
        client.frame.SetSubscriptionStateChangeHandler([&](auto state) {
            if (state == SubscriptionState::kSubscribed)
                ++subscribed;
        });
        assert(!client.frame.Subscribe(0));
        assert(!client.frame.Subscribe(99999));
        assert(client.frame.Subscribe(1));
        assert(client.frame.Subscribe(2).Error() == ComErrc::kMaxSampleCountNotRealizable);
        until([&] { return subscribed > 0; });
        Frame invalid;
        invalid.objects.resize(129);
        assert(!server.frame.Send(invalid)); // failed admission must not start a window
        auto allocated = server.frame.Allocate();
        assert(allocated);
        allocated.Value()->frame_id = 123;
        assert(server.frame.Send(std::move(allocated).Value()));
        assert(server.frame.Send(Frame{}).Error() == ComErrc::kMinimumSendIntervalViolationError);
        std::this_thread::sleep_for(140ms);
        until([&] { return notified > 0; });
        ara::com::SamplePtr<const Frame> held;
        auto count = client.frame.GetNewSamples([&](auto sample) { held = std::move(sample); }, 1);
        assert(count && *count == 1 && held->frame_id == 123);
        assert(!client.frame.GetFreeSampleCount());
        Frame next;
        next.frame_id = 124;
        assert(server.frame.Send(next));
        assert(client.frame.GetNewSamples([](auto) { assert(false); }).Value() == 0);
        assert(held.Get() == held.get());
        held = nullptr;
        assert(client.frame.GetFreeSampleCount() == 1);
        bool read = false;
        until([&] {
            client.frame.GetNewSamples([&](auto sample) { read = sample->frame_id == 124; });
            return read;
        });
        client.frame.Unsubscribe();
        assert(client.frame.GetSubscriptionState() == SubscriptionState::kNotSubscribed);
        client.frame.UnsetReceiveHandler();
        client.frame.UnsetSubscriptionStateChangeHandler();
        assert(!client.frame.GetNewSamples([](auto) {}));
        assert(client.frame.Subscribe(2));
        std::atomic<bool> drained{};
        client.frame.SetReceiveHandler([&] {
            auto taken = client.frame.GetNewSamples([&](auto sample) {
                assert(sample->frame_id == 125);
                client.frame.Unsubscribe();
                client.frame.UnsetReceiveHandler();
            });
            drained = taken && *taken == 1;
        });
        std::this_thread::sleep_for(140ms);
        next.frame_id = 125;
        assert(server.frame.Send(next));
        until([&] { return drained.load(); });
        assert(client.frame.GetSubscriptionState() == SubscriptionState::kNotSubscribed);
        assert(client.frame.Subscribe(2));
#ifdef AMW_TEST_RPC
        assert(client.health.Subscribe(3));
        auto initial = client.health.Get().GetResult();
        assert(initial && initial->code == 7);
        assert(client.health.Get().GetResult().Error() == ComErrc::kMinimumSendIntervalViolationError);
        auto set = client.health.Set({false, 8}).get();
        assert(!set.healthy && set.code == 9);
        assert(client.health.Set({true, 10}).GetResult().Error() ==
               ComErrc::kMinimumSendIntervalViolationError);
        bool updated = false;
        until([&] {
            client.health.GetNewSamples([&](auto sample) { updated = sample->code == 9; });
            return updated;
        });
        auto continuation = client.check({false, 41}).then([](auto r) { return r.Value().code; });
        assert(continuation.get() == 42);
        assert(client.check({true, 42}).GetResult().Error() == ComErrc::kMinimumSendIntervalViolationError);
        assert(server.health.Update({false, 11}));
        assert(server.health.Update({true, 12}).Error() == ComErrc::kMinimumSendIntervalViolationError);
        std::this_thread::sleep_for(150ms);
        assert(client.check({false, 501}).GetResult().Error() == ComErrc::kCommunicationFailure);
        std::this_thread::sleep_for(150ms);
        assert(client.check({true, 1}).get().code == 2);
#endif
#ifndef AMW_TEST_RPC
        server.StopOfferService();
        until([&] { return visible == 0 && state == State::kNotAvailable; });
        assert(client.GetServiceState().Value() == State::kNotAvailable);
        assert(client.frame.GetSubscriptionState() == SubscriptionState::kSubscriptionPending);
        assert(server.OfferService());
        until([&] { return client.frame.GetSubscriptionState() == SubscriptionState::kSubscribed; });
        next.frame_id = 126;
        assert(server.frame.Send(next));
        read = false;
        until([&] {
            client.frame.GetNewSamples([&](auto sample) { read = sample->frame_id == 126; });
            return read;
        });
        until([&] { return visible == 1 && state == State::kAvailable; });
#endif
        client.UnsetServiceStateChangeHandler();
        std::atomic<bool> cancelled{};
        auto once = Proxy::StartFindService(
            [&](auto, auto token) {
                Proxy::StopFindService(token);
                cancelled = true;
            },
            required);
        assert(once);
        until([&] { return cancelled.load(); });
        Proxy::StopFindService(once.Value());
        Proxy::StopFindService(watching.Value());
        client.frame.Unsubscribe();
    }
    server.StopOfferService();
    assert(!server.frame.Send(Frame{}));
    assert(duplicate.OfferService());
    duplicate.StopOfferService();
    std::cout << "ara service: discovery, samples, quota and service lifecycle passed\n";
}
