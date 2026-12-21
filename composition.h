#pragma once
#include "fixture.h"
#include <dcomp.h>
#include <dxgi1_2.h>
#pragma comment(lib,"dcomp.lib")

// Render a window with the same extended styles as the live Skydive layer.
// Unlike UpdateLayeredWindow this uses a composition surface, not a GDI bitmap.
struct CompositionPanel {
    int w=1280,h=360;
    HWND window{};
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<IDXGISwapChain1> swap;
    com_ptr<IDCompositionDevice> comp;
    com_ptr<IDCompositionTarget> target;
    com_ptr<IDCompositionVisual> visual;
    CompositionPanel(){
        window=CreateWindowEx(WS_EX_NOREDIRECTIONBITMAP|WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST,
            L"STATIC",L"SkydiveVoice regression",WS_POPUP,0,0,w,h,nullptr,nullptr,nullptr,nullptr);
        if(!window)throw_last_error();
        check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
        auto dxgi=device.as<IDXGIDevice>();
        com_ptr<IDXGIAdapter> adapter;
        check_hresult(dxgi->GetAdapter(adapter.put()));
        com_ptr<IDXGIFactory2> factory;
        check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width=w;desc.Height=h;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=2;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;
        check_hresult(factory->CreateSwapChainForComposition(device.get(),&desc,nullptr,swap.put()));
        check_hresult(DCompositionCreateDevice(dxgi.get(),IID_PPV_ARGS(comp.put())));
        check_hresult(comp->CreateTargetForHwnd(window,TRUE,target.put()));
        check_hresult(comp->CreateVisual(visual.put()));
        check_hresult(visual->SetContent(swap.get()));
        check_hresult(target->SetRoot(visual.get()));
        check_hresult(comp->Commit());
        check_bool(SetWindowPos(window,HWND_BOTTOM,0,0,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW));
    }
    void present(Frame const& f){
        if(f.w!=w||f.h!=h)throw hresult_error(E_INVALIDARG);
        com_ptr<ID3D11Texture2D> buf;
        check_hresult(swap->GetBuffer(0,IID_PPV_ARGS(buf.put())));
        context->UpdateSubresource(buf.get(),0,nullptr,f.data.data(),w*4,0);
        check_hresult(swap->Present(1,0));
        DwmFlush();
    }
    ~CompositionPanel(){DestroyWindow(window);}
};
