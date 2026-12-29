// Standalone client for the ara_demo example. Start guide_publisher first.
#include <demo/perception_proxy.h>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    using Proxy = demo::proxy::PerceptionProxy;
    using namespace std::chrono_literals;
    auto handles = Proxy::FindService(ara::core::InstanceSpecifier("monitor/perception"));
    if (!handles || handles->empty()) {
        std::cerr << (handles ? "service offline" : handles.Error().Message()) << '\n';
        return 1;
    }
    Proxy client(handles->front());
    if (!client.frame.Subscribe(4))
        return 2;
    auto response = client.check({true, 41}).GetResult();
    if (!response) {
        std::cerr << response.Error().Message() << '\n';
        return 3;
    }
    std::cout << "check " << response->code << '\n';
    for (int i = 0; i < 100; ++i) {
        auto n = client.frame.GetNewSamples(
            [](auto sample) { std::cout << "frame " << sample->frame_id << '\n'; });
        if (!n)
            return 4;
        if (*n) {
            client.frame.Unsubscribe();
            return 0;
        }
        std::this_thread::sleep_for(20ms);
    }
    std::cerr << "no frame within 2 seconds\n";
    return 5;
}
