#include "reader.h"
#include "speech.h"
#include "composition.h"
int wmain(int argc,wchar_t** argv)try{
    init_apartment();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetConsoleOutputCP(CP_UTF8);
    if(argc==2){
        auto finish=OpenEvent(SYNCHRONIZE,FALSE,argv[1]);
        if(!finish)return 1;
        CompositionPanel panel;
        auto test=draw(L"春天来了，花儿开了。",26,true,1);
        panel.present(test);
        for(int i=0;i<350;++i){
            MSG m{};
            while(PeekMessage(&m,nullptr,0,0,PM_REMOVE))DispatchMessage(&m);
            if(WaitForSingleObject(finish,30)==WAIT_OBJECT_0)break;
        }
        return 0;
    }
    auto engine=chinese();
    auto id=L"Local\\SkydiveVoiceCross"+std::to_wstring(GetCurrentProcessId());
    handle signal(CreateEvent(nullptr,TRUE,FALSE,id.c_str()));
    auto cmd=L"\""+std::wstring(argv[0])+L"\" "+id;
    STARTUPINFO si{sizeof si};PROCESS_INFORMATION pi{};
    check_bool(CreateProcess(nullptr,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi));
    handle child(pi.hProcess),childThread(pi.hThread);
    struct Guard{HANDLE done;~Guard(){SetEvent(done);}} done{signal.get()};
    HWND h{};
    for(int i=0;i<40;i++){
        h=FindWindow(L"STATIC",L"SkydiveVoice regression");
        DWORD pid{};
        GetWindowThreadProcessId(h,&pid);
        if(pid==pi.dwProcessId&&IsWindowVisible(h))break;
        h=nullptr;
        Sleep(60);
    }
    if(!h)return 2;
    Sleep(180);
    const auto start=GetTickCount64();
    Capture cap(h);
    Tracker tracker(false);Playback playback;Frame f;
    for(int i=0;i<12;i++){
        if(cap.read(f)){
            auto now=GetTickCount64();
            tracker.update(f,now);
            tracker.process(f,engine,playback,now,false,[&]{
                DWORD pid{};GetWindowThreadProcessId(h,&pid);return pid==pi.dwProcessId;
            });
        }
        Sleep(115);
    }
    if(playback.pending.size()!=1){printf("FAIL candidates=%zu\n",playback.pending.size());return 3;}
    auto part=playback.pending.front().part;
    printf("child=%lu reader=%lu expected fixture only: %s\n",pi.dwProcessId,GetCurrentProcessId(),to_string(part).c_str());
    if(keyOf(part)!=L"春天来了花儿开了")return 4;
    auto list=voices();
    auto index=indexOf(list,L"",L"zh-CN");
    if(index<0)return 5;
    Speaker speaker;
    speaker.begin(pronounce(part),list[index].id,100,0);
    while(!speaker.finished()){
        if(GetTickCount64()-start>10000)return 6;
        Sleep(20);
    }
    puts("PASS cross-process capture -> OCR -> one queued reply -> muted waveOut completion");
    return 0;
}catch(hresult_error const& e){printf("FAIL %08x\n",unsigned(e.code()));return 7;}
