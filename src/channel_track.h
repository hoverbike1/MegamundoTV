#pragma once
#include "channel_pcm.h"

// Per-movie Bink sound layout and lock/unlock convention from YuTV
// (MIT, see LICENSE-YuTV.txt). Only for the pinned game and runner.
// Do not change the game's gain, ready function, ring size or mixer state.
namespace channel_track {
using Lock=int32_t(*)(void*,uint8_t**,uint32_t*);
using Unlock=int32_t(*)(void*,uint32_t);
struct Voice {
    void* movie{};
    void* track{};
    Lock lock{};
    Unlock unlock{};
    uint32_t hz{},channels{},id{},frames{};
    uint8_t* addr{};
    uint32_t bytes{};
    channel_pcm::Cursor cursor{};
    bool registered{},routed{},closing{};
    uint64_t calls{},submitted{},silence{},invalid{};
    uint32_t rejected{};
    bool primed{};
};
inline SRWLOCK registry=SRWLOCK_INIT;
inline Voice voices[64]{};
inline uint32_t sequence{};
inline channel_pcm::Stream stream;
inline bool writable(void* ptr,size_t n) {
    uintptr_t at=(uintptr_t)ptr, end=at+n;
    if(!ptr || !n || end<at) return false;
    while(at<end) {
        MEMORY_BASIC_INFORMATION m{};
        if(!VirtualQuery((void*)at,&m,sizeof(m)) || m.State!=MEM_COMMIT ||
           (m.Protect&(PAGE_GUARD|PAGE_NOACCESS)) ||
           !(m.Protect&(PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))) return false;
        uintptr_t next=(uintptr_t)m.BaseAddress+m.RegionSize;
        if(next<=at) return false;
        at=next;
    }
    return true;
}
inline bool executable(void* fn) {
    MEMORY_BASIC_INFORMATION m{};
    return fn && VirtualQuery(fn,&m,sizeof(m)) && m.State==MEM_COMMIT &&
        !(m.Protect&(PAGE_GUARD|PAGE_NOACCESS)) &&
        (m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
inline Voice* find(void* track) {
    if(track) for(auto& v:voices) if(v.track==track) return &v;
    return nullptr;
}
inline int32_t lockAudio(void* track,uint8_t** addr,uint32_t* bytes) {
    AcquireSRWLockShared(&registry);
    auto* v=find(track);
    auto fn=v?v->lock:nullptr;
    uint32_t id=v?v->id:0;
    ReleaseSRWLockShared(&registry);
    if(!fn) return 0;
    int32_t result=fn(track,addr,bytes);
    uint8_t* ptr=nullptr;
    uint32_t size=0;
    __try { if(result && addr && bytes) { ptr=*addr; size=*bytes; } }
    __except(EXCEPTION_EXECUTE_HANDLER) { ptr=nullptr; size=0; }
    AcquireSRWLockExclusive(&registry);
    if(v->id==id) { v->addr=ptr; v->bytes=size; }
    ReleaseSRWLockExclusive(&registry);
    return result;
}
inline int32_t unlockAudio(void* track,uint32_t filled) {
    AcquireSRWLockExclusive(&registry);
    auto* v=find(track);
    if(!v) { ReleaseSRWLockExclusive(&registry); return 0; }
    auto fn=v->unlock;
    auto* p=v->addr; auto size=v->bytes;
    v->addr=nullptr; v->bytes=0; ++v->calls;
    if(v->routed && !v->closing && filled) {
        // The game owns these samples until its original unlock. Never write
        // outside the single successful lock, including stale/double unlocks.
        __try {
            if(filled<=size && filled<=1024*1024 && !(filled%(v->channels*2)) &&
               !((uintptr_t)p&1) && writable(p,filled)) {
                auto copied=stream.render(v->cursor,p,filled,v->channels,v->hz);
                v->submitted+=copied;
                v->silence+=filled/(v->channels*2)-copied;
                v->rejected=0;
                if(copied) v->primed=true;
            } else {
                ++v->invalid;
                if(++v->rejected>=3) v->primed=false;
            }
        } __except(EXCEPTION_EXECUTE_HANDLER) { ++v->invalid; v->routed=false; v->primed=false; }
    }
    ReleaseSRWLockExclusive(&registry);
    return fn(track,filled);
}
// Install once while the original movie is opening. A second attempt at
// frame registration covers deferred track creation. Unsupported layouts
// pass through untouched. The registry outlives the original close call.
inline uint32_t bind(void* movie,bool registered) {
    Voice* slot=nullptr;
    uint32_t id=0;
    AcquireSRWLockExclusive(&registry);
    __try {
        auto* raw=(uint8_t*)movie;
        auto* bs=*(uint8_t**)(raw+0x1b8);
        if(!bs || ((uintptr_t)bs&7) || !writable(bs+0x178,16)) __leave;
        auto** locks=(void**)(bs+0x178);
        if(auto* existing=find(bs)) {
            if(existing->movie==movie && !existing->closing &&
               locks[0]==(void*)&lockAudio && locks[1]==(void*)&unlockAudio) {
                existing->registered|=registered;
                id=existing->id;
            }
            __leave;
        }
        uint32_t hz=*(uint32_t*)(bs+0x34), channels=*(uint32_t*)(bs+0x38);
        void *l=locks[0], *u=locks[1];
        if((channels!=1 && channels!=2) || hz<8000 || hz>192000 ||
           !executable(l) || !executable(u) || l==u ||
           l==(void*)&lockAudio || u==(void*)&unlockAudio) __leave;
        for(auto& v:voices) if(!v.movie) { slot=&v; break; }
        if(!slot) __leave;
        *slot={movie,bs,(Lock)l,(Unlock)u,hz,channels,++sequence,*(uint32_t*)(raw+8)};
        slot->registered=registered;
        if(InterlockedCompareExchangePointer(locks,(void*)&lockAudio,l)!=l) { *slot={}; __leave; }
        if(InterlockedCompareExchangePointer(locks+1,(void*)&unlockAudio,u)!=u) {
            InterlockedCompareExchangePointer(locks,l,(void*)&lockAudio);
            *slot={}; __leave;
        }
        id=slot->id;
    } __except(EXCEPTION_EXECUTE_HANDLER) { id=0; }
    ReleaseSRWLockExclusive(&registry);
    return id;
}
inline void closing(void* movie) {
    AcquireSRWLockExclusive(&registry);
    for(auto& v:voices) if(v.movie==movie) { v.closing=true; v.routed=false; }
    ReleaseSRWLockExclusive(&registry);
}
inline void retire(void* movie) {
    AcquireSRWLockExclusive(&registry);
    for(auto& v:voices) if(v.movie==movie && v.closing) v={};
    ReleaseSRWLockExclusive(&registry);
}
// Resolve the movie, never the numerical slot alone. Queued programmes on
// the same verified station can receive replacement samples during pre-roll.
inline Voice route(void* current,void* const* known,size_t count) {
    Voice snapshot{};
    AcquireSRWLockExclusive(&registry);
    for(auto& v:voices) if(v.movie && !v.closing) {
        bool match=false;
        for(size_t i=0;i<count;++i) if(known[i]==v.movie) { match=true; break; }
        bool active=match && v.registered;
        if(v.routed!=active) { v.cursor={}; v.primed=false; v.rejected=0; }
        v.routed=active;
        if(v.movie==current) snapshot=v;
    }
    ReleaseSRWLockExclusive(&registry);
    return snapshot;
}
}
