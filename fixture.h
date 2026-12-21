#pragma once
#include "capture.h"
#include "speech.h"
#include <stdexcept>

inline Frame draw(std::wstring const& s,int size,bool dark,int bubble=0,const wchar_t* face=L"Microsoft YaHei"){
    Frame f{1280,360,{}};
    f.data.resize(f.w*f.h);
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),f.w,-f.h,1,32,BI_RGB};
    HDC dc=CreateCompatibleDC(nullptr);
    void* ptr=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&ptr,nullptr,0);
    if(!bitmap||!dc)throw std::runtime_error("GDI");
    auto old=SelectObject(dc,bitmap);
    HFONT font=CreateFont(-size,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,0,0,face);
    if(!font)throw std::runtime_error("font");
    auto previous=SelectObject(dc,font);
    RECT rc{350,110,930,250};
    if(bubble){
        SIZE ext{};
        GetTextExtentPoint32(dc,s.c_str(),(int)s.size(),&ext);
        rc.left=640-ext.cx/2-17;rc.right=rc.left+ext.cx+34;
        rc.top=180-ext.cy/2-8;rc.bottom=rc.top+ext.cy+16;
    }
    FillRect(dc,&rc,(HBRUSH)GetStockObject(dark?BLACK_BRUSH:WHITE_BRUSH));
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,dark?0xffffff:0);
    DrawText(dc,s.c_str(),-1,&rc,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    GdiFlush();
    for(int y=rc.top;y<rc.bottom;++y)for(int x=rc.left;x<rc.right;++x){
        auto k=y*f.w+x;
        f.data.at(k)=static_cast<Pixel*>(ptr)[k];f.data.at(k).a=255;
    }
    SelectObject(dc,previous);SelectObject(dc,old);DeleteObject(font);DeleteObject(bitmap);DeleteDC(dc);
    return f;
}


struct Panel{
    int w=1920,h=1080;
    HWND window=nullptr;
    HDC dc=nullptr;
    HBITMAP bmp=nullptr;
    HGDIOBJ old=nullptr;
    Pixel* pixels=nullptr;
    Panel(DWORD style=WS_EX_LAYERED|WS_EX_APPWINDOW){
        window=CreateWindowEx(style,
            L"STATIC",L"SkydiveVoice test",WS_POPUP,0,0,w,h,nullptr,nullptr,nullptr,nullptr);
        if(!window)throw_last_error();
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        dc=CreateCompatibleDC(nullptr);
        bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
        if(!dc||!bmp||!pixels)throw_last_error();
        old=SelectObject(dc,bmp);prepare(nullptr);present();
        if(!SetWindowPos(window,HWND_BOTTOM,0,0,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW))throw_last_error();
    }
    void prepare(const Frame* f){
        std::fill_n(pixels,w*h,Pixel{});
        if(f)for(int y=0;y<f->h;y++)std::copy_n(f->data.data()+y*f->w,f->w,pixels+(y+400)*w+500);
    }
    void present(){
        POINT pos{},src{};SIZE sz{w,h};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if(!UpdateLayeredWindow(window,nullptr,&pos,&sz,dc,&src,0,&blend,ULW_ALPHA))throw_last_error();
    }
    ~Panel(){DestroyWindow(window);SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);}
};




