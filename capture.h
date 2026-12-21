#pragma once
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <memory>
#include <vector>
#include <string>
#include <cstdio>
#include <algorithm>

using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
struct Pixel { BYTE b,g,r,a; };
struct Frame { int w=0,h=0; std::vector<Pixel> data; bool blackMatte=false; };

// Win10 may reject nonactivating tool windows with E_INVALIDARG. Request
// only that layered HWND's own rendered content, never the screen DC.
struct LayeredFrame {
    HWND window;
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ old{};
    Pixel* pixels{};
    int w,h;
    explicit LayeredFrame(HWND hwnd):window(hwnd){
        RECT r{};
        if(!(GetWindowLongPtr(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED)||!GetWindowRect(hwnd,&r))
            throw hresult_error(E_INVALIDARG);
        w=r.right-r.left;h=r.bottom-r.top;
        if(w<=0||h<=0||w>16384||h>16384)throw hresult_error(E_INVALIDARG);
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        dc=CreateCompatibleDC(nullptr);
        if(!dc)throw_last_error();
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
        if(!bitmap){DeleteDC(dc);throw hresult_error(E_OUTOFMEMORY);}
        old=SelectObject(dc,bitmap);
    }
    ~LayeredFrame(){
        SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    }
    bool read(Frame& f){
        DWORD affinity{};
        if(!GetWindowDisplayAffinity(window,&affinity)||affinity||IsHungAppWindow(window))
            throw hresult_error(E_ACCESSDENIED);
        std::fill_n(pixels,size_t(w)*h,Pixel{});
        if(!PrintWindow(window,dc,PW_RENDERFULLCONTENT))throw hresult_error(E_FAIL);
        GdiFlush();
        f.w=w;f.h=h;f.data.assign(pixels,pixels+size_t(w)*h);
        // Some systems composite against opaque black. Mask only the exact
        // background colour and leave glyph pixels untouched.
        f.blackMatte=std::all_of(f.data.begin(),f.data.end(),[](Pixel p){return p.a==255;});
        if(f.blackMatte)
            for(auto& p:f.data)if(!(p.r|p.g|p.b))p.a=0;
        return true;
    }
};
// Non-activating composition windows can have no GDI bitmap. Ask DWM to
// composite just the source HWND into a private, offscreen tool window.
// All painting stays on the listener thread. Never request a desktop image.
struct WindowThumbnail {
    HWND source{},window{};
    HTHUMBNAIL thumbnail{};
    DWORD pid{};
    void validate()const{
        DWORD affinity{},owner{};
        GetWindowThreadProcessId(source,&owner);
        if(!owner||owner!=pid||!IsWindowVisible(source)||IsIconic(source)||
           !GetWindowDisplayAffinity(source,&affinity)||affinity)
            throw hresult_error(E_ACCESSDENIED);
    }
    void open(HWND h){
        source=h;
        GetWindowThreadProcessId(h,&pid);
        validate();
        RECT r{};
        check_bool(GetWindowRect(h,&r));
        int w=r.right-r.left,height=r.bottom-r.top;
        int left=GetSystemMetrics(SM_XVIRTUALSCREEN)-w-32;
        WNDCLASS wc{};
        wc.hInstance=GetModuleHandle(nullptr);
        wc.lpfnWndProc=DefWindowProc;
        wc.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName=L"SkydiveVoice.ReplyThumbnail";
        if(!RegisterClass(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)throw_last_error();
        window=CreateWindowEx(WS_EX_TOOLWINDOW|WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,
            wc.lpszClassName,L"",WS_POPUP,left,0,w,height,nullptr,nullptr,wc.hInstance,nullptr);
        check_bool(window!=nullptr);
        check_bool(SetLayeredWindowAttributes(window,0,255,LWA_ALPHA));
        check_bool(SetWindowPos(window,HWND_BOTTOM,left,0,w,height,SWP_NOACTIVATE|SWP_SHOWWINDOW));
        check_hresult(DwmRegisterThumbnail(window,h,&thumbnail));
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags=DWM_TNP_VISIBLE|DWM_TNP_RECTDESTINATION;
        p.fVisible=true;p.rcDestination={0,0,w,height};
        check_hresult(DwmUpdateThumbnailProperties(thumbnail,&p));
        DwmFlush();
    }
    void pump(){
        validate();
        MSG message{};
        while(PeekMessage(&message,window,0,0,PM_REMOVE))DispatchMessage(&message);
    }
    ~WindowThumbnail(){
        if(thumbnail)DwmUnregisterThumbnail(thumbnail);
        if(window)DestroyWindow(window);
    }
};
struct Capture {
    std::unique_ptr<WindowThumbnail> thumbnail;
    std::unique_ptr<LayeredFrame> layered;
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<ID3D11Texture2D> staging;
    GraphicsCaptureItem item{nullptr};
    Direct3D11CaptureFramePool pool{nullptr};
    GraphicsCaptureSession session{nullptr};

    explicit Capture(HWND hwnd) {
        auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        auto hr=factory->CreateForWindow(hwnd,guid_of<GraphicsCaptureItem>(),put_abi(item));
        if(hr==E_INVALIDARG){
            if(GetWindowLongPtr(hwnd,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP){
                thumbnail=std::make_unique<WindowThumbnail>();
                thumbnail->open(hwnd);
                hwnd=thumbnail->window;
            }
            layered=std::make_unique<LayeredFrame>(hwnd);
            return;
        }
        check_hresult(hr);
        check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,
            device.put(),nullptr,context.put()));
        com_ptr<::IInspectable> wrapped;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), wrapped.put()));
        pool=Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped.as<Direct3D11::IDirect3DDevice>(),
            DirectXPixelFormat::B8G8R8A8UIntNormalized,2,item.Size());
        session=pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        session.StartCapture();
    }
    ~Capture() {
        try { if(session) session.Close(); } catch(...) {}
        try { if(pool) pool.Close(); } catch(...) {}
    }
    bool read(Frame& f) {
        if(thumbnail)thumbnail->pump();
        if(layered)return layered->read(f);
        auto frame=pool.TryGetNextFrame();
        if(!frame) return false;
        if(auto next=pool.TryGetNextFrame()) frame=std::move(next);
        auto size=frame.ContentSize();
        auto access=frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> texture;
        check_hresult(access->GetInterface(guid_of<ID3D11Texture2D>(),texture.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if(size.Width!=int(desc.Width)||size.Height!=int(desc.Height)||size.Width<=0||size.Height<=0)
            throw hresult_error(E_CHANGED_STATE);
        if(!staging) {
            desc.Usage=D3D11_USAGE_STAGING;
            desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            desc.BindFlags=desc.MiscFlags=0;
            check_hresult(device->CreateTexture2D(&desc,nullptr,staging.put()));
        }
        f.w=size.Width; f.h=size.Height; f.data.resize(size_t(f.w)*f.h);
        context->CopyResource(staging.get(),texture.get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check_hresult(context->Map(staging.get(),0,D3D11_MAP_READ,0,&map));
        for(int y=0;y<f.h;++y)
            memcpy(f.data.data()+y*f.w,(BYTE*)map.pData+y*map.RowPitch,f.w*sizeof(Pixel));
        context->Unmap(staging.get(),0);
        return true;
    }
};




