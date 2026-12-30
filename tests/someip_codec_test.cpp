#include <amw/cm/someip_codec.hpp>
#include <cassert>
#include <functional>
using namespace amw::cm::someip::wire;
static void rejects(const std::function<void()>& f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}assert(failed);}
int main(){
    Encoder little(8);
    auto p=little.begin_length(2);
    little.scalar<uint32_t>(0x10203040,true);
    little.end_length(p,2);
    assert(little.data==std::vector<uint8_t>({0,4,0x40,0x30,0x20,0x10}));
    Decoder raw(little.data.data(),little.data.size());
    auto part=raw.block(2);
    assert(part.scalar<uint32_t>(true)==0x10203040);
    part.finish();raw.finish();
    rejects([&]{little.begin_length(3);});
    rejects([&]{raw.block(0);});
    rejects([&]{Encoder t(300);t.string(std::string(252,'x'),252,1);});
    Encoder e(1024);e.scalar<uint16_t>(0x1234);e.scalar<int32_t>(-2);e.scalar<float>(1.0f);e.scalar<bool>(true);e.string("A",2);
    const std::vector<uint8_t> golden={0x12,0x34,0xff,0xff,0xff,0xfe,0x3f,0x80,0,0,1,0,0,0,5,0xef,0xbb,0xbf,0x41,0};
    assert(e.data==golden);Decoder d(golden.data(),golden.size());assert(d.scalar<uint16_t>()==0x1234);assert(d.scalar<int32_t>()==-2);assert(d.scalar<float>()==1);assert(d.scalar<bool>());assert(d.string(2)=="A");d.finish();
    for(size_t n=0;n<golden.size();++n)rejects([&]{Decoder t(golden.data(),n);t.scalar<uint16_t>();t.scalar<int32_t>();t.scalar<float>();t.scalar<bool>();t.string(2);t.finish();});
    const uint8_t boolean[]={2},huge[]={0xff,0xff,0xff,0xff};
    rejects([&]{Decoder t(boolean,1);t.scalar<bool>();});rejects([&]{Decoder t(huge,4);t.block();});rejects([&]{Decoder t(golden.data(),1);t.finish();});
    rejects([&]{Encoder t(1);t.scalar<uint16_t>(0);});rejects([&]{Encoder t(99);t.string(std::string("\xc0\x80",2),2);});
    rejects([&]{Encoder t(99);t.string(std::string("\xed\xa0\x80",3),3);});assert(utf8("\xe4\xb8\xad"));
    Encoder seq(99);auto mark=seq.begin_length();seq.scalar<uint16_t>(7);seq.scalar<uint16_t>(8);seq.end_length(mark);
    assert(seq.data==std::vector<uint8_t>({0,0,0,4,0,7,0,8}));Decoder parent(seq.data.data(),seq.data.size());auto block=parent.block();assert(block.scalar<uint16_t>()==7&&block.scalar<uint16_t>()==8);block.finish();parent.finish();
}
