#include "reader.h"
int main()try{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    init_apartment();
    auto engine=chinese();
    auto targets=largeOverlays();
    printf("overlays=%zu large=%zu\n",discover().size(),targets.size());
    for(auto [h,t]:targets)printf("target=%p %dx%d ex=%08lx\n",h,t.w,t.h,GetWindowLong(h,GWL_EXSTYLE));
    Watcher watcher;
    watcher.initial=false;
    auto start=GetTickCount64();
    while(GetTickCount64()-start<2800){
        watcher.tick(engine,false);
        for(auto const& part:watcher.playback.pending){
            auto key=keyOf(part.part);
            if(key.find(L"春天来了花儿开了")!=key.npos){puts("PASS expected reply queued");return 0;}
        }
        Sleep(40);
    }
    printf("FAIL expected reply missing streams=%zu candidates=%zu\n",watcher.streams.size(),watcher.playback.pending.size());
    return 2;
}catch(hresult_error const& e){printf("FAIL Retry HRESULT=%08x\n",unsigned(e.code()));return 1;}
