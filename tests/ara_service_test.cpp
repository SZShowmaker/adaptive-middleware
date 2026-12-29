#include <ara/com/runtime.h>
#include <ara/com/service/sample_ptr.h>
#include <ara/core/promise.h>
#include <cassert>
#include <chrono>
#include <demo/perception_proxy.h>
#include <demo/perception_skeleton.h>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
using ara::com::InstanceIdentifier;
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
    ara::core::Future<checkOutput> check(const Health &request) override {
        ara::core::Promise<checkOutput> response;
        auto future = response.get_future();
        if (request.code == 501)
            throw std::runtime_error("injected");
        response.set_value({!request.healthy, request.code + 1});
        return future;
    }
#endif
};
template <class F> void until(F condition) {
    auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!condition() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(10ms);
    assert(condition());
}
int main() {
    InstanceSpecifier required("monitor/perception");
    auto resolved = ara::com::runtime::ResolveInstanceIDs(required);
    assert(resolved && resolved->size() == 1 && resolved->front().ToString() == "front");
    assert(!ara::com::runtime::ResolveInstanceIDs(InstanceSpecifier("bad/port")));
    assert(!Proxy::FindService(InstanceSpecifier("camera_front/perception")));
    assert(!Proxy::FindService(InstanceIdentifier::Create("front"))); // two local client ports
    Service server(InstanceSpecifier("camera_front/perception"));
    Service duplicate(InstanceIdentifier::Create("front"));
    assert(!server.frame.Send(Frame{}));
#ifdef AMW_TEST_RPC
    assert(!server.OfferService());
    assert(server.health.Update({true, 7}));
    assert(duplicate.health.Update({true, 8}));
#endif
    assert(server.OfferService());
    assert(server.OfferService());
    assert(!duplicate.OfferService());
    std::atomic<int> visible{-1};
    auto watching = Proxy::StartFindService(
        [&](auto handles, auto) { visible = static_cast<int>(handles.size()); }, required);
    assert(watching);
    until([&] { return visible == 1; });
    {
        auto result = Proxy::FindService(required);
        assert(result && result->size() == 1);
        Proxy client(result->front());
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
        assert(!client.frame.Subscribe(2));
        until([&] { return subscribed > 0; });
        auto allocated = server.frame.Allocate();
        assert(allocated);
        allocated.Value()->frame_id = 123;
        assert(server.frame.Send(std::move(allocated).Value()));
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
        held.Reset();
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
        next.frame_id = 125;
        assert(server.frame.Send(next));
        until([&] { return drained.load(); });
        assert(client.frame.GetSubscriptionState() == SubscriptionState::kNotSubscribed);
        assert(client.frame.Subscribe(2));
#ifdef AMW_TEST_RPC
        assert(client.health.Subscribe(3));
        auto initial = client.health.Get().GetResult();
        assert(initial && initial->code == 7);
        auto set = client.health.Set({false, 9}).get();
        assert(!set.healthy && set.code == 9);
        bool updated = false;
        until([&] {
            client.health.GetNewSamples([&](auto sample) { updated = sample->code == 9; });
            return updated;
        });
        assert(client.check({false, 41}).get().code == 42);
        assert(!client.check({false, 501}).GetResult());
        assert(client.check({true, 1}).get().code == 2);
#endif
#ifndef AMW_TEST_RPC
        server.StopOfferService();
        until([&] { return visible == 0; });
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
        until([&] { return visible == 1; });
#endif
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
