// Fixed example for the bundled demo contract; register every configured input.
#include "apps.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

int main(int argc, char** argv) {
    try {
        const int seconds = argc > 2 ? std::stoi(argv[2]) : 20;
        if (seconds <= 0) throw std::invalid_argument("seconds must be positive");
        // Captured resources outlive App, including when an exception unwinds.
        std::atomic<unsigned> frames{0}, health{0};
        amw_generated::consumer app(argc > 1 ? argv[1] : "monitor");
        app.on_perception_frame([&](
                std::shared_ptr<const amw_generated::demo_Frame> sample,
                amw::cm::SampleInfo info) {
            // Read sample->fields here; retain the shared_ptr for deferred work.
            // info.receive_steady_ns is a local reception time, not capture time.
            (void)sample;
            (void)info;
            ++frames;
        });
        app.on_perception_health([&](auto sample, amw::cm::SampleInfo info) {
            (void)sample;
            (void)info;
            ++health;
        });
        auto started = app.runtime.start();
        if (!started) {
            std::cerr << "start: " << started.detail << '\n';
            return 2;
        }
#ifdef AMW_GUIDE_RPC
        using namespace std::chrono_literals;
        auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!app.runtime.available("perception") && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(20ms);
        amw_generated::demo_Health reply;
        auto result = app.call_perception_check({false, 42}, reply, 2s);
        if (!result || !reply.healthy || reply.code != 43) {
            std::cerr << "method failed " << result.detail << '\n';
            return 4;
        }
        if (!app.set_perception_health({true, 8}, reply, 2s) ||
            !app.get_perception_health(reply, 2s)) return 5;
        // Concurrent provider updates can change the value between Set and Get.
        std::cout << "health code=" << reply.code << '\n';
#endif
        // A real application would run its own control loop here.
        std::this_thread::sleep_for(std::chrono::seconds(seconds));
        const auto stopped = app.runtime.stop();
        const auto diagnostic = app.runtime.metrics("perception.frame");
        std::cout << "frames=" << frames.load() << " health=" << health.load()
                  << " frame_callback_failures="
                  << diagnostic.callback_failed
                  << " frame_receive_failures=" << diagnostic.receive_failed << '\n';
        if (!diagnostic.last_error.empty()) std::cerr << "last frame error: " << diagnostic.last_error << '\n';
        return stopped && frames.load() && health.load() ? 0 : 3;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
