#pragma once
#include "reader.h"
#include <thread>
#include <mutex>
#include <atomic>

// The worker owns the capture sessions. The window thread only sees a snapshot
// of status and a bounded batch of new text, never screenshots.
struct Listener{
    enum State{Starting,Waiting,Listening,Paused,NoOcr,Retry,Fault};
    struct Batch{
        State state=Starting;
        std::deque<std::wstring> lines;
        DWORD pid=0;
    };
    std::mutex mutex;
    Batch batch;
    std::atomic_bool quit=false,paused=false;
    std::atomic_uint generation=0;
    std::thread worker;
    void start(){
        worker=std::thread([this]{
            try{
                init_apartment();
                run();
                uninit_apartment();
            }catch(...){std::lock_guard lock(mutex);batch.state=Fault;}
        });
    }
    ~Listener(){quit=true;if(worker.joinable())worker.join();}
    void pause(bool value){
        std::lock_guard lock(mutex);
        paused=value;++generation;
        batch={};batch.state=value?Paused:Starting;
    }
    Batch take(){
        std::lock_guard lock(mutex);
        Batch out{batch.state,{},batch.pid};
        out.lines.swap(batch.lines);
        return out;
    }
    void run(){
        Watcher watch;
        // A reply already in view at launch or after a transient capture
        // failure is still eligible. Explicit resume keeps its quiet baseline.
        watch.initial=false;
        OcrEngine engine{nullptr};
        unsigned epoch=generation;
        ULONGLONG retry=0;
        SilentOutput sink;
        while(!quit){
            if(epoch!=generation){
                epoch=generation;
                watch.reset();watch.playback={};retry=0;
            }
            if(paused||GetTickCount64()<retry){Sleep(75);continue;}
            try{
                if(!engine)engine=chinese();
                watch.tick(engine,false);
                {
                    std::lock_guard lock(mutex);
                    if(epoch!=generation)continue;
                    batch.state=watch.streams.empty()?Waiting:Listening;
                    batch.pid=watch.streams.empty()?0:watch.streams.begin()->second->target.pid;
                    while(!watch.playback.pending.empty()){
                        auto part=watch.playback.pump(sink,GetTickCount64());
                        if(batch.lines.size()>=20)batch.lines.pop_front();
                        batch.lines.push_back(std::move(part));
                    }
                }
                watch.wait(false,nullptr);
            }catch(hresult_error const&){
                watch.reset();watch.initial=false;
                watch.playback.pending.clear();
                retry=GetTickCount64()+(engine?2500:10000);
                std::lock_guard lock(mutex);
                if(epoch==generation)batch.state=engine?Retry:NoOcr;
            }
        }
    }
};

