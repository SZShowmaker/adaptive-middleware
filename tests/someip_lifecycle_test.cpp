#include "apps.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
int main(){
 amw_generated::consumer consumer("monitor");amw_generated::producer producer("camera_front");
 std::atomic<int> received{0};consumer.on_perception_frame([&](auto f,auto info){assert(!info.source_time_valid);assert(f->objects.size()==1);++received;});consumer.on_perception_health([](auto,auto){});
 // No routing host yet: registration timeout must unwind its event loop.
 assert(!consumer.runtime.start());
 for(int round=0;round<3;++round){
  auto r=producer.runtime.start();if(!r){std::cerr<<r.detail;return 2;}r=consumer.runtime.start();if(!r){std::cerr<<r.detail;return 3;}
  amw_generated::producer duplicate("camera_front");assert(!duplicate.runtime.start());
  const auto deadline=std::chrono::steady_clock::now()+5s;
  while(producer.perception_frame.matches()==0&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(10ms);
  int before=received;
  for(int n=0;n<30;++n){amw_generated::demo_Frame_v1_0_0 frame;frame.frame_id=n;frame.objects.push_back({7,12.5f});assert(producer.perception_frame.try_publish(std::move(frame)));std::this_thread::sleep_for(10ms);}
  assert(received>before);
  std::atomic<bool> done{false};std::thread query([&]{while(!done){producer.perception_frame.matches();consumer.runtime.matches("perception.frame");}});
  producer.runtime.stop();consumer.runtime.stop();done=true;query.join();
 }
 amw::cm::NetworkOptions network;network.peers=std::vector<std::string>{"127.0.0.1"};amw_generated::producer bad("camera_front",network);assert(!bad.runtime.start());
 amw_generated::producer retry("camera_front");assert(retry.runtime.start());retry.runtime.stop();std::cout<<"SOME/IP restart, rollback and concurrent matches/stop: passed; frames="<<received<<'\n';
}
