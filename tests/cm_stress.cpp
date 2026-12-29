// In-process load and restart test. No transport or business acknowledgement is assumed.
#include <algorithm>
#include <amw/cm/cm.hpp>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace amw::cm;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Loopback : NetworkBinding, Reader, Writer, std::enable_shared_from_this<Loopback> {
    Receive receive;
    unsigned writes{};
    int matches() const override {
        return 1;
    }
    std::shared_ptr<Reader> reader(const Event &, Receive cb) override {
        receive = std::move(cb);
        return shared_from_this();
    }
    std::shared_ptr<Writer> writer(const Event &) override {
        return shared_from_this();
    }
    Result write(const void *p) override {
        if (++writes % 251 == 0)
            throw std::runtime_error("injected write failure");
        receive(std::make_shared<uint64_t>(*static_cast<const uint64_t *>(p)), {});
        return {};
    }
};
int main(int argc, char **argv) {
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << "cm_stress [seconds (1..86400), default 2]\n";
        return 0;
    }
    int seconds = 2;
    if (argc > 1) {
        size_t used;
        try {
            seconds = std::stoi(argv[1], &used);
        } catch (...) {
            return 2;
        }
        if (argc != 2 || argv[1][used] || seconds < 1 || seconds > 86400)
            return 2;
    }
    Runtime rt([] { return std::make_shared<Loopback>(); });
    Event e;
    e.key = "tx";
    e.policy.queue_samples = 64;
    e.policy.queue_bytes = 256;
    e.policy.discard_oldest = false;
    e.validate = [](const void *) { return true; };
    e.size = [](const void *) { return sizeof(uint64_t); };
    auto tx = Publisher<uint64_t>(rt.add_publisher(e));
    e.key = "rx";
    e.policy.discard_oldest = true;
    uint64_t calls = 0;
    auto now_us = [] {
        return uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count());
    };
    // Bounded histogram, final bin includes all latencies over 65535 us.
    std::vector<uint64_t> latency(65536);
    rt.add_subscription(e, [&](Sample sample, SampleInfo) {
        auto elapsed = now_us() - *std::static_pointer_cast<const uint64_t>(sample);
        ++latency[std::min<uint64_t>(elapsed, latency.size() - 1)];
        if (++calls % 127 == 0)
            throw 1;
    });
    assert(rt.start());
    auto begin = Clock::now();
    std::atomic<bool> done{false};
    std::vector<std::thread> publishers;
    for (int i = 0; i < 4; ++i)
        publishers.emplace_back([&] {
            while (!done) {
                auto result = tx.try_publish(now_us());
                if (!result) {
                    assert(result.code == Code::not_running || result.code == Code::queue_full);
                    std::this_thread::sleep_for(100us);
                }
            }
        });
    unsigned rounds = 0;
    do {
        std::this_thread::sleep_for(250ms);
        rt.request_stop();
        assert(rt.stop());
        auto a = tx.metrics(), b = rt.metrics("rx");
        assert(a.queued_bytes == 0 && b.queued_bytes == 0);
        assert(a.queue_bytes_high_water <= 256 && b.queue_bytes_high_water <= 256);
        assert(a.submitted == a.sent + a.send_failed + a.rejected);
        assert(b.submitted == b.delivered + b.callback_failed + b.replaced + b.rejected);
        assert(rt.start());
        ++rounds;
        if (rounds % 120 == 0)
            std::cout << "cycles=" << rounds << " delivered=" << b.delivered << std::endl;
    } while (Clock::now() - begin < std::chrono::seconds(seconds));
    done = true;
    for (auto &thread : publishers)
        thread.join();
    assert(rt.stop());
    auto a = tx.metrics(), b = rt.metrics("rx");
    assert(a.send_failed && b.callback_failed && b.delivered > b.callback_failed);
    auto percentile = [&](unsigned percent) {
        uint64_t seen = 0;
        for (size_t n = 0; n < latency.size(); ++n) {
            seen += latency[n];
            if (seen * 100 >= calls * percent)
                return n;
        }
        throw std::logic_error("inconsistent latency histogram");
    };
    std::cout << "p50_us=" << percentile(50) << " p99_us=" << percentile(99) << " ";
    std::cout << "restarts=" << rounds << " sent=" << a.sent << " write_errors=" << a.send_failed
              << " callback_errors=" << b.callback_failed << " delivered=" << b.delivered
              << " delivered/s=" << b.delivered / std::chrono::duration<double>(Clock::now() - begin).count()
              << " peak_bytes_tx=" << a.queue_bytes_high_water
              << " peak_bytes_rx=" << b.queue_bytes_high_water << '\n';
}
