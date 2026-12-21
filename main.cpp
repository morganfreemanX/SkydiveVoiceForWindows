#include "listener.h"
#include "speech.h"
#include "settings.h"
#include "ui.h"
#include <shellapi.h>
#include <commctrl.h>
#include <wtsapi32.h>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {
constexpr UINT TRAY=WM_APP+8;
constexpr UINT VOICES_BASE=1000;
constexpr wchar_t title[]=L"SkydiveVoice";
constexpr wchar_t sample[]=L"你好，我可以朗读新的回复。你可以随时切换声音。";
constexpr wchar_t idleNote[]=L"本地识别可能包含标注或输入回显。使用麦克风时建议佩戴耳机。";
const UINT taskbarCreated=RegisterWindowMessage(L"TaskbarCreated");
const UINT showMessage=RegisterWindowMessage(L"SkydiveVoice.Show.Settings.v1");
const wchar_t* statusText(Listener::State state){
    switch(state){
    case Listener::Waiting:return L"等待 Skydive 显示回复";
    case Listener::Listening:return L"正在监听回复";
    case Listener::Paused:return L"监听已暂停";
    case Listener::NoOcr:return L"请安装简体中文 OCR 语言包";
    case Listener::Retry:return L"暂时无法识别，正在重试";
    case Listener::Fault:return L"监听异常，请重启程序";
    default:return L"正在准备本地识别";
    }
}

struct App{
    HWND h{};
    NOTIFYICONDATA tray{};
    HFONT heading{},bold{};
    bool trayOk=false,locked=false,paused=false,hotkeyError=false;
    Listener listener;
    Listener::State state=Listener::Starting;
    std::vector<Sound> list;
    Settings config;
    Speaker speaker;
    std::deque<std::wstring> queue;
    std::wstring last,status;
    handle host;
    DWORD pid=0;
    bool preview=false;
    ULONGLONG noticeUntil=0;
    HWND ctl(int id)const{return GetDlgItem(h,id);}
    void label(int id,std::wstring const& str){SetDlgItemText(h,id,str.c_str());}
    void enable(int id,bool value){
        auto control=ctl(id);
        if(bool(IsWindowEnabled(control))!=value)EnableWindow(control,value);
    }
    LRESULT send(int id,UINT m,WPARAM a=0,LPARAM b=0){return SendMessage(ctl(id),m,a,b);}
    void notice(std::wstring const& str){
        label(NOTICE,str);noticeUntil=GetTickCount64()+6500;
    }
    void show(){
        ShowWindow(h,IsIconic(h)?SW_RESTORE:SW_SHOW);
        SetForegroundWindow(h);
    }
    void hide(){
        if(trayOk)ShowWindow(h,SW_HIDE);
        else ShowWindow(h,SW_MINIMIZE);
    }
    void statusLine(){
        std::wstring next=locked?L"已锁定":speaker.busy()?(preview?L"正在试听":L"正在朗读"):
            paused?L"监听已暂停":statusText(state);
        if(next==status)return;
        status=next;label(STATE,next);
        auto tip=std::wstring(title)+L"  ·  "+next;
        wcsncpy_s(tray.szTip,tip.c_str(),_TRUNCATE);
        if(trayOk)Shell_NotifyIcon(NIM_MODIFY,&tray);
    }
    void addTray(){
        trayOk=Shell_NotifyIcon(NIM_ADD,&tray)!=FALSE;
        if(!trayOk){show();notice(L"托盘不可用，窗口将保留在任务栏。");}
    }
    void registerKeys(){
        for(int id:{TOGGLE,STOP_AUDIO,NEXT_VOICE})UnregisterHotKey(h,id);
        hotkeyError=false;
        if(config.keys==2)return;
        UINT mods=MOD_NOREPEAT|MOD_CONTROL|(config.keys==0?MOD_ALT:MOD_SHIFT);
        for(auto [cmd,key]:{std::pair{STOP_AUDIO,VK_F8},{TOGGLE,VK_F9},{NEXT_VOICE,VK_F10}}){
            if(!RegisterHotKey(h,cmd,mods,key))hotkeyError=true;
        }
        if(hotkeyError)notice(L"部分快捷键已被占用，请换一组快捷键。");
    }
    int current()const{return indexOf(list,config.id,config.language);}
    void updateValues(){
        wchar_t text[32]{};
        swprintf_s(text,L"%.2f ×",double(send(SPEED,TBM_GETPOS))/100.);
        label(RATE,text);
        label(PCT,std::to_wstring(send(VOLUME,TBM_GETPOS))+L"%");
    }
    void sync(){
        auto i=current();
        send(CHOICE,CB_SETCURSEL,i);
        label(CURRENT,i<0?L"请选择声音":L"当前使用  "+list[i].label);
        send(SPEED,TBM_SETPOS,TRUE,config.rate);
        send(VOLUME,TBM_SETPOS,TRUE,config.volume);
        send(KEYS,CB_SETCURSEL,config.keys);
        CheckDlgButton(h,AUTO_READ,config.automatic?BST_CHECKED:BST_UNCHECKED);
        updateValues();
    }
    void selectVoice(int i){
        if(i<0||i>=int(list.size()))return;
        config.id=list[i].id;
        config.language=list[i].language;
    }
    void save(){
        try{config.write(Settings::file());notice(L"设置已保存，新的声音从下一句生效。");}
        catch(...){notice(L"本次设置已应用，无法保存到本地。");}
        sync();
    }
    void stop(){
        queue.clear();speaker.reset();preview=false;
        enable(STOP_AUDIO,false);
        statusLine();
    }
    void apply(){
        selectVoice(int(send(CHOICE,CB_GETCURSEL)));
        config.rate=int(send(SPEED,TBM_GETPOS));
        config.volume=int(send(VOLUME,TBM_GETPOS));
        config.keys=int(send(KEYS,CB_GETCURSEL));
        config.automatic=IsDlgButtonChecked(h,AUTO_READ)==BST_CHECKED;
        if(!config.automatic||preview)stop();
        save();registerKeys();
    }
    void init(HWND hwnd){
        h=hwnd;
        LOGFONT font{};
        GetObject(reinterpret_cast<HFONT>(SendMessage(h,WM_GETFONT,0,0)),sizeof font,&font);
        font.lfWeight=FW_SEMIBOLD;
        bold=CreateFontIndirect(&font);
        font.lfHeight=MulDiv(font.lfHeight,15,10);
        heading=CreateFontIndirect(&font);
        send(TITLE,WM_SETFONT,reinterpret_cast<WPARAM>(heading));
        for(int id:{SECTION,TIP})send(id,WM_SETFONT,reinterpret_cast<WPARAM>(bold));
        tray.cbSize=sizeof(tray);tray.hWnd=h;tray.uID=1;tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        tray.uCallbackMessage=TRAY;
        tray.hIcon=LoadIcon(GetModuleHandle(nullptr),MAKEINTRESOURCE(LOGO));
        SendMessage(h,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(tray.hIcon));
        SendMessage(h,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(tray.hIcon));
        statusLine();addTray();
        send(SPEED,TBM_SETRANGE,TRUE,MAKELONG(60,180));
        send(SPEED,TBM_SETLINESIZE,0,5);
        send(VOLUME,TBM_SETRANGE,TRUE,MAKELONG(0,100));
        for(auto keys:{L"Ctrl + Alt    ·    F8 停止  /  F9 暂停  /  F10 换声",
                       L"Ctrl + Shift  ·    F8 停止  /  F9 暂停  /  F10 换声",L"关闭全局快捷键"})
            send(KEYS,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(keys));
        label(LAST,L"等待新回复。关闭自动朗读并应用后，可在这里确认文字再朗读。");
        label(NOTICE,idleNote);
        try{config=Settings::read(Settings::file());}
        catch(...){notice(L"未能载入设置，已恢复默认值。");}
        list=voices();
        for(auto const& v:list)send(CHOICE,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(v.label.c_str()));
        int i=current();
        if(i>=0){
            if(!config.id.empty()&&config.id!=list[i].id)notice(L"原声音已移除，已选用同语言的声音。");
            selectVoice(i);
        }else if(list.empty()){
            enable(PREVIEW,false);
            notice(L"未找到系统声音，请在 Windows 设置中添加语音包后重启。");
        }else{
            config.automatic=false;
            notice(L"缺少匹配的语音包，请手动选择声音后应用。");
        }
        enable(STOP_AUDIO,false);enable(REPLAY,false);
        sync();registerKeys();
        WTSRegisterSessionNotification(h,NOTIFY_FOR_THIS_SESSION);
        listener.start();
        SetTimer(h,1,35,nullptr);
    }
    void clearLast(){
        last.clear();label(LAST,L"等待新回复。");enable(REPLAY,false);
    }
    void updatePause(){
        stop();listener.pause(paused||locked);
        state=(paused||locked)?Listener::Paused:Listener::Starting;
        label(TOGGLE,paused?L"恢复监听":L"暂停监听");
        statusLine();
    }
    void append(std::wstring const& s){
        for(auto& part:sentences(s)){
            if(queue.size()>=40)queue.pop_front();
            queue.push_back(std::move(part));
        }
    }
    void tick(){
        auto batch=listener.take();
        state=batch.state;
        if(noticeUntil&&GetTickCount64()>noticeUntil){
            label(NOTICE,hotkeyError?L"快捷键冲突，请换一组快捷键。":idleNote);
            noticeUntil=0;
        }
        if(host&&WaitForSingleObject(host.get(),0)==WAIT_OBJECT_0){
            host.close();pid=0;stop();clearLast();batch.lines.clear();
        }
        if(!paused&&!locked){
            if(batch.pid&&batch.pid!=pid){
                if(pid){stop();clearLast();}
                pid=batch.pid;
                host.attach(OpenProcess(SYNCHRONIZE,FALSE,pid));
            }
            for(auto& part:batch.lines){
                last=std::move(part);label(LAST,last);enable(REPLAY,true);
                if(config.automatic&&current()>=0)append(last);
            }
        }
        try{
            if(speaker.busy()&&speaker.finished())preview=false;
            if(!locked&&!speaker.busy()&&!queue.empty()){
                speaker.begin(pronounce(queue.front()),config.id,config.rate,config.volume);
                queue.pop_front();
            }
        }catch(...){stop();notice(L"朗读失败，请检查系统语音包和默认音频设备。");}
        enable(STOP_AUDIO,speaker.busy()||!queue.empty());
        statusLine();
    }
    void menu(){
        auto m=CreatePopupMenu();
        auto sub=CreatePopupMenu();
        AppendMenu(m,MF_STRING,RESTORE_APP,L"打开设置");
        SetMenuDefaultItem(m,RESTORE_APP,FALSE);
        AppendMenu(m,MF_STRING,TOGGLE,paused?L"恢复监听":L"暂停监听");
        AppendMenu(m,MF_STRING|(config.automatic?MF_CHECKED:0),AUTO_READ,L"自动朗读");
        AppendMenu(m,MF_STRING|(last.empty()?MF_GRAYED:0),REPLAY,L"朗读最近一条");
        AppendMenu(m,MF_STRING,STOP_AUDIO,L"停止播放");
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        for(int i=0;i<int(list.size());i++)AppendMenu(sub,MF_STRING|(i==current()?MF_CHECKED:0),VOICES_BASE+i,list[i].label.c_str());
        AppendMenu(m,MF_POPUP|(list.empty()?MF_GRAYED:0),reinterpret_cast<UINT_PTR>(sub),L"切换声音");
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        AppendMenu(m,MF_STRING,QUIT_APP,L"退出程序");
        POINT p{};GetCursorPos(&p);SetForegroundWindow(h);
        int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,h,nullptr);
        DestroyMenu(m);PostMessage(h,WM_NULL,0,0);
        if(cmd)command(cmd);
    }
    void command(int id){
        if(id==QUIT_APP){DestroyWindow(h);return;}
        if(locked)return;
        if(id==RESTORE_APP)show();
        if(id==IDCANCEL){sync();if(preview)stop();hide();}
        if(id==TOGGLE){paused=!paused;updatePause();}
        if(id==STOP_AUDIO){
            stop();
            // Ignore any recognition already handed off before the stop.
            listener.take();
        }
        if(id==REPLAY&&!last.empty()){
            if(current()<0){notice(L"请先选择声音并应用设置。");return;}
            stop();append(last);
        }
        if(id==APPLY_NOW)apply();
        if(id==AUTO_READ){
            config.automatic=!config.automatic;
            if(!config.automatic)stop();
            save();
        }
        if(id==PREVIEW){
            int i=int(send(CHOICE,CB_GETCURSEL));if(i<0)return;
            stop();
            try{
                preview=true;
                speaker.begin(list[i].language.starts_with(L"zh")?sample:L"Hello. This is a test of your selected voice.",
                              list[i].id,int(send(SPEED,TBM_GETPOS)),int(send(VOLUME,TBM_GETPOS)));
            }catch(...){stop();notice(L"试听失败，请检查选择的语音包。");}
        }
        if(id==NEXT_VOICE&&!list.empty())id=int(VOICES_BASE)+(current()+1)%int(list.size());
        if(id>=int(VOICES_BASE)&&id<int(VOICES_BASE+list.size())){
            if(preview)stop();
            selectVoice(id-int(VOICES_BASE));save();
        }
    }
    INT_PTR message(UINT m,WPARAM w,LPARAM l){
        if(m==showMessage){show();return TRUE;}
        if(m==taskbarCreated){addTray();return TRUE;}
        switch(m){
        case WM_CTLCOLORSTATIC:{
            auto id=GetDlgCtrlID(reinterpret_cast<HWND>(l));
            if(id==STATE||id==TITLE||id==CURRENT||id==NOTICE||id==SECTION||id==TIP){
                HDC dc=reinterpret_cast<HDC>(w);
                SetTextColor(dc,id==STATE?RGB(0,109,96):id==NOTICE||id==CURRENT?RGB(67,84,99):RGB(19,47,66));
                SetBkMode(dc,TRANSPARENT);
                return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_3DFACE));
            }
            return FALSE;
        }
        case WM_WTSSESSION_CHANGE:
            if(w==WTS_SESSION_LOCK||w==WTS_SESSION_UNLOCK){
                locked=w==WTS_SESSION_LOCK;updatePause();clearLast();
            }
            return TRUE;
        case WM_HOTKEY:command(int(w));return TRUE;
        case WM_HSCROLL:updateValues();return TRUE;
        case WM_COMMAND:
            if(LOWORD(w)==AUTO_READ&&l)return FALSE;
            if(HIWORD(w)==BN_CLICKED){command(LOWORD(w));return TRUE;}
            return FALSE;
        case WM_CLOSE:command(IDCANCEL);return TRUE;
        case WM_TIMER:if(w==1)tick();return TRUE;
        case TRAY:
            if(l==WM_LBUTTONUP)show();
            if(l==WM_RBUTTONUP)menu();
            return TRUE;
        case WM_DESTROY:
            KillTimer(h,1);listener.quit=true;stop();
            WTSUnRegisterSessionNotification(h);
            Shell_NotifyIcon(NIM_DELETE,&tray);
            DeleteObject(heading);DeleteObject(bold);
            PostQuitMessage(0);return TRUE;
        }
        return FALSE;
    }
};
INT_PTR CALLBACK dialog(HWND h,UINT m,WPARAM w,LPARAM l)noexcept{
    try{
        if(m==WM_INITDIALOG){
            auto app=reinterpret_cast<App*>(l);
            SetWindowLongPtr(h,DWLP_USER,l);app->init(h);return TRUE;
        }
        auto app=reinterpret_cast<App*>(GetWindowLongPtr(h,DWLP_USER));
        return app?app->message(m,w,l):FALSE;
    }catch(...){
        MessageBox(h,L"运行失败，请检查系统语音与 OCR 组件。",title,MB_ICONERROR);
        DestroyWindow(h);return TRUE;
    }
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int)try{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    init_apartment();
    handle single(CreateMutex(nullptr,FALSE,L"Local\\SkydiveVoice.Main.v1"));
    if(!single)return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        if(auto other=FindWindow(L"#32770",title))PostMessage(other,showMessage,0,0);
        return 0;
    }
    INITCOMMONCONTROLSEX controls{sizeof controls,ICC_BAR_CLASSES|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    App app;
    HWND h=CreateDialogParam(instance,MAKEINTRESOURCE(WINDOW_ID),nullptr,dialog,reinterpret_cast<LPARAM>(&app));
    if(!h)return 2;
    app.show();
    MSG m{};
    while(GetMessage(&m,nullptr,0,0)>0){
        if(!IsDialogMessage(h,&m)){TranslateMessage(&m);DispatchMessage(&m);}
    }
    return 0;
}catch(...){MessageBox(nullptr,L"无法启动 SkydiveVoice。",title,MB_ICONERROR);return 1;}

