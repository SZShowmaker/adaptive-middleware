#include "apps.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
using amw::cm::Bytes;
using namespace std::chrono_literals;
Bytes payload(size_t size, uint8_t sequence) {
    Bytes bytes(size);
    for (size_t i=0;i<size;++i) bytes[i]=uint8_t(sequence+i);
    return bytes;
}
bool valid(const Bytes& bytes,size_t size) {
    if (bytes.size()!=size) return false;
    for (size_t i=0;i<size;++i) if (bytes[i]!=uint8_t(bytes[0]+i)) return false;
    return true;
}
int main(int argc,char** argv) {
    if (argc<2) { std::cerr<<"usage: binary_peer platform|worker|observer [seconds] [interface IPv4]\n"; return 2; }
    const std::string role=argv[1];
    const int seconds=argc>2 ? std::stoi(argv[2]) : 10;
    amw::cm::NetworkOptions network;
    if (argc>3) network.interface_address=argv[3];
    std::atomic<unsigned> first{0},second{0},invalid{0},rejected{0};
    auto observe=[&](size_t size,std::atomic<unsigned>& count) {
        return [&,size](std::shared_ptr<const Bytes> bytes,amw::cm::SampleInfo) {
            if (!valid(*bytes,size)) ++invalid;
            ++count;
        };
    };
    auto run=[&](auto& app,auto publish) {
        auto started=app.runtime.start();
        if (!started) { std::cerr<<started.detail<<'\n';return false; }
        auto end=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);
        uint8_t sequence=0;
        while (std::chrono::steady_clock::now()<end) {
            publish(sequence++);
            std::this_thread::sleep_for(20ms);
        }
        std::cout << "matches " << role << " result=" << app.runtime.matches(role=="worker" ? "output.result" : role=="platform" ? "perception.result" : "input.result") << '\n';
        return bool(app.runtime.stop());
    };
    bool stopped=false;
    if (role=="platform") {
        amw_generated::platform app("platform_instance",network);
        app.on_perception_result(observe(4456,first));
        app.on_perception_ack(observe(4,second));
        stopped=run(app,[&](uint8_t sequence) {
            if (!app.control_command.try_publish(payload(4,sequence))) ++rejected;
            if (!app.control_state.try_publish(payload(13,sequence))) ++rejected;
            (void)app.control_command.matches();
        });
        std::cout<<"command sent="<<app.control_command.metrics().sent<<" failed="<<app.control_command.metrics().send_failed<<'\n';
    } else if (role=="worker") {
        amw_generated::worker app("worker_instance",network);
        app.on_input_command([&](std::shared_ptr<const Bytes> bytes,auto) {
            if (!valid(*bytes,4)) ++invalid;
            ++first;
            if (!app.output_ack.try_publish(*bytes)) ++rejected;
        });
        app.on_input_state(observe(13,second));
        stopped=run(app,[&](uint8_t sequence) {
            if (!app.output_result.try_publish(payload(4456,sequence))) ++rejected;
            (void)app.output_result.matches();
        });
        std::cout<<"result sent="<<app.output_result.metrics().sent<<" failed="<<app.output_result.metrics().send_failed<<'\n';
    } else if (role=="observer") {
        amw_generated::observer app("observer_instance",network);
        app.on_input_result(observe(4456,first));
        stopped=run(app,[](uint8_t){});
    } else return 2;
    std::cout<<role<<" first="<<first<<" second="<<second<<" invalid="<<invalid<<" rejected="<<rejected<<'\n';
    return stopped && first && (role=="observer" || second) && !invalid ? 0 : 3;
}
