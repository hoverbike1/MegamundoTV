#pragma once
#include "channel_audio.h"
#include <cstring>

// One producer on the media thread. Bink's sound callback consumes a bounded
// window of already decoded samples. It never waits for a decoder or a file.
namespace channel_pcm {
constexpr int64_t rate = channel_audio::Rate;
constexpr int64_t capacity = rate*8;
struct Stereo { int16_t l,r; };
static_assert(sizeof(Stereo)==channel_audio::Align);
struct Cursor {
    uint64_t generation{};
    int64_t next{}; // input frames multiplied by the output sample rate
};
struct Stream {
    SRWLOCK guard=SRWLOCK_INIT;
    Stereo samples[capacity]{};
    int64_t begin{}, end{}, shown{};
    uint64_t generation{};

    void reset() {
        AcquireSRWLockExclusive(&guard);
        ++generation; begin=end=shown=0;
        ReleaseSRWLockExclusive(&guard);
    }
    void display(int64_t frame) {
        AcquireSRWLockExclusive(&guard);
        shown=frame;
        ReleaseSRWLockExclusive(&guard);
    }
    // Only the producer advances end. Round MF timestamps to the closest
    // sample and cover timestamp gaps with zeros, never stale ring contents.
    void put(const channel_audio::Packet& packet) {
        if(packet.time < -channel_audio::Second*60 || packet.time > channel_audio::Second*86400) return;
        int64_t first=(packet.time*rate+(packet.time<0?-1:1)*channel_audio::Second/2)/channel_audio::Second;
        int64_t last=first+(int64_t)(packet.data.size()/sizeof(Stereo));
        if(last<=end || first>end+capacity || last-first>capacity) return;
        AcquireSRWLockExclusive(&guard);
        while(end<first) { samples[end%capacity]={}; ++end; }
        while(end<last) {
            int64_t n=std::min(last-end,capacity-end%capacity);
            std::memcpy(samples+end%capacity,packet.data.data()+(end-first)*sizeof(Stereo),n*sizeof(Stereo));
            end+=n;
        }
        begin=std::max<int64_t>(0,end-capacity);
        ReleaseSRWLockExclusive(&guard);
    }
    // Called with guard shared. Each distinct game track has its own cursor.
    // Switching back after a long pause rejoins the current programme.
    uint32_t mix(Cursor& c,int16_t* out,uint32_t frames,uint32_t channels,uint32_t hz) const {
        int64_t at=c.next/hz;
        if(c.generation!=generation || at<begin || at<shown-rate/6 || at>shown+rate*3)
            c={generation,shown*hz};
        uint32_t copied=0;
        for(uint32_t i=0;i<frames;++i,c.next+=rate) {
            int64_t pos=c.next/hz;
            Stereo value{};
            if(pos>=begin && pos<end) {
                value=samples[pos%capacity];
                if(hz!=rate && pos+1<end) {
                    const auto& b=samples[(pos+1)%capacity];
                    int64_t rem=c.next%hz;
                    value.l=(int16_t)((value.l*(hz-rem)+b.l*rem)/hz);
                    value.r=(int16_t)((value.r*(hz-rem)+b.r*rem)/hz);
                }
                ++copied;
            }
            if(channels==1) *out++=(int16_t)((int32_t(value.l)+value.r)/2);
            else { *out++=value.l; *out++=value.r; }
        }
        return copied;
    }
    uint32_t render(Cursor& cursor,uint8_t* out,uint32_t bytes,uint32_t channels,uint32_t hz) {
        if(!out || !bytes || (channels!=1 && channels!=2) || hz<8000 || hz>192000 ||
           bytes%(channels*2) || (uintptr_t(out)&1)) return 0;
        if(!TryAcquireSRWLockShared(&guard)) {
            std::memset(out,0,bytes);
            cursor.next+=(bytes/(channels*2))*rate;
            return 0;
        }
        uint32_t copied=0;
        __try {
            copied=mix(cursor,(int16_t*)out,bytes/(channels*2),channels,hz);
        } __finally { ReleaseSRWLockShared(&guard); }
        return copied;
    }
};
}
