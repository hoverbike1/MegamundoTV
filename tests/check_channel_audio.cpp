#include "../src/channel_pcm.h"
static channel_pcm::Stream stream;
// Exercise the exact sample windows used by the plugin without opening any
// audio device. Thirty complete 1/30 s deliveries must come from the MP4.
static bool checkWindow(channel_audio::Reader& reader,channel_audio::Packet& p) {
    stream.reset();
    stream.put(p);
    for(unsigned i=0;i<192 && stream.end<3*48000;++i) {
        if(reader.next(p)!=S_OK) break;
        stream.put(p);
    }
    channel_pcm::Cursor cursor{};
    alignas(8) uint8_t block[1600*4]{};
    for(int tick=0;tick<30;++tick) {
        stream.display(1600*tick);
        if(stream.render(cursor,block,sizeof(block),2,48000)!=1600) return false;
    }
    return true;
}
int wmain() {
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(co)) return 1;
    HRESULT hr=MFStartup(MF_VERSION);
    if(FAILED(hr)) { CoUninitialize(); return 2; }
    auto list=channel_media::playlist(); unsigned ok=0;
    for(size_t i=0;i<list.size();++i) {
        channel_audio::Reader reader; channel_audio::Packet p;
        hr=reader.open(list[i]);
        if(SUCCEEDED(hr)) hr=reader.next(p);
        if(hr==S_OK && !p.data.empty() && checkWindow(reader,p)) ++ok;
        else std::printf("Clip %zu failed %08lX\n",i+1,(unsigned long)hr);
        if(i==0 && hr==S_OK) {
            hr=reader.seek(10*channel_audio::Second);
            if(SUCCEEDED(hr)) hr=reader.next(p);
            std::printf("Seek result %08lX, time %lld, bytes %zu\n",(unsigned long)hr,p.time,p.data.size());
        }
    }
    std::printf("Delivered first second through TV PCM buffer for %u/%zu clips.\n",ok,list.size());
    MFShutdown(); CoUninitialize();
    return list.empty() || ok!=list.size();
}
