// Standalone Perception examples. The PCB1 build also supplies a publisher.
#ifdef AMW_GUIDE_ARA_DDS
#include <demo/perception_skeleton.h>
#endif
#include <chrono>
#include <demo/perception_proxy.h>
#include <iostream>
#include <thread>

int main(int argc, char **argv) {
    using Proxy = demo::proxy::PerceptionProxy;
    using namespace std::chrono_literals;
#ifdef AMW_GUIDE_ARA_DDS
    if (argc == 2 && std::string(argv[1]) == "publish") {
        demo::skeleton::PerceptionSkeleton service(ara::core::InstanceSpecifier("camera_front/perception"));
        if (!service.OfferService())
            return 6;
        amw_generated::demo_Frame frame;
        for (int i = 0; i < 50; ++i) {
            frame.frame_id = i;
            if (!service.frame.Send(frame))
                return 7;
            std::this_thread::sleep_for(200ms);
        }
        service.StopOfferService();
        return 0;
    }
#else
    (void)argc;
    (void)argv;
#endif
    auto handles = Proxy::FindService(ara::core::InstanceSpecifier("monitor/perception"));
    if (!handles || handles->empty()) {
        std::cerr << (handles ? "service offline" : handles.Error().Message()) << '\n';
        return 1;
    }
    Proxy client(handles->front());
    if (!client.frame.Subscribe(4))
        return 2;
#ifndef AMW_GUIDE_ARA_DDS
    auto response = client.check({true, 41}).GetResult();
    if (!response) {
        std::cerr << response.Error().Message() << '\n';
        return 3;
    }
    std::cout << "check " << response->code << '\n';
#endif
    for (int i = 0; i < 100; ++i) {
        auto result = client.frame.GetNewSamplesWithStatus(
            [](auto sample) { std::cout << "frame " << sample->frame_id << '\n'; });
        if (!result)
            return 4;
        if (result->status == ara::com::SampleTakeStatus::kTaken) {
            client.frame.Unsubscribe();
            return 0;
        }
        std::this_thread::sleep_for(20ms);
    }
    std::cerr << "no frame within 2 seconds\n";
    return 5;
}
