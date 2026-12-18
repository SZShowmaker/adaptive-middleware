#include "objects.hpp"
#include <cassert>
#include <limits>
using Sample = amw_generated::example_Payload;
template<class F> void rejects(F f) {
    try { f(); } catch(const amw_binary::ProtocolError&) { return; }
    throw std::runtime_error("invalid sample accepted");
}
int main(int, char** argv) {
    Sample v;
    v.frame=0x1122334455667788ULL;
    v.mode=amw_generated::example_Mode::Active;
    v.speed=-0.f;
    v.flags={true,false};
    v.names={"abc",""};
    auto bytes=amw_binary::encode(v);
    assert(std::string(bytes.begin(),bytes.begin()+4)==argv[1]);
    const amw::cm::Bytes expected={0x88,0x77,0x66,0x55,0x44,0x33,0x22,0x11,1,0,0,0,
        0,0,0,128,2,0,0,0,1,0,3,0,0,0,'a','b','c',0,0,0,0};
    assert(amw::cm::Bytes(bytes.begin()+8,bytes.end())==expected);
    assert(amw_binary::encode(amw_binary::decode<Sample>(bytes))==bytes);
    bool delivered=false;
    auto receive=amw_binary::receiver<Sample>([&](auto obj,auto){delivered=obj->frame==v.frame;});
    for(const int i:{0,4,16,24,28}) {
        auto bad=bytes; bad[i]=255;
        rejects([&]{receive(std::make_shared<const amw::cm::Bytes>(bad),{});});
    }
    assert(!delivered);
    receive(std::make_shared<const amw::cm::Bytes>(bytes),{});
    assert(delivered);
    for(size_t i=0;i<bytes.size();++i)
        rejects([&]{amw_binary::decode<Sample>({bytes.begin(),bytes.begin()+i});});
    bytes.push_back(0); rejects([&]{amw_binary::decode<Sample>(bytes);});
    v.names[0].resize(17); rejects([&]{amw_binary::encode(v);});
    v.names[0].clear(); v.speed=std::numeric_limits<float>::infinity();
    rejects([&]{amw_binary::encode(v);});
}
