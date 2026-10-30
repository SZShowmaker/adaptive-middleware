#include <amw/cm/bytes.hpp>
#include <cassert>
#include <condition_variable>
#include <mutex>
#include <thread>
using namespace amw::cm;
struct Gate : Writer {
    std::mutex mutex;
    std::condition_variable changed;
    bool entered=false, release=false;
    Bytes first;
    Result write(const void* p) override {
        std::unique_lock<std::mutex> lock(mutex);
        if (!entered) {
            first=*static_cast<const Bytes*>(p); entered=true; changed.notify_all();
            changed.wait(lock,[&]{return release;});
        }
        return {Code::transport_error,"injected failure"};
    }
    int matches() const override { return 1; }
};
struct Binding : NetworkBinding {
    std::shared_ptr<Gate> gate=std::make_shared<Gate>();
    std::shared_ptr<Writer> writer(const Event&) override { return gate; }
    std::shared_ptr<Reader> reader(const Event&,Receive) override { return {}; }
};
int main() {
    for (bool discard : {false,true}) {
        auto binding=std::make_shared<Binding>();
        Runtime runtime([=]{return binding;});
        Event event;event.key="out";configure_binary_event(event,64);
        event.policy.queue_samples=1;event.policy.queue_bytes=sizeof(Bytes)+64;event.policy.discard_oldest=discard;
        BinaryPublisher publisher(runtime.add_publisher(event),64);
        assert(publisher.try_publish(nullptr,1).code==Code::invalid_sample);
        assert(publisher.try_publish(nullptr,65).code==Code::invalid_sample);
        assert(runtime.start());
        uint8_t source[]={1,2,3};
        assert(publisher.try_publish(source,sizeof source));source[0]=9;
        {
            std::unique_lock<std::mutex> lock(binding->gate->mutex);
            assert(binding->gate->changed.wait_for(lock,std::chrono::seconds(3),[&]{return binding->gate->entered;}));
            assert(binding->gate->first==Bytes({1,2,3}));
        }
        assert(publisher.try_publish(Bytes{4}));
        auto full=publisher.try_publish(Bytes{5});
        assert(discard ? bool(full) : full.code==Code::queue_full);
        assert(publisher.metrics().replaced==(discard ? 1u : 0u));
        Bytes reserved{1};reserved.reserve(100);
        assert(publisher.try_publish(std::move(reserved)).code==Code::invalid_sample);
        runtime.request_stop();
        assert(publisher.try_publish(Bytes{6}).code==Code::not_running);
        {
            std::lock_guard<std::mutex> lock(binding->gate->mutex);
            binding->gate->release=true;binding->gate->changed.notify_all();
        }
        assert(runtime.stop());
        assert(publisher.metrics().send_failed==1);
        assert(runtime.start());assert(runtime.stop());
    }
}
