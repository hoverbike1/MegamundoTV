#pragma once
// Fixed local playlist. Media Foundation decodes only the user's listed files.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace channel_media {
using Microsoft::WRL::ComPtr;
constexpr size_t Y=1920ull*1080, C=960ull*540, Bytes=Y+2*C;
inline std::vector<std::wstring> playlist() {
    std::vector<std::wstring> out;
    FILE* f=nullptr;
    const wchar_t* list = _wgetenv(L"MEGAMUNDO_TV_PLAYLIST");
    if (!list || !*list || _wfopen_s(&f,list,L"rb") || !f) return out;
    std::vector<char> bytes;
    char chunk[4096]; size_t n;
    while ((n=fread(chunk,1,sizeof(chunk),f))!=0) bytes.insert(bytes.end(),chunk,chunk+n);
    fclose(f);
    if(bytes.size()>1024*1024) return {};
    int start=bytes.size()>=3 && (uint8_t)bytes[0]==0xef && (uint8_t)bytes[1]==0xbb && (uint8_t)bytes[2]==0xbf?3:0;
    int len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data()+start,(int)bytes.size()-start,nullptr,0);
    if(len<=0) return {};
    std::wstring text(len,L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data()+start,(int)bytes.size()-start,text.data(),len);
    size_t pos=0;
    while(pos<text.size()) {
        size_t end=text.find(L'\n',pos); if(end==std::wstring::npos) end=text.size();
        auto line=text.substr(pos,end-pos);
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        if(!line.empty()) out.push_back(line);
        pos=end+1;
    }
    return out;
}
struct Reader {
    ComPtr<IMFSourceReader> reader;
    UINT32 storageHeight=1080;
    HRESULT open(const std::wstring& path) {
        reader.Reset();
        storageHeight=1080;
        ComPtr<IMFAttributes> attrs;
        HRESULT hr=MFCreateAttributes(&attrs,1);
        if(FAILED(hr)) return hr;
        hr=MFCreateSourceReaderFromURL(path.c_str(),attrs.Get(),&reader);
        if(FAILED(hr)) return hr;
        hr=reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE);
        if(FAILED(hr)) return hr;
        hr=reader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM,TRUE);
        if(FAILED(hr)) return hr;
        ComPtr<IMFMediaType> type;
        hr=MFCreateMediaType(&type); if(FAILED(hr)) return hr;
        ComPtr<IMFMediaType> native;
        hr=reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,&native);
        if(FAILED(hr)) { fprintf(stderr,"native %08lX\n",(unsigned long)hr); return hr; }
        UINT32 nw=0,nh=0,nr=0,nd=0;
        hr=MFGetAttributeSize(native.Get(),MF_MT_FRAME_SIZE,&nw,&nh); if(FAILED(hr)) { fprintf(stderr,"native size %08lX\n",(unsigned long)hr); return hr; }
        hr=MFGetAttributeRatio(native.Get(),MF_MT_FRAME_RATE,&nr,&nd); if(FAILED(hr)) { fprintf(stderr,"native rate %08lX\n",(unsigned long)hr); return hr; }
        hr=type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video); if(FAILED(hr)) return hr;
        hr=type->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12); if(FAILED(hr)) return hr;
        hr=MFSetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,nw,nh); if(FAILED(hr)) return hr;
        hr=MFSetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,nr,nd); if(FAILED(hr)) return hr;
        hr=reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,type.Get());
        if(FAILED(hr)) {
            GUID sub{}; native->GetGUID(MF_MT_SUBTYPE,&sub);
            fprintf(stderr,"SetCurrentMediaType failed %08lX native=%08lX %ux%u %u/%u\n",(unsigned long)hr,(unsigned long)sub.Data1,nw,nh,nr,nd);
            return hr;
        }
        type.Reset();
        hr=reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,&type);
        if(FAILED(hr)) return hr;
        UINT32 w=0,h=0,rate=0,den=0;
        hr=MFGetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,&w,&h);
        if(FAILED(hr) || w!=1920 || h!=1080) { fprintf(stderr,"size %u %u hr %08lX\n",w,h,(unsigned long)hr); return MF_E_INVALIDMEDIATYPE; }
        hr=MFGetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,&rate,&den);
        if(FAILED(hr) || !den || rate!=30*den) { fprintf(stderr,"rate %u/%u hr %08lX\n",rate,den,(unsigned long)hr); return MF_E_INVALIDMEDIATYPE; }
        return S_OK;
    }
    // S_FALSE means end of clip. The output is planar Y, Cb, Cr.
    HRESULT next(uint8_t* dst) {
        for(int tries=0;tries<32;++tries) {
            DWORD flags=0; LONGLONG time=0; ComPtr<IMFSample> sample;
            HRESULT hr=reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,nullptr,&flags,&time,&sample);
            if(FAILED(hr)) { fprintf(stderr,"read %08lX\n",(unsigned long)hr); return hr; }
            if(flags & MF_SOURCE_READERF_ERROR) return E_FAIL;
            if(flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                ComPtr<IMFMediaType> current; GUID sub{}; UINT32 w=0,h=0;
                hr=reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,&current);
                if(FAILED(hr) || FAILED(current->GetGUID(MF_MT_SUBTYPE,&sub)) || sub!=MFVideoFormat_NV12 ||
                   FAILED(MFGetAttributeSize(current.Get(),MF_MT_FRAME_SIZE,&w,&h)) || w!=1920 || (h!=1080 && h!=1088)) {
                    fprintf(stderr,"changed subtype %08lX size %u %u hr %08lX\n",(unsigned long)sub.Data1,w,h,(unsigned long)hr);
                    return MF_E_INVALIDMEDIATYPE;
                }
                storageHeight=h;
            }
            if(flags & MF_SOURCE_READERF_ENDOFSTREAM) return S_FALSE;
            if(!sample) continue;
            ComPtr<IMFMediaBuffer> buffer;
            hr=sample->ConvertToContiguousBuffer(&buffer); if(FAILED(hr)) return hr;
            // Contiguous NV12 may have padded rows. Prefer the 2-D buffer's
            // documented contiguous representation when available.
            ComPtr<IMF2DBuffer> two;
            if(SUCCEEDED(buffer.As(&two))) {
                DWORD len=0; hr=two->GetContiguousLength(&len);
                size_t stored=1920ull*storageHeight*3/2;
                if(FAILED(hr) || len!=stored) { fprintf(stderr,"2D length %lu expected %zu hr %08lX\n",len,stored,(unsigned long)hr); return MF_E_INVALIDMEDIATYPE; }
                std::vector<uint8_t> nv(len);
                hr=two->ContiguousCopyTo(nv.data(),len); if(FAILED(hr)) return hr;
                memcpy(dst,nv.data(),Y);
                size_t uv=1920ull*storageHeight;
                for(size_t i=0;i<C;++i) { dst[Y+i]=nv[uv+2*i]; dst[Y+C+i]=nv[uv+2*i+1]; }
            } else {
                BYTE* p=nullptr; DWORD max=0,len=0;
                hr=buffer->Lock(&p,&max,&len); if(FAILED(hr)) return hr;
                size_t stored=1920ull*storageHeight*3/2;
                if(len!=stored) { fprintf(stderr,"linear length %lu expected %zu\n",len,stored); buffer->Unlock(); return MF_E_INVALIDMEDIATYPE; }
                memcpy(dst,p,Y);
                size_t uv=1920ull*storageHeight;
                for(size_t i=0;i<C;++i) { dst[Y+i]=p[uv+2*i]; dst[Y+C+i]=p[uv+2*i+1]; }
                buffer->Unlock();
            }
            return S_OK;
        }
        return E_FAIL;
    }
};
}
