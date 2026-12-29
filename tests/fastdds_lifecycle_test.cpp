#include <amw/cm/bytes.hpp>
#include <amw/cm/fastdds_binding.hpp>
#include <atomic>
#include <cassert>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
using namespace amw::cm;
using namespace std::chrono_literals;
template<class F> void until(F f, const char* stage) {
    auto end=std::chrono::steady_clock::now()+5s;
    while(!f() && std::chrono::steady_clock::now()<end) std::this_thread::sleep_for(2ms);
    if(!f()) {std::cerr<<"timeout: "<<stage<<std::endl;std::abort();}
}
Event event() {
    Event e;e.key="bytes";e.topic="amw/test/lifecycle/bytes";
    e.policy.queue_samples=32;configure_binary_event(e,4096);return e;
}
int main() {
    TransportConfig config;config.domain=166;config.interface_address="127.0.0.1";
    config.peers={"127.0.0.1"};config.shared_memory=false;
    auto factory=[config]{return fastdds::create(config,fastdds::binary_registry(4096));};
    Runtime sender(factory);
    BinaryPublisher publisher(sender.add_publisher(event()),4096);
    assert(sender.start());
    std::atomic<bool> reject{true},block{false};
    std::mutex mutex;std::condition_variable changed;bool entered=false,release=false;
    auto registry=fastdds::binary_registry(4096);
    auto original=registry.at(binary_type_id).decode;
    registry.at(binary_type_id).decode=[&](const void* p)->Sample {
        if(reject.exchange(false)) throw std::runtime_error("injected decode failure");
        if(block.exchange(false)) {
            std::unique_lock<std::mutex> lock(mutex);entered=true;changed.notify_all();
            changed.wait(lock,[&]{return release;});
        }
        return original(p);
    };
    Runtime receiver([&]{return fastdds::create(config,registry);});
    std::atomic<int> delivered{0};
    receiver.add_subscription(event(),[&](Sample,SampleInfo){++delivered;});
    assert(receiver.start());until([&]{return publisher.matches()>0;},"discovery");
    assert(publisher.try_publish(Bytes(420,1)));
    until([&]{publisher.try_publish(Bytes(420,1));return receiver.metrics("bytes").receive_failed==1;},"decode diagnostic");
    assert(receiver.metrics("bytes").last_error=="injected decode failure");
    assert(publisher.try_publish(Bytes(420,2)));until([&]{publisher.try_publish(Bytes(420,2));return delivered.load()>0;},"decode recovery");
    block=true;assert(publisher.try_publish(Bytes(420,3)));
    {std::unique_lock<std::mutex> lock(mutex);assert(changed.wait_for(lock,5s,[&]{return entered;}));}
    std::atomic<bool> stopped{false},stopping{false};
    std::thread stopper([&]{stopping=true;assert(receiver.stop());stopped=true;});
    until([&]{return stopping.load();},"stop entry");std::this_thread::sleep_for(50ms);
    assert(!stopped); // real binding must not release the active converter
    {std::lock_guard<std::mutex> lock(mutex);release=true;changed.notify_all();}
    stopper.join();assert(stopped);
    // A different, already matched reader must not make a new subscription ready.
    Runtime observer(factory);
    observer.add_subscription(event(), [](Sample, SampleInfo) {});
    assert(observer.start());
    until([&]{return observer.subscription_ready("bytes");}, "observer ready");
    assert(!sender.subscription_ready("bytes"));
    for (uint8_t round = 1; round <= 10; ++round) {
        std::atomic<bool> received{false};
        Runtime reader(factory);
        reader.add_subscription(event(), [&](Sample sample, SampleInfo) {
            if (*std::static_pointer_cast<const Bytes>(sample) == Bytes{round}) received = true;
        });
        assert(!reader.subscription_ready("bytes"));
        assert(reader.start());
        assert(!reader.subscription_ready("unknown"));
        until([&]{return reader.subscription_ready("bytes");}, "new reader ready");
        assert(publisher.matches() >= 2);
        assert(publisher.try_publish(Bytes{round}));
        until([&]{return received.load();}, "first sample without retries");
        assert(reader.stop());
        assert(!reader.subscription_ready("bytes"));
    }
    assert(observer.stop());
    std::atomic<bool> done{false};
    std::thread traffic([&]{while(!done){publisher.try_publish(Bytes(420,7));std::this_thread::sleep_for(1ms);}});
    for(int round=0;round<12;++round) {
        Runtime reader(factory);std::atomic<int> received{0};
        reader.add_subscription(event(),[&](Sample,SampleInfo){++received;});
        assert(reader.start());until([&]{return received.load()>0;},"restart receive");
        std::atomic<bool> queried{false};
        std::thread query([&]{while(!queried){reader.matches("bytes");reader.subscription_ready("bytes");}});
        reader.request_stop();
        assert(reader.start().code==Code::invalid_configuration);
        assert(reader.stop());queried=true;query.join();
        assert(reader.start());assert(reader.stop());
    }
    done=true;traffic.join();sender.stop();
    std::cout<<"Fast DDS: decode failure recovery, in-flight conversion teardown, traffic/restart/query passed\n";
}
