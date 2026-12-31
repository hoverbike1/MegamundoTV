#pragma once
#include "channel_media.h"
#include <propidl.h>
#include <algorithm>

namespace channel_audio {
using channel_media::ComPtr;
constexpr UINT32 Rate=48000, Channels=2, Align=4;
constexpr LONGLONG Second=10000000;
struct Packet {
    std::vector<uint8_t> data;
    LONGLONG time{};
};
struct Reader {
    ComPtr<IMFSourceReader> reader;
    HRESULT open(const std::wstring& path) {
        reader.Reset();
        ComPtr<IMFAttributes> attrs;
        HRESULT hr=MFCreateAttributes(&attrs,1); if(FAILED(hr)) return hr;
        hr=MFCreateSourceReaderFromURL(path.c_str(),attrs.Get(),&reader); if(FAILED(hr)) return hr;
        hr=reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE); if(FAILED(hr)) return hr;
        hr=reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM,TRUE); if(FAILED(hr)) return hr;
        ComPtr<IMFMediaType> type;
        hr=MFCreateMediaType(&type); if(FAILED(hr)) return hr;
        hr=type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio); if(FAILED(hr)) return hr;
        hr=type->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM); if(FAILED(hr)) return hr;
        hr=type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,Channels); if(FAILED(hr)) return hr;
        hr=type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,Rate); if(FAILED(hr)) return hr;
        hr=type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16); if(FAILED(hr)) return hr;
        hr=type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,Align); if(FAILED(hr)) return hr;
        hr=type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,Rate*Align); if(FAILED(hr)) return hr;
        return reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,nullptr,type.Get());
    }
    HRESULT seek(LONGLONG time) {
        PROPVARIANT v{}; v.vt=VT_I8; v.hVal.QuadPart=std::max<LONGLONG>(0,time);
        return reader->SetCurrentPosition(GUID_NULL,v);
    }
    HRESULT next(Packet& p) {
        for(int tries=0;tries<32;++tries) {
            DWORD flags=0; LONGLONG time=0; ComPtr<IMFSample> sample;
            HRESULT hr=reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM,0,nullptr,&flags,&time,&sample);
            if(FAILED(hr)) return hr;
            if(flags & MF_SOURCE_READERF_ERROR) return E_FAIL;
            if(flags & MF_SOURCE_READERF_ENDOFSTREAM) return S_FALSE;
            if(flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                ComPtr<IMFMediaType> type; GUID sub{}; UINT32 rate=0,ch=0,bits=0;
                if(FAILED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,&type)) ||
                   FAILED(type->GetGUID(MF_MT_SUBTYPE,&sub)) || sub!=MFAudioFormat_PCM ||
                   FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate)) || rate!=Rate ||
                   FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&ch)) || ch!=Channels ||
                   FAILED(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,&bits)) || bits!=16) return MF_E_INVALIDMEDIATYPE;
            }
            if(!sample) continue;
            ComPtr<IMFMediaBuffer> b; hr=sample->ConvertToContiguousBuffer(&b); if(FAILED(hr)) return hr;
            BYTE* ptr=nullptr; DWORD max=0,len=0;
            hr=b->Lock(&ptr,&max,&len); if(FAILED(hr)) return hr;
            if(len>1024*1024 || len%Align) { b->Unlock(); return MF_E_INVALIDMEDIATYPE; }
            p.data.assign(ptr,ptr+len); p.time=time; b->Unlock();
            if(len) return S_OK;
        }
        return E_FAIL;
    }
};
inline void trimBefore(Packet& p,LONGLONG time) {
    if(p.time>=time) return;
    auto frames=(time-p.time)*Rate/Second;
    size_t bytes=std::min(p.data.size(),(size_t)frames*Align);
    p.data.erase(p.data.begin(),p.data.begin()+bytes);
    p.time+=(LONGLONG)(bytes/Align)*Second/Rate;
}
}
