#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <cstdint>
#include <cstring>
#include <vector>
#include "fixed_rva_profile.hpp"
#pragma comment(lib,"bcrypt.lib")

namespace gm::fixed_rva {
inline uint32_t MethodRva(uint32_t token) {
    return token>=profile::FirstToken&&token<=profile::LastToken?profile::Methods[token-profile::FirstToken]:0;
}
inline uint32_t ApiRva(const char* name) {
    if(name) for(const auto& entry:profile::Apis) if(!strcmp(name,entry.name)) return entry.rva;
    return 0;
}
inline bool BuildMatches(uint32_t size,uint32_t timestamp) {
    return size==profile::ImageSize&&timestamp==profile::Timestamp;
}
inline bool FileMatches(HMODULE module) {
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(module,path,32768)) return false;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE algorithm{}; BCRYPT_HASH_HANDLE hash{};
    DWORD size{},written{};
    bool ok=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
    if(ok) ok=BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof(size),&written,0)>=0;
    std::vector<unsigned char> object(size),buffer(1024*1024);
    if(ok) ok=BCryptCreateHash(algorithm,&hash,object.data(),size,nullptr,0,0)>=0;
    while(ok) {
        DWORD count{};
        if(!ReadFile(file,buffer.data(),static_cast<DWORD>(buffer.size()),&count,nullptr)) { ok=false; break; }
        if(!count) break;
        ok=BCryptHashData(hash,buffer.data(),count,0)>=0;
    }
    unsigned char digest[32]{};
    if(ok) ok=BCryptFinishHash(hash,digest,sizeof(digest),0)>=0&&!memcmp(digest,profile::Sha256,sizeof(digest));
    if(hash) BCryptDestroyHash(hash);
    if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
    CloseHandle(file); return ok;
}
struct Resolver {
    uintptr_t base{};
    bool ready{};
    bool initialize(const unsigned char* module,size_t size,DWORD timestamp) {
        if(!module||size!=profile::ImageSize||!BuildMatches(static_cast<uint32_t>(size),timestamp)) {
            ready=false; base=0; return false;
        }
        // Repeated startup attempts reuse a successful file verification, but no
        // game call is made before the first successful SHA-256 comparison.
        if(ready&&base==reinterpret_cast<uintptr_t>(module)) return true;
        ready=false; base=0;
        if(!FileMatches(reinterpret_cast<HMODULE>(const_cast<unsigned char*>(module)))) return false;
        base=reinterpret_cast<uintptr_t>(module); ready=true; return true;
    }
    FARPROC find(const char* name) const {
        uint32_t rva=ready?ApiRva(name):0;
        return rva?reinterpret_cast<FARPROC>(base+rva):nullptr;
    }
    void* method(uint32_t token) const {
        uint32_t rva=ready?MethodRva(token):0;
        return rva?reinterpret_cast<void*>(base+rva):nullptr;
    }
    void* boolOutput() const { return ready?reinterpret_cast<void*>(base+profile::BoolOutput):nullptr; }
};
}
