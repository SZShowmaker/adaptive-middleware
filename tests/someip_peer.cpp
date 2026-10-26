// Independent vSomeIP application: no AMW headers, generated DTOs or codecs.
// Uses the numeric contract from examples/someip and hand-written big-endian bytes.
#include <vsomeip/vsomeip.hpp>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>
using namespace std::chrono_literals;
int main(int argc,char**argv){
 if(argc!=3){std::cerr<<"usage: someip_peer provider|consumer CONFIG.json\n";return 2;}
 const bool provider=std::string(argv[1])=="provider";
 auto app=vsomeip::runtime::get()->create_application(provider?"camera_front":"monitor",argv[2]);if(!app->init())return 3;
 constexpr uint16_t service=20419,instance=50252,frame=32769,health=32770;
 std::atomic<unsigned> frames{0},healths{0},bad{0};
 app->register_state_handler([&](auto state){if(state==vsomeip::state_type_e::ST_REGISTERED){if(provider)app->offer_service(service,instance,1,0);else app->request_service(service,instance,1,0);}});
 if(provider){
  app->offer_event(service,instance,frame,{1},vsomeip::event_type_e::ET_EVENT,0ms,false,true,nullptr,vsomeip::reliability_type_e::RT_RELIABLE);
  app->offer_event(service,instance,health,{2},vsomeip::event_type_e::ET_EVENT,0ms,false,true,nullptr,vsomeip::reliability_type_e::RT_UNRELIABLE);
 }else{
  app->request_event(service,instance,frame,{1},vsomeip::event_type_e::ET_EVENT,vsomeip::reliability_type_e::RT_RELIABLE);
  app->request_event(service,instance,health,{2},vsomeip::event_type_e::ET_EVENT,vsomeip::reliability_type_e::RT_UNRELIABLE);
  app->register_availability_handler(service,instance,[&](auto,auto,bool available){if(available){app->subscribe(service,instance,1,1);app->subscribe(service,instance,2,1);}},1,0);
  app->register_message_handler(service,instance,vsomeip::ANY_METHOD,[&](const auto& msg){
   auto p=msg->get_payload();std::vector<uint8_t> bytes(p->get_data(),p->get_data()+p->get_length());
   if(msg->get_method()==health){if(bytes!=std::vector<uint8_t>({1,0,0,0,0}))++bad;++healths;}
   else if(msg->get_method()==frame){if(bytes.size()!=24||std::vector<uint8_t>(bytes.begin()+12,bytes.end())!=std::vector<uint8_t>({0,0,0,8,0,0,0,7,0x41,0x48,0,0}))++bad;++frames;}
  });
 }
 std::thread runner([&]{app->start();});
 for(unsigned n=0;n<250;++n){
  if(provider){
   std::vector<uint8_t> data={0,0,0,0,0,0,static_cast<uint8_t>(n>>8),static_cast<uint8_t>(n),0,0,0,0,0,0,0,8,0,0,0,7,0x41,0x48,0,0};
   auto p=vsomeip::runtime::get()->create_payload();p->set_data(data);app->notify(service,instance,frame,p);
   p=vsomeip::runtime::get()->create_payload();p->set_data(std::vector<uint8_t>{1,0,0,0,0});app->notify(service,instance,health,p);
  }
  std::this_thread::sleep_for(20ms);
 }
 app->stop();runner.join();std::cout<<"frames="<<frames<<" health="<<healths<<" invalid="<<bad<<'\n';return provider|| (frames>0&&healths>0&&bad==0)?0:4;
}
