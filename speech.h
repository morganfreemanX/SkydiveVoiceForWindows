#pragma once
#include "capture.h"
#include <mmsystem.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.SpeechSynthesis.h>
#include <winrt/Windows.Storage.Streams.h>
#include <deque>

namespace tts = winrt::Windows::Media::SpeechSynthesis;
using winrt::Windows::Storage::Streams::DataReader;

using winrt::Windows::Foundation::IAsyncOperation;

struct Sound {
    std::wstring id,language,label;
};
inline std::vector<Sound> voices(){
    std::vector<Sound> list;
    for(auto const& v:tts::SpeechSynthesizer::AllVoices()){
        std::wstring name(v.DisplayName());
        if(name.starts_with(L"Microsoft "))name.erase(0,10);
        if(name==L"Huihui")name=L"慧慧  Huihui";
        if(name==L"Yaoyao")name=L"瑶瑶  Yaoyao";
        if(name==L"Kangkang")name=L"康康  Kangkang";
        name+=v.Gender()==tts::VoiceGender::Female?L"   ·   女声   ·   ":L"   ·   男声   ·   ";
        name+=v.Language();
        list.push_back({v.Id().c_str(),v.Language().c_str(),name});
    }
    return list;
}
inline int indexOf(std::vector<Sound> const& list,std::wstring const& id,std::wstring const& language){
    for(int i=0;i<int(list.size());i++)if(list[i].id==id)return i;
    for(int i=0;i<int(list.size());i++)if(list[i].language==language)return i;
    return -1;
}
struct Audio {
    WAVEFORMATEX fmt{};
    std::vector<BYTE> pcm;
    void parse(std::vector<BYTE> const& wav){
        auto data=wav.data();
        if(wav.size()<12||memcmp(data,"RIFF",4)||memcmp(data+8,"WAVE",4))throw hresult_error(E_INVALIDARG);
        pcm.clear();fmt={};
        for(size_t pos=12;pos+8<=wav.size();){
            uint32_t n{};
            memcpy(&n,data+pos+4,4);
            if(n>wav.size()-pos-8)throw hresult_error(E_INVALIDARG);
            if(!memcmp(data+pos,"fmt ",4)&&n>=16)memcpy(&fmt,data+pos+8,16);
            if(!memcmp(data+pos,"data",4))pcm.assign(data+pos+8,data+pos+8+n);
            pos+=8ull+n+(n&1);
        }
        if(pcm.empty()||fmt.wFormatTag!=WAVE_FORMAT_PCM||fmt.wBitsPerSample!=16||!fmt.nBlockAlign||
           pcm.size()%fmt.nBlockAlign)throw hresult_error(E_INVALIDARG);
    }
};

// Keep all synthesis and waveOut lifetimes on one thread. Dropping the active
// operation on stop also prevents its result from ever reaching the device.
struct Speaker{
    tts::SpeechSynthesizer synth{nullptr};
    IAsyncOperation<tts::SpeechSynthesisStream> request{nullptr};
    DataReader reader{nullptr};
    winrt::Windows::Storage::Streams::DataReaderLoadOperation loading{nullptr};
    Audio audio;
    HWAVEOUT output{};
    WAVEHDR header{};
    ULONGLONG started{};
    bool busy()const{return request||loading||output;}
    void reset()noexcept{
        try{if(request)request.Cancel();}catch(...){}
        try{if(loading)loading.Cancel();}catch(...){}
        request=nullptr;loading=nullptr;reader=nullptr;synth=nullptr;
        if(output){
            waveOutReset(output);
            if(header.dwFlags&WHDR_PREPARED)waveOutUnprepareHeader(output,&header,sizeof header);
            waveOutClose(output);
            output=nullptr;header={};
        }
        audio.pcm.clear();
    }
    ~Speaker(){reset();}
    void begin(std::wstring const& text,std::wstring const& id,int rate,int volume){
        reset();
        synth=tts::SpeechSynthesizer();
        bool found=false;
        for(auto const& v:tts::SpeechSynthesizer::AllVoices()){
            if(v.Id()==id){synth.Voice(v);found=true;break;}
        }
        if(!found)throw hresult_error(E_INVALIDARG);
        synth.Options().SpeakingRate(rate/100.);
        synth.Options().AudioVolume(volume/100.);
        started=GetTickCount64();
        request=synth.SynthesizeTextToStreamAsync(text);
    }
    bool collect(){
        if(GetTickCount64()-started>20000)throw hresult_error(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        if(request){
            if(request.Status()==winrt::Windows::Foundation::AsyncStatus::Started)return false;
            auto stream=request.GetResults();
            auto n=stream.Size();
            if(!n||n>64000000)throw hresult_error(E_INVALIDARG);
            reader=DataReader(stream.GetInputStreamAt(0));
            loading=reader.LoadAsync(uint32_t(n));
            request=nullptr;
        }
        if(!loading||loading.Status()==winrt::Windows::Foundation::AsyncStatus::Started)return false;
        std::vector<BYTE> bytes(loading.GetResults());
        reader.ReadBytes(bytes);
        audio.parse(bytes);
        loading=nullptr;reader=nullptr;
        return true;
    }
    static void check(MMRESULT result){if(result!=MMSYSERR_NOERROR)throw hresult_error(E_FAIL);}
    bool finished(){
        if(!output){
            if(!collect())return false;
            check(waveOutOpen(&output,WAVE_MAPPER,&audio.fmt,0,0,CALLBACK_NULL));
            header.lpData=reinterpret_cast<char*>(audio.pcm.data());
            header.dwBufferLength=DWORD(audio.pcm.size());
            check(waveOutPrepareHeader(output,&header,sizeof header));
            check(waveOutWrite(output,&header,sizeof header));
        }
        if(!(header.dwFlags&WHDR_DONE))return false;
        reset();return true;
    }
};

inline std::deque<std::wstring> sentences(std::wstring const& text){
    std::deque<std::wstring> chunks;
    size_t from=0;
    for(size_t i=0;i<text.size();++i){
        if(i+1<text.size()&&text[i]>=0xd800&&text[i]<=0xdbff)continue;
        if(i+1==text.size()||i-from>=179||wcschr(L"。！？!?\n",text[i])){
            auto part=text.substr(from,i+1-from);
            if(part.find_first_not_of(L" \t\r\n。！？!?")!=part.npos)chunks.push_back(std::move(part));
            from=i+1;
        }
    }
    return chunks;
}

