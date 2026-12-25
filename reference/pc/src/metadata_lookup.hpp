#pragma once
#include <cstring>
#include <cstdint>
#include <initializer_list>
namespace gm::metadata {
inline bool Same(const char* a,const char* b) { return a&&b&&!std::strcmp(a,b); }
// Optional features must fail closed without throwing from a manually mapped DLL.
template<class Api> void* Class(Api& api,void* image,const char* ns,const char* name,const char* anchor=nullptr) {
    if(!image) return nullptr;
    void* selected=nullptr;
    for(size_t i=0;i<api.classCount(image);++i) {
        auto c=api.classAt(image,i);
        if(!c||!Same(api.className(c),name)||!Same(api.classNamespace(c),ns)) continue;
        if(anchor) {
            bool found=false; void* it=nullptr;
            while(auto m=api.methods(c,&it)) if(Same(api.methodName(m),anchor)) { found=true; break; }
            if(!found) continue;
        }
        if(selected&&selected!=c) return nullptr;
        selected=c;
    }
    return selected;
}
template<class Api> bool Signature(Api& api,void* m,bool isStatic,const char* result,std::initializer_list<const char*> args) {
    uint32_t impl{};
    if(!m||api.generic(m)||api.paramCount(m)!=args.size()||
        bool(api.methodFlags(m,&impl)&0x10)!=isStatic||!Same(api.typeName(api.returnType(m)),result)) return false;
    unsigned i{};
    for(auto type:args) if(!Same(api.typeName(api.param(m,i++)),type)) return false;
    return true;
}
template<class Api> void* Method(Api& api,void* c,const char* name,bool isStatic,const char* result,std::initializer_list<const char*> args) {
    if(!c) return nullptr;
    void* it=nullptr; void* selected=nullptr;
    while(auto m=api.methods(c,&it)) if(Same(api.methodName(m),name)&&Signature(api,m,isStatic,result,args)) {
        if(selected&&selected!=m) return nullptr;
        selected=m;
    }
    return selected;
}
template<class Api> void* Property(Api& api,void* c,const char* name,const char* result,std::initializer_list<const char*> args={}) {
    if(!c) return nullptr;
    void* it=nullptr; void* selected=nullptr;
    while(auto p=api.properties(c,&it)) {
        auto m=api.getter(p);
        if(!Same(api.propertyName(p),name)||!Signature(api,m,false,result,args)) continue;
        if(selected&&selected!=m) return nullptr;
        selected=m;
    }
    return selected;
}
template<class Api> size_t InstanceOffset(Api& api,void* c,const char* name,const char* type,size_t width) {
    if(!c) return 0;
    void* it=nullptr; size_t selected{},size=api.instanceSize(c);
    while(auto f=api.fields(c,&it)) if(Same(api.fieldName(f),name)) {
        auto offset=api.fieldOffset(f);
        if(selected||!Same(api.typeName(api.fieldType(f)),type)||offset<2*sizeof(void*)||offset>size||width>size-offset) return 0;
        selected=offset;
    }
    return selected;
}
}
