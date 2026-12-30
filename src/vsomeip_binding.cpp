#include <amw/cm/vsomeip_binding.hpp>
#include <amw/log/log.hpp>
#include "someip_rpc.hpp"
#include <vsomeip/vsomeip.hpp>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <tuple>

namespace amw::cm::someip {
namespace {
std::mutex applications_mutex;
std::set<std::string> active_applications;
struct State {
    Route route; Codec codec; Receive receive;
    std::function<void(const std::string&)> report_error;
    std::mutex mutex;
    std::set<vsomeip::client_t> subscribers;
    std::atomic<int> matched{0};
    std::atomic<bool> available{false};
};
class Binding final:public ServiceBinding, public std::enable_shared_from_this<Binding> {
public:
    Config config;
    TypeRegistry registry;
    detail::Rpc rpc;
    std::map<std::string,std::shared_ptr<detail::Field>> fields;
    std::map<std::string,std::shared_ptr<State>> required_ports;
    std::shared_ptr<vsomeip::application> app;
    std::map<std::string,std::shared_ptr<State>> states;
    std::filesystem::path temporary;
    std::thread runner;
    std::mutex lifecycle;
    std::condition_variable registered_cv;
    bool registered=false;
    std::once_flag events_offered;
    bool owns_name=false;
    explicit Binding(Config c,TypeRegistry types):config(std::move(c)),registry(std::move(types)) {
        for(const auto& r:config.routes){
            auto s=std::make_shared<State>();s->route=r;s->codec=registry.at(r.type_id);
            if (!r.publication) required_ports.emplace(r.key.substr(0,r.key.find('.')),s);
            if(!states.emplace(r.key,std::move(s)).second)throw std::invalid_argument("duplicate SOME/IP endpoint");
        }
    }
    bool available(const std::string& port) const override {
        auto it = required_ports.find(port);
        return it != required_ports.end() && it->second->available;
    }
    Result call(const std::string& key,const std::any& input,std::any& reply,std::chrono::milliseconds timeout) override {
        return call_cancellable(key,input,reply,timeout,nullptr);
    }
    Result call_cancellable(const std::string& key,const std::any& input,std::any& reply,
                            std::chrono::milliseconds timeout,const std::atomic<bool>* cancelled) override {
        auto port = required_ports.find(key.substr(0,key.find('.')));
        if (port == required_ports.end()) return {Code::invalid_configuration,key};
        return rpc.call(key,input,reply,timeout,port->second->available,cancelled);
    }
    void configure_service(MethodDispatch mode, const CallIntervals& intervals) override {
        rpc.configure(mode, intervals);
    }
    bool process_next_method_call() override { return rpc.poll(); }
    void cancel_calls() noexcept override {rpc.cancel();}
    void activate(const Handlers& handlers) override {
        {std::lock_guard<std::mutex> lock(applications_mutex);
         if(!active_applications.insert(config.application).second)throw std::invalid_argument("SOME/IP instance already running in this process");
         owns_name=true;}
        // vSomeIP allows ambient files/env to override an explicit path. Refuse
        // those overrides rather than silently changing the generated contract.
        for(const auto& name: {std::string("VSOMEIP_CONFIGURATION"),std::string("VSOMEIP_CONFIGURATION_")+config.application,std::string("VSOMEIP_CONFIGURATION_MODULE")})
            if(std::getenv(name.c_str()))throw std::invalid_argument("Remove ambient "+name+" before starting generated SOME/IP apps");
        if(std::filesystem::exists("vsomeip.json")||std::filesystem::exists("vsomeip"))throw std::invalid_argument("Local vsomeip configuration would override the generated contract");
        std::random_device random;
        for(unsigned i=0;i<32;++i){
            auto p=std::filesystem::temp_directory_path()/("amw-someip-"+std::to_string(random())+"-"+std::to_string(random()));
            if(std::filesystem::create_directory(p)){temporary=std::move(p);break;}
        }
        if(temporary.empty())throw std::runtime_error("cannot create private SOME/IP configuration directory");
        std::filesystem::permissions(temporary,std::filesystem::perms::owner_all,std::filesystem::perm_options::replace);
        const auto file=temporary/"config.json";
        {std::ofstream out(file);out<<config.json;if(!out)throw std::runtime_error("cannot write generated SOME/IP configuration");}
        app=vsomeip::runtime::get()->create_application(config.application,file.string());
        if(!app||!app->init())throw std::runtime_error("vSomeIP initialization failed");
        rpc.setup(app,config,registry,handlers,fields);
        using Group=std::tuple<uint16_t,uint16_t,uint16_t>;
        std::map<Group,std::vector<std::shared_ptr<State>>> offered_groups;
        for(auto& item:states){
            auto s=item.second;const auto r=s->route;
            const auto reliability=r.reliable?vsomeip::reliability_type_e::RT_RELIABLE:vsomeip::reliability_type_e::RT_UNRELIABLE;
            if(r.publication){
                offered_groups[{r.service,r.instance,r.group}].push_back(s);
            } else {
                app->request_event(r.service,r.instance,r.event,{r.group},r.getter?vsomeip::event_type_e::ET_FIELD:vsomeip::event_type_e::ET_EVENT,reliability);
                app->register_subscription_status_handler(r.service,r.instance,r.group,r.event,[s](vsomeip::service_t,vsomeip::instance_t,vsomeip::eventgroup_t,vsomeip::event_t,uint16_t error){s->matched=(error==0&&s->available)?1:0;},true);
                app->register_message_handler(r.service,r.instance,r.event,[s,limit=config.max_payload_bytes](const std::shared_ptr<vsomeip::message>& msg){
                    if(msg->get_message_type()!=vsomeip::message_type_e::MT_NOTIFICATION||msg->get_return_code()!=vsomeip::return_code_e::E_OK||msg->get_interface_version()!=s->route.major)return;
                    Receive receive;std::function<void(const std::string&)> report;{std::lock_guard<std::mutex> lock(s->mutex);receive=s->receive;report=s->report_error;}
                    if(!receive)return;
                    try {auto payload=msg->get_payload();if(!payload||payload->get_length()>limit)throw std::runtime_error("SOME/IP payload missing or exceeds limit");
                        auto sample=s->codec.decode(payload->get_data(),payload->get_length());
                        SampleInfo info;info.receive_steady_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                        receive(std::move(sample),info);
                    } catch(const std::exception& e){
                        try {if(report)report(e.what());} catch(...) {}
                        AMW_LOG_WARN("cm.someip", "Discard invalid payload: "<<e.what());
                    } catch(...) {
                        try {if(report)report("SOME/IP receive conversion threw a non-standard exception");} catch(...) {}
                    }
                });
            }
        }
        for(const auto& [key,members]:offered_groups){
            auto [service,instance,group]=key;
            app->register_subscription_handler(service,instance,group,vsomeip::subscription_handler_sec_t(
                [states=members](vsomeip::client_t client,const vsomeip_sec_client_t*,const std::string&,bool subscribed){
                    for(const auto& s:states){
                        std::lock_guard<std::mutex> lock(s->mutex);
                        if(subscribed)s->subscribers.insert(client);else s->subscribers.erase(client);
                        s->matched=static_cast<int>(s->subscribers.size());
                    }
                    return true;
                }));
        }
        std::set<std::pair<uint16_t,uint16_t>> readers;
        for(const auto& item:states){const auto r=item.second->route;
            if(!r.publication&&readers.emplace(r.service,r.instance).second)
                app->register_availability_handler(r.service,r.instance,[this](vsomeip::service_t service,vsomeip::instance_t instance,bool available){
                    std::set<std::pair<uint16_t,uint8_t>> groups;
                    for(const auto& entry:states){const auto& s=entry.second;const auto& r=s->route;
                        if(!r.publication&&r.service==service&&r.instance==instance){
                            s->available=available;
                            if(!available)s->matched=0;
                            else groups.emplace(r.group,r.major);
                        }
                    }
                    for(auto [group,major]:groups)app->subscribe(service,instance,group,major);
                    if (!available) rpc.lost(service,instance);
                },r.major,r.minor);
        }
        app->register_state_handler([this](vsomeip::state_type_e state){
            if(state==vsomeip::state_type_e::ST_REGISTERED){
                std::call_once(events_offered,[this]{
                    for(const auto& item:states){const auto& r=item.second->route;
                        if(r.publication)app->offer_event(r.service,r.instance,r.event,{r.group},r.getter?vsomeip::event_type_e::ET_FIELD:vsomeip::event_type_e::ET_EVENT,std::chrono::milliseconds(r.cycle_ms),false,true,nullptr,r.reliable?vsomeip::reliability_type_e::RT_RELIABLE:vsomeip::reliability_type_e::RT_UNRELIABLE);
                    }
                    for (auto& item:fields) {
                        auto& field=*item.second;
                        field.announce(app);
                    }
                });
                std::set<std::tuple<uint16_t,uint16_t,bool>> seen;
                for(const auto& item:states){const auto& r=item.second->route;
                    if(!seen.emplace(r.service,r.instance,r.publication).second)continue;
                    if(r.publication)app->offer_service(r.service,r.instance,r.major,r.minor);
                    else app->request_service(r.service,r.instance,r.major,r.minor);
                }
            } else {
                for (auto& item : states) {
                    auto& s = *item.second;
                    s.available = false;
                    s.matched = 0;
                    if (!s.route.publication) rpc.lost(s.route.service,s.route.instance);
                    else {
                        std::lock_guard<std::mutex> lock(s.mutex);
                        s.subscribers.clear();
                    }
                }
            }
            {std::lock_guard<std::mutex> lock(lifecycle);registered=state==vsomeip::state_type_e::ST_REGISTERED;}
            registered_cv.notify_all();
        });
        runner=std::thread([this]{app->start();});
        std::unique_lock<std::mutex> lock(lifecycle);
        if(!registered_cv.wait_for(lock,std::chrono::milliseconds(config.startup_timeout_ms),[this]{return registered;}))throw std::runtime_error("vSomeIP registration timeout; check routing host and configuration");
    }
    ~Binding() override {shutdown();}
    void shutdown() override {
        rpc.stop();
        if(runner.joinable()){app->stop();runner.join();}
        if(app){app->clear_all_handler();vsomeip::runtime::get()->remove_application(config.application);app.reset();}
        if(!temporary.empty()){std::error_code ec;std::filesystem::remove_all(temporary,ec);temporary.clear();}
        if(owns_name){std::lock_guard<std::mutex> lock(applications_mutex);active_applications.erase(config.application);owns_name=false;}
    }
    struct W final:Writer {
        std::shared_ptr<Binding> owner;std::shared_ptr<State> state;
        W(std::shared_ptr<Binding> o,std::shared_ptr<State> s):owner(std::move(o)),state(std::move(s)){}
        Result write(const void* sample)override {
            try{
                auto data=state->codec.encode(sample,owner->config.max_payload_bytes);
                if(!state->route.reliable&&data.size()>1392)return {Code::invalid_sample,"UDP SOME/IP payload exceeds 1392 bytes; use TCP"};
                if(state->route.getter) {
                    owner->fields.at(state->route.key)->update(owner->app,std::move(data));
                    return {};
                }
                auto payload=vsomeip::runtime::get()->create_payload();payload->set_data(data);
                auto& r=state->route;owner->app->notify(r.service,r.instance,r.event,payload);return {};
            }catch(const std::exception& e){return {Code::transport_error,e.what()};}
        }
        int matches()const override{return state->matched.load();}
    };
    struct R final:Reader {
        std::shared_ptr<Binding> owner;std::shared_ptr<State> state;
        R(std::shared_ptr<Binding> o,std::shared_ptr<State> s):owner(std::move(o)),state(std::move(s)){}
        ~R()override {std::lock_guard<std::mutex> lock(state->mutex);state->receive={};}
        int matches()const override{return state->matched.load();}
    };
    std::shared_ptr<Writer> writer(const Event& event)override{
        auto s=states.at(event.key);if(!s->route.publication)throw std::invalid_argument("SOME/IP route direction mismatch");return std::make_shared<W>(shared_from_this(),s);
    }
    std::shared_ptr<Reader> reader(const Event& event,Receive receive)override{
        auto s=states.at(event.key);if(s->route.publication)throw std::invalid_argument("SOME/IP route direction mismatch");
        {std::lock_guard<std::mutex> lock(s->mutex);s->receive=std::move(receive);s->report_error=event.report_receive_error;}return std::make_shared<R>(shared_from_this(),s);
    }
};
}
std::shared_ptr<NetworkBinding> create(Config config,TypeRegistry types,const NetworkOptions& network){
    if(network.peers && !network.peers->empty())throw std::invalid_argument("SOME/IP uses service discovery; DDS peers are unsupported");
    {
        TransportConfig t;t.interface_address=config.address;t=apply_network_options(t,network);
        if(t.interface_address.empty())throw std::invalid_argument("SOME/IP requires a concrete local IPv4 address");
        const std::string marker="\"unicast\": \"@AMW_LOCAL_ADDRESS@\"";
        const auto pos=config.json.find(marker);
        if(pos==std::string::npos)throw std::invalid_argument("invalid SOME/IP generated configuration");
        config.json.replace(pos,marker.size(),"\"unicast\": \""+t.interface_address+"\"");
    }
    return std::make_shared<Binding>(std::move(config),std::move(types));
}
} // namespace amw::cm::someip
