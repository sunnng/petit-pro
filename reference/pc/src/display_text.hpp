#pragma once
#include <windows.h>
#include <string>
#pragma comment(lib,"Normaliz.lib")

namespace gm {
// Canonically equivalent names must render the same. Composing accents is
// especially important for Vietnamese text in ImGui's unshaped text renderer.
inline std::string DisplayUtf8(const wchar_t* text,int length) {
    if(!text||length<=0) return {};
    std::wstring normalized;
    int needed=NormalizeString(NormalizationC,text,length,nullptr,0);
    if(needed>0) {
        normalized.resize(static_cast<size_t>(needed));
        int written=NormalizeString(NormalizationC,text,length,normalized.data(),needed);
        if(written>0) { text=normalized.data(); length=written; }
    }
    int bytes=WideCharToMultiByte(CP_UTF8,0,text,length,nullptr,0,nullptr,nullptr);
    if(bytes<=0) return {};
    std::string result(static_cast<size_t>(bytes),'\0');
    if(WideCharToMultiByte(CP_UTF8,0,text,length,result.data(),bytes,nullptr,nullptr)!=bytes) return {};
    return result;
}
}
