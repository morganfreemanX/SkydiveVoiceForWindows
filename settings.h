#pragma once
#include "capture.h"
#include <winrt/Windows.Data.Json.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
namespace fs=std::filesystem;
namespace json=winrt::Windows::Data::Json;

struct Settings{
    std::wstring id, language=L"zh-CN";
    int rate=100, volume=80, keys=0;
    bool automatic=true;

    static fs::path file(){
        wchar_t dir[MAX_PATH]{};
        check_hresult(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,dir));
        return fs::path(dir)/L"SkydiveVoice"/L"settings.json";
    }
    static Settings read(fs::path const& path){
        if(!fs::exists(path))return {};
        if(fs::file_size(path)>65536)throw hresult_error(E_INVALIDARG);
        std::ifstream input(path,std::ios::binary);
        std::string raw((std::istreambuf_iterator<char>(input)),{});
        auto o=json::JsonObject::Parse(to_hstring(raw));
        Settings s;
        s.id=o.GetNamedString(L"voiceId",L"").c_str();
        s.language=o.GetNamedString(L"language",L"zh-CN").c_str();
        s.rate=int(std::clamp(o.GetNamedNumber(L"rate",100),60.,180.));
        s.volume=int(std::clamp(o.GetNamedNumber(L"volume",80),0.,100.));
        s.keys=int(std::clamp(o.GetNamedNumber(L"keys",0),0.,2.));
        s.automatic=o.GetNamedBoolean(L"automatic",true);
        return s;
    }
    void write(fs::path const& path)const{
        json::JsonObject o;
        o.SetNamedValue(L"voiceId",json::JsonValue::CreateStringValue(id));
        o.SetNamedValue(L"language",json::JsonValue::CreateStringValue(language));
        o.SetNamedValue(L"rate",json::JsonValue::CreateNumberValue(rate));
        o.SetNamedValue(L"volume",json::JsonValue::CreateNumberValue(volume));
        o.SetNamedValue(L"keys",json::JsonValue::CreateNumberValue(keys));
        o.SetNamedValue(L"automatic",json::JsonValue::CreateBooleanValue(automatic));
        fs::create_directories(path.parent_path());
        auto tmp=path;tmp+=L".tmp";
        std::ofstream out(tmp,std::ios::binary);
        out.exceptions(std::ios::failbit|std::ios::badbit);
        out<<to_string(o.Stringify());
        out.close();
        check_bool(MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH));
    }
};
