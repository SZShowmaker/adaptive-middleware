#include "apps.hpp"
#include <atomic>
#include <cassert>
#include <future>
#include <iostream>
#include <thread>
using namespace amw_generated;
using namespace std::chrono_literals;
using amw::cm::Code;

template <class F> void until(F f) {
    auto end = std::chrono::steady_clock::now() + 6s;
    while (!f() && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(10ms);
    assert(f());
}

int main(int argc, char **argv) {
    std::string mode = argc > 1 ? argv[1] : "local";
    std::atomic<int> last{-1};
    std::promise<void> release;
    auto gate = release.get_future().share();
    producer service("camera_front");
    consumer client("monitor");
    service.init_perception_health({true, 7});
    service.handle_perception_check([&](const demo_Health &req) {
        if (req.code == 503) {
            std::any ignored;
            assert(service.runtime.call("invalid", {}, ignored, 1s).code == Code::would_deadlock);
            gate.wait();
        }
        if (req.code == 501)
            throw std::runtime_error("application failure");
        if (req.code == 502) {
            std::this_thread::sleep_for(250ms);
        }
        return demo_Health{!req.healthy, req.code + 1};
    });
    client.on_perception_frame([](auto, auto) {});
    client.on_perception_health([&](auto s, auto) { last = s->code; });
    demo_Health out{false, 99};
    if (mode == "local") {
        producer missing("camera_front");
        assert(missing.runtime.start().code == Code::invalid_configuration);
        assert(client.get_perception_health(out, 1s).code == Code::not_running);
        assert(!client.runtime.available("perception"));
    }
    if (mode == "recover") {
        assert(client.runtime.start());
        until([&] { return client.runtime.available("perception") && last == 7; });
        until([&] { return !client.runtime.available("perception"); });
        assert(client.get_perception_health(out, 1s).code == Code::unavailable);
        last = -1;
        until([&] { return client.runtime.available("perception") && last == 7; });
        assert(client.call_perception_check({false, 123}, out, 2s) && out.code == 124);
        return client.runtime.stop() ? 0 : 1;
    }
    if (mode != "consumer")
        assert(service.runtime.start());
    if (mode == "restart") {
        until([&] { return service.perception_health.matches() > 0; });
        std::this_thread::sleep_for(300ms);
        assert(service.runtime.stop());
        std::this_thread::sleep_for(1500ms);
        assert(service.runtime.start());
        until([&] { return service.perception_health.matches() > 0; });
        std::this_thread::sleep_for(1s);
        return service.runtime.stop() ? 0 : 1;
    }
    if (mode == "provider") {
        std::this_thread::sleep_for(9s);
        return service.runtime.stop() ? 0 : 1;
    }
    for (int round = 0; round < (mode == "local" ? 2 : 1); ++round) {
        last = -1;
        assert(client.runtime.start());
        until([&] { return client.runtime.available("perception"); });
        assert(!client.runtime.available("missing"));
        until([&] { return last == 7; });
        auto result = client.get_perception_health(out, 2s);
        if (!result)
            std::cerr << "get failed " << int(result.code) << " " << result.detail << std::endl;
        assert(result && out.healthy && out.code == 7);
        assert(client.set_perception_health({false, 8}, out, 2s) && !out.healthy && out.code == 8);
        until([&] { return last == 8; });
        assert(client.get_perception_health(out, 2s) && out.code == 8);
        assert(client.call_perception_check({false, 42}, out, 2s) && out.healthy && out.code == 43);
        if (mode == "consumer")
            break;
        assert(service.perception_health.try_publish({true, 9}));
        until([&] { return last == 9; });
        assert(client.get_perception_health(out, 1s) && out.code == 9);
        assert(client.call_perception_check({true, 501}, out, 1s).code == Code::remote_error);
        assert(client.call_perception_check({true, 502}, out, 40ms).code == Code::timeout);
        assert(out.code == 9);
        std::vector<std::future<void>> jobs;
        for (unsigned i = 0; i < 16; ++i)
            jobs.push_back(std::async(std::launch::async, [&, i] {
                demo_Health value;
                assert(client.call_perception_check({true, i}, value, 2s));
                assert(!value.healthy && value.code == i + 1);
            }));
        for (auto &job : jobs)
            job.get();
        assert(client.get_perception_health(out, 0ms).code == Code::invalid_configuration);
        // Hold the provider worker. The 65th client must fail locally without being sent.
        std::atomic<unsigned> full{}, cancelled{};
        jobs.clear();
        for (unsigned i = 0; i < 65; ++i) {
            jobs.push_back(std::async(std::launch::async, [&] {
                demo_Health value;
                auto r = client.call_perception_check({true, 503}, value, 10s);
                if (r.code == Code::queue_full)
                    ++full;
                if (r.code == Code::not_running)
                    ++cancelled;
            }));
        }
        until([&] { return full == 1; });
        client.runtime.request_stop();
        for (auto &job : jobs)
            job.get();
        assert(cancelled == 64);
        service.runtime.request_stop();
        release.set_value();
        assert(service.runtime.stop());
        release = std::promise<void>{};
        gate = release.get_future().share();
        assert(client.runtime.stop());
        assert(!client.runtime.available("perception"));
        if (round == 0)
            assert(service.runtime.start());
    }
    assert(client.runtime.stop());
    std::cout << "SOME/IP service discovery, method, getter, setter, notification passed (" << mode << ")\n";
}
