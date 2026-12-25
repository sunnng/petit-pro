#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include "../vendor/minhook/src/hde/hde64.h"
namespace gm { namespace dynamic_binding {
template<class T> struct Unique {
    T value{}; bool ambiguous{};
    void Add(T candidate) { if(value&&value!=candidate) ambiguous=true; else value=candidate; }
    T Get() const { return ambiguous?T{}:value; }
};
struct Instruction { size_t offset{},size{}; unsigned char opcode{}; };
inline bool Decode(const unsigned char* code,size_t size,std::vector<Instruction>& out) {
    out.clear(); if(!code||!size||size>65536) return false;
    for(size_t pos=0;pos<size;) {
        // HDE can inspect up to 15 bytes; pad the final instruction locally.
        unsigned char scratch[32]{}; size_t remain=size-pos;
        memcpy(scratch,code+pos,remain<15?remain:15);
        hde64s d{}; hde64_disasm(scratch,&d);
        if(!d.len||(d.flags&F_ERROR)||d.len>remain) return false;
        out.push_back({pos,d.len,d.opcode}); pos+=d.len;
    }
    return true;
}
inline uintptr_t Relative(const unsigned char* code,uintptr_t address,const Instruction& i) {
    if(i.size!=5||(i.opcode!=0xe8&&i.opcode!=0xe9)) return 0;
    int32_t displacement{}; memcpy(&displacement,code+i.offset+1,4);
    return static_cast<uintptr_t>(static_cast<int64_t>(address+i.offset+5)+displacement);
}
// Decode the runtime's actual MethodInfo -> native argument load, instead of
// assuming that the first pointer is executable game code (it is the invoker).
inline bool MethodPointerOffset(const unsigned char* code,size_t size,size_t& offset) {
    offset=0; std::vector<Instruction> ins; if(!Decode(code,size,ins)) return false;
    const unsigned char saved[]={0x49,0x89,0xce,0x4c,0x8b,0x21};
    const unsigned char dispatch[]={0x4c,0x89,0xf2,0x49,0x89,0xd8,0x49,0x89,0xf9,0x41,0xff,0xd4};
    bool anchor=false; Unique<size_t> selected; unsigned matches{};
    for(auto i:ins) {
        if(i.offset+sizeof(saved)<=size&&!memcmp(code+i.offset,saved,sizeof(saved))) anchor=true;
        if(i.size!=4||memcmp(code+i.offset,"\x49\x8b\x4e",3)) continue;
        size_t candidate=code[i.offset+3]; if(!candidate||candidate>120||candidate%sizeof(void*)) continue;
        for(auto j:ins) {
            if(j.offset<=i.offset||j.offset>i.offset+32||j.offset+sizeof(dispatch)>size) continue;
            if(!memcmp(code+j.offset,dispatch,sizeof(dispatch))) { selected.Add(candidate); ++matches; break; }
        }
    }
    if(!anchor||matches<2||!selected.Get()) return false;
    offset=selected.Get(); return true;
}
// Locate the bool-output helper through a verified getter call and argument
// flow in the actual node. Relative targets and metadata field offsets may move.
inline uintptr_t BoolOutputTarget(const unsigned char* code,size_t size,uintptr_t address,uintptr_t getter,size_t fieldOffset) {
    std::vector<Instruction> ins; if(!Decode(code,size,ins)) return 0;
    Unique<uintptr_t> found;
    for(size_t n=0;n+5<ins.size();++n) {
        auto call=ins[n]; if(call.opcode!=0xe8||Relative(code,address,call)!=getter) continue;
        auto load=ins[n+1]; const auto* p=code+load.offset; size_t displacement{};
        if(load.size==4&&!memcmp(p,"\x48\x8b\x56",3)) displacement=p[3];
        else if(load.size==7&&!memcmp(p,"\x48\x8b\x96",3)) { uint32_t d{}; memcpy(&d,p+3,4); displacement=d; }
        else continue;
        if(displacement!=fieldOffset||ins[n+2].size!=3||ins[n+3].size!=3||
           memcmp(code+ins[n+2].offset,"\x48\x89\xf1",3)||memcmp(code+ins[n+3].offset,"\x41\x89\xc0",3)) continue;
        // Only a stack adjustment and pops may separate arguments from tailcall.
        for(size_t k=n+4;k<ins.size()&&k<n+10;++k) {
            auto i=ins[k]; const auto* b=code+i.offset;
            if(i.opcode==0xe9) { found.Add(Relative(code,address,i)); break; }
            if(i.size==1&&b[0]>=0x58&&b[0]<=0x5f) continue;
            if(i.size==4&&!memcmp(b,"\x48\x83\xc4",3)) continue;
            break;
        }
    }
    return found.Get();
}
}}
