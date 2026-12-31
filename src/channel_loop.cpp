// Megamundo-only picture and PCM substitution for the pinned runner.
// Bink handling follows YuTV (MIT, see LICENSE-YuTV.txt).
#include "channel_media.h"
#include "channel_tracker.h"
#include "channel_track.h"
#include <atomic>
#include <cstring>
#include <memory>

namespace {
using Base=void*(*)(); using Version=uint32_t(*)();
using Install=int(*)(HMODULE,void*,void*,void**,const void*,int);
using Resolve=void*(*)(uint32_t);
struct Call { uint64_t* args; uint64_t* ret; int32_t argc,retc; };
using Native=void(Call*);
Native* originals[3]{};
using Open=void*(*)(const void*,const void*,uint32_t);
using Register=void(*)(void*,void*); using Close=void(*)(void*);
using Frame=int32_t(*)(void*); using Wait=int32_t(*)(void*,int32_t);
Open openOriginal{}; Register registerOriginal{}; Close closeOriginal{}; Frame frameOriginal{}; Wait waitOriginal{};
HMODULE self{}; uint8_t* image{}; HANDLE logFile=INVALID_HANDLE_VALUE;
SRWLOCK eventsLock=SRWLOCK_INIT, buffersLock=SRWLOCK_INIT, pixelsLock=SRWLOCK_INIT;
std::atomic<void*> selected{nullptr};
std::atomic<bool> mediaReady{false};
std::unique_ptr<uint8_t[]> pixels;
struct Event { unsigned kind; uint64_t a,b; uint32_t slot; int32_t option=-1; };
Event events[512]{};
unsigned head{},tail{};
bool overflow{};
struct Entry { void* movie; void* buffers; unsigned paints; };
Entry buffers[128]{};
void log(const char* s) {
    if(logFile==INVALID_HANDLE_VALUE) return;
    DWORD n{}; WriteFile(logFile,s,(DWORD)strlen(s),&n,nullptr);
}
// Snapshot before calling through: the native may reuse its argument space
// for the return value. Only a successful plane-0 update changes the TV.
bool capture(Call* c,Event& e) {
    __try {
        int need=e.kind==0?1:e.kind==1?2:4;
        if(!c || !c->args || c->argc<need) return false;
        e.a=c->args[0];
        if(need>1) e.b=c->args[1];
        // Observe the paired movie options on the pinned build.
        if(e.kind==0 && c->argc>=4) e.option=int32_t(c->args[3]);
        if(e.kind==1 && c->argc>=3) e.option=int32_t(c->args[2]);
        if(need==4) {
            if(uint32_t(c->args[2])!=0) return false;
            e.slot=uint32_t(c->args[3]);
        }
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void observe(unsigned kind,Call* c) {
    Event e{kind};
    bool have=capture(c,e);
    originals[kind](c);
    if(!have) return;
    __try {
        if(!c->ret || c->retc<1) return;
        uint32_t result=uint32_t(c->ret[0]);
        if(kind==2) { if(!result) return; }
        else { if(result>7) return; e.slot=result; }
    } __except(EXCEPTION_EXECUTE_HANDLER) { return; }
    AcquireSRWLockExclusive(&eventsLock);
    unsigned next=(head+1)%512;
    if(next==tail) { overflow=true; tail=head; }
    events[head]=e; head=next;
    ReleaseSRWLockExclusive(&eventsLock);
}
void onSet(Call* c) { observe(0,c); }
void onQueue(Call* c) { observe(1,c); }
void onUpdate(Call* c) { observe(2,c); }
struct Plane { uint8_t* data; int32_t allocate; uint32_t pitch; };
struct Planes { Plane y,cr,cb,a,h; };
struct Buffers { int32_t total; uint32_t yw,yh,cw,ch,index; Planes frames[3]; };
static_assert(sizeof(Plane)==16 && sizeof(Planes)==80 && offsetof(Buffers,frames)==24);
bool planeOK(Plane p,unsigned w,unsigned h) {
    return p.pitch>=w && p.pitch<=8192 && channel_track::writable(p.data,(size_t)p.pitch*h);
}
bool eligible(void* movie) {
    __try {
        auto* p=(uint8_t*)movie;
        return p && *(uint32_t*)p==1920 && *(uint32_t*)(p+4)==1080 &&
            *(uint32_t*)(p+8)>0 && *(uint32_t*)(p+0x12c)==1 && !(*(uint32_t*)(p+0x20)&0x00100000u);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void* onOpen(const void* name,const void* options,uint32_t flags) {
    // One ordinary open only. Never reopen or redirect game media.
    void* m=openOriginal(name,options,flags);
    if(eligible(m)) channel_track::bind(m,false);
    return m;
}
void onRegister(void* movie,void* raw) {
    registerOriginal(movie,raw);
    if(!raw || !eligible(movie)) return;
    if(!channel_track::bind(movie,true)) {
        static std::atomic<unsigned> failures{};
        if(failures.fetch_add(1)<16) log("TV movie registered without a supported sound track. Keeping stock playback.\n");
    }
    AcquireSRWLockExclusive(&buffersLock);
    Entry* e=nullptr;
    for(auto& b:buffers) { if(b.movie==movie) { e=&b; break; } if(!b.movie && !e) e=&b; }
    if(e) *e={movie,raw,0};
    ReleaseSRWLockExclusive(&buffersLock);
}
void onClose(void* movie) {
    void* expected=movie; selected.compare_exchange_strong(expected,nullptr);
    AcquireSRWLockExclusive(&buffersLock);
    for(auto& b:buffers) if(b.movie==movie) b={};
    ReleaseSRWLockExclusive(&buffersLock);
    channel_track::closing(movie);
    closeOriginal(movie);
    channel_track::retire(movie);
}
void copyPlane(Plane p,const uint8_t* src,unsigned w,unsigned h) {
    for(unsigned y=0;y<h;++y) memcpy(p.data+(size_t)y*p.pitch,src+(size_t)y*w,w);
}
void paint(void* movie) {
    if(!movie || selected.load()!=movie || !mediaReady.load() ||
       !TryAcquireSRWLockExclusive(&buffersLock)) return;
    if(!TryAcquireSRWLockShared(&pixelsLock)) { ReleaseSRWLockExclusive(&buffersLock); return; }
    __try {
        for(auto& e:buffers) if(e.movie==movie && e.buffers) {
            auto* b=(Buffers*)e.buffers;
            if(selected.load()!=movie || *(void**)((uint8_t*)movie+0xb0)!=b ||
               b->total<1 || b->total>3 || b->index>=(uint32_t)b->total ||
               b->yw!=1920 || (b->yh!=1080 && b->yh!=1088) || b->cw!=960 ||
               (b->ch!=540 && b->ch!=544)) break;
            unsigned first=e.paints<4?0:b->index, end=e.paints<4?(unsigned)b->total:first+1;
            bool ok=true;
            for(unsigned i=first;i<end;++i) {
                auto& p=b->frames[i];
                if(!planeOK(p.y,1920,1080) || !planeOK(p.cb,960,540) || !planeOK(p.cr,960,540)) { ok=false; break; }
            }
            if(!ok) break;
            for(unsigned i=first;i<end;++i) {
                auto& p=b->frames[i];
                copyPlane(p.y,pixels.get(),1920,1080);
                copyPlane(p.cb,pixels.get()+channel_media::Y,960,540);
                copyPlane(p.cr,pixels.get()+channel_media::Y+channel_media::C,960,540);
            }
            if(e.paints++==0) log("Selected TV picture replaced.\n");
            break;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        selected.store(nullptr); log("Buffer access failed; selection cleared.\n");
    }
    ReleaseSRWLockShared(&pixelsLock); ReleaseSRWLockExclusive(&buffersLock);
}
int32_t onFrame(void* m) { auto r=frameOriginal(m); paint(m); return r; }
int32_t onWait(void* m,int32_t us) { auto r=waitOriginal(m,us); if(r) paint(m); return r; }

// The pinned title maps the native slot to a streaming handle, then to
// player + 0x50 (Bink handle). Read only and verify the handle again.
void* movieForSlot(uint32_t slot) {
    if(!image || slot>7) return nullptr;
    __try {
        auto* handles=(uint32_t*)(image+0xab42e40);
        uint32_t handle=handles[slot]; if(!handle) return nullptr;
        auto resolve=(Resolve)(image+0x51b60);
        auto* object=(uint8_t*)resolve(handle); if(!object) return nullptr;
        auto* player=*(uint8_t**)(object+8); if(!player) return nullptr;
        void* movie=*(void**)(player+0x50);
        return handles[slot]==handle && eligible(movie)?movie:nullptr;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
// Drain without resolving game objects or writing a log under the event lock.
bool pop(Event& e,bool& lost) {
    AcquireSRWLockExclusive(&eventsLock);
    lost=overflow; overflow=false;
    bool have=tail!=head;
    if(have) { e=events[tail]; tail=(tail+1)%512; }
    ReleaseSRWLockExclusive(&eventsLock);
    return have;
}
void reportTracks() {
    // Numeric diagnostics only. No addresses, clip paths or audio data.
    channel_track::Voice live[64]{};
    unsigned n=0;
    AcquireSRWLockShared(&channel_track::registry);
    for(const auto& v:channel_track::voices) if(v.movie && !v.closing) live[n++]=v;
    ReleaseSRWLockShared(&channel_track::registry);
    for(unsigned i=0;i<n;++i) {
        const auto& v=live[i];
        char line[256]{};
        sprintf_s(line,"TV sound id=%u frames=%u registered=%d routed=%d Hz=%u ch=%u unlocks=%llu replacedFrames=%llu silentFrames=%llu invalid=%llu\n",
            v.id,v.frames,v.registered,v.routed,v.hz,v.channels,v.calls,v.submitted,v.silence,v.invalid);
        log(line);
    }
}
DWORD WINAPI selectWorker(void*) {
    ChannelTracker tv;
    int previous=-2;
    uint32_t voice=0;
    ULONGLONG refreshed=0,report=0;
    unsigned diagnostics=0;
    for(;;) {
        bool changed=false;
        Event e{}; bool lost=false;
        while(pop(e,lost)) {
            if(lost) { tv={}; log("Native event overflow. Waiting for fresh channel evidence.\n"); }
            if(e.kind==0) tv.set(uint32_t(e.a),e.slot,e.option);
            else if(e.kind==1) tv.queue(uint32_t(e.a),uint32_t(e.b),e.slot,e.option);
            else tv.update(e.a,e.b,e.slot);
            changed=true;
            if(diagnostics++<1500) {
                char msg[160]{};
                sprintf_s(msg,"TV %s clip=%08X parent=%d slot=%d identified=%d target=%d option=%d tick=%llu\n",
                    e.kind==0?"set":e.kind==1?"queue":"update",
                    e.kind==2?0:uint32_t(e.kind==0?e.a:e.b),e.kind==1?int32_t(e.a):-1,
                    int32_t(e.slot),tv.isMega(e.slot),tv.target(),e.option,GetTickCount64());
                log(msg);
            }
        }
        auto now=GetTickCount64();
        if(changed || now-refreshed>=32) {
            refreshed=now;
            int slot=tv.target();
            void* current=nullptr;
            void* known[8]{};
            unsigned n=0;
            if(mediaReady.load()) for(int i=0;i<8;++i) if(tv.isMega(i)) {
                if(void* m=movieForSlot(i)) {
                    known[n++]=m;
                    if(i==slot) current=m;
                }
            }
            auto v=channel_track::route(current,known,n);
            // Routing arms the callback first. A registered track may be
            // dormant. Do not start the picture until PCM has been written.
            void* active=(v.routed && v.primed)?current:nullptr;
            if(selected.exchange(active)!=active || slot!=previous || v.id!=voice) {
                char msg[144]{};
                sprintf_s(msg,"On air: Megamundo slot=%d resolved=%d voice=%u enabled=%d\n",
                    slot,current!=nullptr,v.id,active!=nullptr);
                log(msg); previous=slot; voice=v.id; report=now+1200;
            }
            if(slot>=0 && now>=report) { reportTracks(); report=now+10000; }
        }
        Sleep(5);
    }
}
DWORD WINAPI mediaWorker(void*) {
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(co)) { log("Media COM initialization failed.\n"); return 0; }
    HRESULT hr=MFStartup(MF_VERSION);
    if(FAILED(hr)) { log("Media Foundation unavailable.\n"); CoUninitialize(); return 0; }
    auto list=channel_media::playlist();
    auto next=std::make_unique<uint8_t[]>(channel_media::Bytes);
    if(list.empty()) { log("Playlist missing. Stock TV retained.\n"); MFShutdown(); CoUninitialize(); return 0; }
    auto& pcm=channel_track::stream;
    bool started=false;
    size_t index=0,failures=0;
    for(;;) {
        channel_media::Reader video;
        channel_audio::Reader audio;
        channel_audio::Packet packet;
        if(SUCCEEDED(video.open(list[index])) && SUCCEEDED(audio.open(list[index])) &&
           video.next(next.get())==S_OK && audio.next(packet)==S_OK) {
            failures=0;
            pcm.reset();
            pcm.put(packet);
            bool more=true;
            ULONGLONG epoch=GetTickCount64(), step=0;
            int64_t frame=0;
            do {
                const int64_t sample=frame*(channel_pcm::rate/30);
                // Keep decoding off the game's audio thread. Limit the work
                // per tick even if a damaged clip has non-increasing timestamps.
                for(unsigned i=0;more && i<192 && pcm.end<sample+channel_pcm::rate*3;++i) {
                    hr=audio.next(packet);
                    if(hr==S_OK) pcm.put(packet);
                    else { more=false; if(FAILED(hr)) log("Episode audio decode error. Padding with silence.\n"); }
                }
                ULONGLONG due=epoch+(step*1000)/30, now=GetTickCount64();
                if(now>due+250) { epoch=now; step=0; due=now; }
                if(due>now) Sleep((DWORD)(due-now));
                AcquireSRWLockExclusive(&pixelsLock);
                memcpy(pixels.get(),next.get(),channel_media::Bytes);
                ReleaseSRWLockExclusive(&pixelsLock);
                pcm.display(sample);
                mediaReady.store(true);
                if(!frame) {
                    char line[96]{};
                    sprintf_s(line,"Episode %zu/%zu ready, buffered %lld PCM frames.\n",index+1,list.size(),pcm.end);
                    log(line);
                }
                if(!started) {
                    while(!selected.load()) Sleep(10);
                    epoch=GetTickCount64(); started=true;
                    log("First tune. Continuous programme clock started.\n");
                }
                ++step; ++frame;
            } while(video.next(next.get())==S_OK);
        } else if(++failures>=list.size()) {
            mediaReady.store(false); log("No playable A/V clips. Stock TV retained.\n");
            Sleep(5000); failures=0;
        }
        index=(index+1)%list.size();
    }
}
struct Hook { uint32_t rva; void* detour; void** original; void* slot; bool installed; };
bool installImport(Hook& h) {
    auto** slot=(void**)(image+h.rva); void* fn{};
    __try {
        MEMORY_BASIC_INFORMATION m{};
        if(!VirtualQuery(slot,&m,sizeof(m)) || m.State!=MEM_COMMIT || (m.Protect&(PAGE_GUARD|PAGE_NOACCESS))) return false;
        fn=*slot;
        if(!fn || !VirtualQuery(fn,&m,sizeof(m)) || m.State!=MEM_COMMIT ||
           !(m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))) return false;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    DWORD old{},unused{}; if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)) return false;
    *h.original=fn; void* prev=InterlockedCompareExchangePointer(slot,h.detour,fn);
    VirtualProtect(slot,sizeof(void*),old,&unused);
    if(prev!=fn) return false;
    h.slot=slot; h.installed=true; return true;
}
void undo(Hook& h) {
    if(!h.installed) return;
    DWORD old{},unused{}; auto** p=(void**)h.slot;
    if(VirtualProtect(p,sizeof(void*),PAGE_READWRITE,&old)) {
        InterlockedCompareExchangePointer(p,*h.original,h.detour); VirtualProtect(p,sizeof(void*),old,&unused);
    }
}
bool nativeSignature(uint8_t* p,uint64_t hash,uint8_t (&prefix)[12]) {
    __try {
        if(p[0]==0xe9 || (p[0]==0xff && p[1]==0x25)) return false;
        bool found=false;
        for(int i=0;i+8<=0xc0;++i) { uint64_t v; memcpy(&v,p+i,8); if(v==hash) { found=true; break; } }
        if(!found) return false;
        memcpy(prefix,p,12); return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
DWORD WINAPI init(void*) {
    HMODULE pin{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,(LPCWSTR)&init,&pin)) return 0;
    wchar_t path[MAX_PATH]{},logPath[MAX_PATH]{};
    if(!GetModuleFileNameW(self,path,MAX_PATH)) return 0;
    auto* slash=wcsrchr(path,L'\\'); if(!slash) return 0; *slash=0;
    swprintf_s(logPath,L"%s\\fixed-tv-channel-loop.log",path);
    logFile=CreateFileW(logPath,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    for(int i=0;i<300 && !image;++i) {
        HMODULE host=GetModuleHandleW(L"ViceHook.dll");
        if(host) {
            auto base=(Base)GetProcAddress(host,"getGameBase"); auto version=(Version)GetProcAddress(host,"getGameVersion");
            if(base && version && version()==0x6AF783D4u) image=(uint8_t*)base();
        }
        if(!image) Sleep(200);
    }
    if(!image) { log("Unsupported title; inactive.\n"); return 0; }
    auto host=GetModuleHandleW(L"ViceHook.dll");
    auto install=(Install)GetProcAddress(host,"hookInstall");
    struct Handler { uint32_t rva; uint64_t hash; Native* callback; };
    Handler calls[]={
        {0x03c12810,0x41A3B779106F0024ull,&onSet},
        {0x03c10090,0xE0FCB7D6D18D9593ull,&onQueue},
        {0x03c17e40,0xB385BE27CFC70B7Aull,&onUpdate}};
    for(unsigned i=0;i<3;++i) {
        uint8_t prefix[12]{};
        auto& call=calls[i];
        if(!install || !nativeSignature(image+call.rva,call.hash,prefix) ||
           install(self,image+call.rva,(void*)call.callback,(void**)&originals[i],prefix,12)<=0) {
            log("Required TV native unavailable. Inactive.\n"); return 0;
        }
    }
    Hook hooks[]={
        {0x6794210,(void*)&onOpen,(void**)&openOriginal},
        {0x67941c0,(void*)&onClose,(void**)&closeOriginal},
        {0x6794220,(void*)&onRegister,(void**)&registerOriginal},
        {0x67941c8,(void*)&onFrame,(void**)&frameOriginal},
        {0x67941d8,(void*)&onWait,(void**)&waitOriginal}};
    for(auto& h:hooks) if(!installImport(h)) {
        for(auto& other:hooks) undo(other);
        log("Bink hook failed; inactive.\n"); return 0;
    }
    pixels=std::make_unique<uint8_t[]>(channel_media::Bytes);
    HANDLE a=CreateThread(nullptr,0,mediaWorker,nullptr,0,nullptr);
    HANDLE b=CreateThread(nullptr,0,selectWorker,nullptr,0,nullptr);
    if(a) CloseHandle(a); if(b) CloseHandle(b);
    log(a && b?"TV ready. Native channel queues and in-game audio.\n":"TV worker startup failed.\n");
    return 0;
}
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH) {
        self=module; DisableThreadLibraryCalls(module);
        HANDLE t=CreateThread(nullptr,0,init,nullptr,0,nullptr); if(t) CloseHandle(t);
    }
    return TRUE;
}
