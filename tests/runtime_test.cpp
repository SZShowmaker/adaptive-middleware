#include <amw/cm/cm.hpp>
#ifdef AMW_CM_LOGGING
#include <amw/log/log.hpp>
#endif
#include <cassert>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>
#include <stdexcept>
using namespace amw::cm;
struct TestWriter : Writer {
    std::atomic<int> sent{0};
    std::atomic<bool> fail{false};
    Result write(const void *) override {
        ++sent;
        return fail ? Result{Code::transport_error, "test"} : Result{};
    }
    int matches() const override {
        return 2;
    }
};
struct TestReader : Reader {
    int matches() const override {
        return 1;
    }
};
struct TestBinding : NetworkBinding {
    std::shared_ptr<TestWriter> w = std::make_shared<TestWriter>();
    Receive callback;
    std::function<void(const std::string&)> report;
    std::shared_ptr<Writer> writer(const Event &) override {
        return w;
    }
    std::shared_ptr<Reader> reader(const Event &e, Receive r) override {
        report = e.report_receive_error;
        callback = std::move(r);
        return std::make_shared<TestReader>();
    }
};
Event event(std::string key) {
    Event e;
    e.key = std::move(key);
    e.policy.queue_samples = 2;
    e.policy.queue_bytes = 8;
    e.size = [](const void *) { return sizeof(int); };
    e.validate = [](const void *p) { return *static_cast<const int *>(p) >= 0; };
    return e;
}
template <class F> void until(F f) {
    for (int i = 0; i < 200 && !f(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(f());
}
int main(int argc, char** argv) {
    TransportConfig defaults{37, false, "10.1.2.3", {"10.1.2.4"}};
    auto inherited = apply_network_options(defaults, {});
    assert(inherited.interface_address == defaults.interface_address && inherited.peers == defaults.peers);
    NetworkOptions network;
    network.interface_address = "127.0.0.1";
    network.peers = std::vector<std::string>{"127.0.0.2"};
    auto overridden = apply_network_options(defaults, network);
    assert(overridden.domain == 37 && !overridden.shared_memory);
    assert(overridden.interface_address == "127.0.0.1" && overridden.peers.front() == "127.0.0.2");
    assert(defaults.interface_address == "10.1.2.3" && defaults.peers.front() == "10.1.2.4");
    network.interface_address = "";
    network.peers = std::vector<std::string>{};
    auto automatic = apply_network_options(defaults, network);
    assert(automatic.interface_address.empty() && automatic.peers.empty());
    for (const auto &bad : {"256.1.2.3", "1.2.3", "1.2.3.4.5", "1.2..4", "1.2.3.",
                            "-1.2.3.4", "01.2.3.4", "localhost", "::1", " 1.2.3.4"}) {
        for (bool peer : {false, true}) {
            NetworkOptions invalid;
            if (peer) invalid.peers = std::vector<std::string>{bad};
            else invalid.interface_address = bad;
            bool rejected = false;
            try { apply_network_options(defaults, invalid); }
            catch (const std::invalid_argument &) { rejected = true; }
            assert(rejected);
        }
    }
    NetworkOptions empty_peer;
    empty_peer.peers = std::vector<std::string>{""};
    bool rejected = false;
    try { apply_network_options(defaults, empty_peer); }
    catch (const std::invalid_argument &) { rejected = true; }
    assert(rejected);
    (void)argc; (void)argv;
#ifdef AMW_CM_LOGGING
    struct LogScope {
        ~LogScope() { amw::log::shutdown(); }
    } logs;
    if (argc == 2) assert(amw::log::initialize({"cm-test", argv[1]}));
#endif
    auto binding = std::make_shared<TestBinding>();
    Runtime rt([binding] { return binding; });
    auto p = Publisher<int>(rt.add_publisher(event("out")));
    assert(p.try_publish(1).code == Code::not_running);
    assert(p.try_publish(-1).code == Code::invalid_sample);
    std::mutex m;
    std::condition_variable cv;
    bool release = false, entered = false;
    rt.add_subscription(event("in"), [&](Sample, SampleInfo) {
        std::unique_lock<std::mutex> l(m);
        entered = true;
        cv.notify_all();
        cv.wait(l, [&] { return release; });
    });
    assert(rt.start());
    assert(p.matches() == 2);
    assert(p.try_publish(1));
    until([&] { return p.metrics().sent == 1; });
    binding->w->fail = true;
    assert(p.try_publish(2));
    until([&] { return p.metrics().send_failed == 1; });
    assert(p.metrics().last_error == "test");
    binding->callback(std::make_shared<int>(1), {});
    {
        std::unique_lock<std::mutex> l(m);
        cv.wait(l, [&] { return entered; });
    }
    for (int i = 0; i < 10; ++i)
        binding->callback(std::make_shared<int>(i), {});
    assert(rt.metrics("in").replaced == 8);
    assert(rt.metrics("in").queued_bytes == 8);
    rt.request_stop();
    assert(p.try_publish(1).code == Code::not_running);
    {
        std::lock_guard<std::mutex> l(m);
        release = true;
        cv.notify_all();
    }
    assert(rt.stop());
    assert(rt.stop());
    assert(rt.start());
    assert(rt.stop());
    // A reader retained by an in-flight matches() may outlive stop and even restart.
    auto old = binding->callback;
    auto old_error = binding->report;
    assert(rt.start());
    auto before = rt.metrics("in");
    old(std::make_shared<int>(3), {});
    old_error("stale");
    assert(rt.metrics("in").received == before.received);
    assert(rt.metrics("in").receive_failed == before.receive_failed);
    binding->callback(std::make_shared<int>(4), {});
    until([&]{ return rt.metrics("in").delivered == before.delivered+1; });
    assert(rt.stop());
    struct Fault : TestBinding {
        bool first = true;
        std::shared_ptr<Reader> reader(const Event& e, Receive cb) override {
            if (first) { first = false; cb(std::make_shared<int>(7), {}); throw 42; }
            return TestBinding::reader(e, std::move(cb));
        }
    };
    auto fault = std::make_shared<Fault>();
    Runtime retry([&]{return fault;});
    retry.add_subscription(event("in"), [](Sample, SampleInfo){});
    assert(retry.start().code == Code::transport_error);
    assert(retry.metrics("in").queued_bytes == 0);
    assert(retry.start());
    assert(retry.stop());
    assert(retry.metrics("in").delivered == 0);
    Runtime broken(
        []() -> std::shared_ptr<NetworkBinding> { throw std::runtime_error("injected startup failure"); });
    broken.add_publisher(event("out"));
    assert(!broken.start());
    assert(!broken.running());
    assert(broken.stop());
    auto b2 = std::make_shared<TestBinding>();
    Runtime self([b2] { return b2; });
    std::atomic<bool> requested{false};
    self.add_subscription(event("in"), [&](Sample, SampleInfo) {
        bool refused=false;
        try { self.expect_subscription("late"); } catch(const std::logic_error&) { refused=true; }
        assert(refused);
        assert(self.stop().code == Code::would_deadlock);
        requested = true;
    });
    assert(self.start());
    b2->callback(std::make_shared<int>(1), {});
    until([&] { return requested.load(); });
    assert(self.stop());
    Runtime missing([binding] { return binding; });
    missing.expect_subscription("required");
    assert(missing.start().code == Code::invalid_configuration);
    bool frozen=false;
    try { missing.add_subscription(event("required"), [](Sample,SampleInfo){}); }
    catch(const std::logic_error&) { frozen=true; }
    assert(frozen);
    assert(!missing.running());
    assert(missing.stop());
    struct NullBinding : TestBinding {
        std::shared_ptr<Writer> writer(const Event &) override {
            return {};
        }
    };
    Runtime null_endpoint([] { return std::make_shared<NullBinding>(); });
    null_endpoint.add_publisher(event("out"));
    assert(!null_endpoint.start());
    assert(!null_endpoint.running());
    struct RetainedBinding : TestBinding {
        std::shared_ptr<Reader> reader(const Event &e, Receive callback) override {
            callback(std::make_shared<int>(1), {});
            return TestBinding::reader(e, std::move(callback));
        }
    };
    for (int trial = 0; trial < 30; ++trial) {
        Runtime retained([] { return std::make_shared<RetainedBinding>(); });
        std::atomic<bool> stopped{false};
        retained.add_subscription(event("in"), [&](Sample, SampleInfo) {
            retained.request_stop();
            stopped = true;
        });
        for (int i = 0; i < 12; ++i)
            retained.add_publisher(event("out" + std::to_string(i)));
        assert(retained.start());
        until([&] { return stopped.load(); });
        assert(!retained.running());
        assert(retained.stop());
    }
    // Stop issued while factory setup is in progress must not be overwritten.
    std::mutex setup_mutex; std::condition_variable setup_cv;
    bool setup_entered=false, setup_release=false;
    Runtime cancelled([&] {
        std::unique_lock<std::mutex> lock(setup_mutex);
        setup_entered=true;setup_cv.notify_all();
        setup_cv.wait(lock,[&]{return setup_release;});
        return std::make_shared<TestBinding>();
    });
    cancelled.add_publisher(event("out"));
    Result start_result;
    std::thread start_thread([&]{start_result=cancelled.start();});
    {std::unique_lock<std::mutex> lock(setup_mutex);setup_cv.wait(lock,[&]{return setup_entered;});}
    cancelled.request_stop();
    {std::lock_guard<std::mutex> lock(setup_mutex);setup_release=true;setup_cv.notify_all();}
    start_thread.join();assert(start_result.code==Code::not_running);assert(!cancelled.running());
    assert(cancelled.start());cancelled.request_stop();
    assert(cancelled.start().code==Code::invalid_configuration);
    assert(cancelled.stop());assert(cancelled.start());assert(cancelled.stop());
    for(int round=0;round<20;++round) {
        Runtime configuring([]{return std::make_shared<TestBinding>();});
        std::thread subscribe([&]{try {configuring.add_subscription(event("in"),[](Sample,SampleInfo){});} catch(const std::logic_error&) {}});
        assert(configuring.start());subscribe.join();assert(configuring.stop());
    }
#ifdef AMW_CM_LOGGING
    if (argc == 2) assert(amw::log::metrics().accepted > 0);
#endif
    std::cout << "runtime: overflow, errors, restart, rollback, callback stop passed\n";
}
