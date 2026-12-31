#include "../src/channel_media.h"
#include <memory>
int wmain(int argc,wchar_t** argv) {
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(co)) return 1;
    HRESULT hr=MFStartup(MF_VERSION);
    if(FAILED(hr)) { CoUninitialize(); return 2; }
    auto list=channel_media::playlist();
    auto frame=std::make_unique<uint8_t[]>(channel_media::Bytes);
    if(argc>1 && wcscmp(argv[1],L"--bench")==0 && !list.empty()) {
        unsigned frames=0;
        {
            channel_media::Reader reader; hr=reader.open(list[0]);
            ULONGLONG start=GetTickCount64();
            if(SUCCEEDED(hr)) while(frames<300 && (hr=reader.next(frame.get()))==S_OK) ++frames;
            std::printf("Decoded %u frames in %llu ms, result %08lX.\n",frames,GetTickCount64()-start,(unsigned long)hr);
            std::fflush(stdout);
        }
        MFShutdown(); CoUninitialize(); return frames!=300;
    }
    unsigned ok=0;
    for(size_t i=0;i<list.size();++i) {
        channel_media::Reader reader;
        hr=reader.open(list[i]);
        if(FAILED(hr)) std::printf("open failed %08lX\n",(unsigned long)hr);
        else { hr=reader.next(frame.get()); if(hr!=S_OK) std::printf("next failed %08lX\n",(unsigned long)hr); }
        if(hr==S_OK) ++ok;
        else std::printf("Clip %zu failed: %08lX\n",i+1,(unsigned long)hr);
    }
    std::printf("Decoded first frame of %u/%zu clips.\n",ok,list.size());
    MFShutdown(); CoUninitialize();
    return list.empty() || ok!=list.size();
}
