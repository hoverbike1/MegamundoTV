#include "../src/channel_track.h"
#include <cstdlib>
#include <cstdio>
#include <vector>
#define REQUIRE(expr) do { if(!(expr)) { std::fprintf(stderr,"check_pcm line %d failed: %s\n",__LINE__,#expr); std::exit(1); } } while(false)

using namespace channel_track;
static int16_t output[32];
static unsigned locks=0,unlocks=0;
static bool failure=false;
static int32_t take(void*,uint8_t** addr,uint32_t* bytes) {
    ++locks;
    *addr=(uint8_t*)output; *bytes=sizeof(output)-4;
    return failure?0:1;
}
static int32_t submit(void*,uint32_t) { ++unlocks; return 42; }
struct MockMovie {
    alignas(8) uint8_t header[0x1C0]{},track[0x1C0]{};
    MockMovie(uint32_t hz=48000,uint32_t channels=2) {
        *(uint8_t**)(header+0x1b8)=track;
        *(uint32_t*)(header+8)=123;
        *(uint32_t*)(track+0x34)=hz;
        *(uint32_t*)(track+0x38)=channels;
        *(Lock*)(track+0x178)=take;
        *(Unlock*)(track+0x180)=submit;
    }
    void push(uint32_t bytes,bool request=true) {
        std::fill_n(output,32,999);
        uint8_t* addr=nullptr; uint32_t len=0;
        if(request) REQUIRE((*(Lock*)(track+0x178))(track,&addr,&len)==(failure?0:1));
        REQUIRE((*(Unlock*)(track+0x180))(track,bytes)==42);
    }
};
static void fill(int64_t first,int n) {
    channel_audio::Packet p;
    p.data.resize(n*4); p.time=first*10000000/48000;
    for(int i=0;i<n;++i) {
        auto* samples=(int16_t*)p.data.data();
        samples[2*i]=int16_t(100+i); samples[2*i+1]=int16_t(200+i);
    }
    stream.put(p);
}
int main() {
    stream.reset(); fill(0,20);
    MockMovie a,b(48000,1),bad(48000,6);
    REQUIRE(!bind(bad.header,true) && *(Lock*)(bad.track+0x178)==take);
    const auto id=bind(a.header,false);
    REQUIRE(id && bind(b.header,true)!=id);
    void* chosen[]={a.header};
    REQUIRE(!route(a.header,chosen,1).routed); // no picture registration yet
    a.push(16); REQUIRE(output[0]==999);
    REQUIRE(bind(a.header,true)==id && route(a.header,chosen,1).routed && !route(a.header,chosen,1).primed);
    a.push(16); REQUIRE(output[0]==100 && output[1]==200 && output[7]==203 && output[8]==999);
    REQUIRE(route(a.header,chosen,1).primed);
    a.push(16); REQUIRE(output[0]==104);
    b.push(16); REQUIRE(output[0]==999); // different channel, same frame count
    a.push(12,false); REQUIRE(output[0]==999); // unlock with no successful lock
    a.push(64); REQUIRE(output[0]==999); // greater than the locked range
    a.push(3); REQUIRE(output[0]==999);
    failure=true; a.push(16); REQUIRE(output[0]==999); failure=false;
    auto snap=route(a.header,chosen,1);
    REQUIRE(snap.submitted==8 && snap.invalid==4 && !snap.primed);
    chosen[0]=b.header;
    REQUIRE(route(b.header,chosen,1).routed);
    a.push(16); REQUIRE(output[0]==999);
    b.push(8); REQUIRE(output[0]==150 && output[3]==153 && output[4]==999);
    stream.reset(); fill(2,1);
    b.push(10); REQUIRE(!output[0] && !output[1] && output[2]==150 && !output[3] && !output[4]);
    closing(b.header); b.push(8); REQUIRE(output[0]==999); retire(b.header);
    closing(a.header); retire(a.header);
    REQUIRE(locks==11 && unlocks==12);
    stream.reset(); fill(0,16);
    channel_pcm::Cursor cursor{};
    stream.render(cursor,(uint8_t*)output,8,1,24000);
    REQUIRE(output[0]==150 && output[1]==152 && output[2]==154 && output[3]==156);
    stream.reset();
    for(int i=0;i<10;++i) fill(i*48000,48000);
    stream.display(9*48000+500);
    REQUIRE(stream.render(cursor,(uint8_t*)output,8,1,48000)==4 && output[0]==650);
    stream.display(11*48000);
    REQUIRE(!stream.render(cursor,(uint8_t*)output,8,1,48000) && !output[0]);
    std::puts("Per-movie audio routing, guarded writes, isolation, downmix, sample rates, ring wrap and underflow passed.");
}
