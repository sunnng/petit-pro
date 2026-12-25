#pragma once
#include <array>
#include "tree.hpp"
#include "watering.hpp"
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace gm {
enum class EspKind : unsigned { Player, Npc, Collectable, Drop, Gadget, Tree, WaterBud, Fish, Count };
inline constexpr unsigned EspKindCount=static_cast<unsigned>(EspKind::Count);
inline constexpr unsigned EspAll=(1u<<EspKindCount)-1;
inline constexpr unsigned EspBit(EspKind kind) { return 1u<<static_cast<unsigned>(kind); }
struct EspResourceTraits { bool flower{},crop{},waterBud{}; };
struct EspResourceVisibility {
    EspResourceTraits traits{};
    bool harvested{},growing{};
    FlowerWaterState water;
    uint64_t checked{};
    void Classify(EspResourceTraits next) {
        if(traits.flower!=next.flower||traits.crop!=next.crop||traits.waterBud!=next.waterBud) { harvested=growing=false; water={}; checked=0; }
        traits=next;
    }
    bool Due(uint64_t now) const { return (traits.flower||traits.crop||traits.waterBud)&&(!checked||now<checked||now-checked>=250); }
    void Flower(bool known,bool value) { if(known) harvested=value; }
    void Crop(bool known,bool value) { if(known) growing=value; }
    bool Visible() const { return traits.waterBud?water.NeedsWater():!(traits.flower&&harvested)&&!(traits.crop&&growing); }
};
inline const char* EspName(EspKind kind) {
    constexpr const char* names[]={"Player","NPC","Collectable","Drop","Gadget","Tree","Unwatered bud","Fish"};
    return static_cast<unsigned>(kind)<EspKindCount?names[static_cast<unsigned>(kind)]:"Unknown";
}
struct EspSettings {
    unsigned mask{};
    float maxDistance{300.f};
    float anchorHeight{};
    bool names{true}, distances{true};
};
struct EspRect { float x{},y{},width{1},height{1}; };
struct EspMatrix { float m[16]{}; }; // Unity column-major layout: row + column*4.
inline bool EspWorldViewport(const EspMatrix& view,const EspMatrix& projection,float x,float y,float z,
    float& vx,float& vy,float& depth) {
    float world[4]={x,y,z,1}, camera[4]{}, clip[4]{};
    for(unsigned row=0;row<4;++row) for(unsigned column=0;column<4;++column) camera[row]+=view.m[row+column*4]*world[column];
    for(unsigned row=0;row<4;++row) for(unsigned column=0;column<4;++column) clip[row]+=projection.m[row+column*4]*camera[column];
    depth=-camera[2];
    if(!std::isfinite(depth)||depth<=.01f||!std::isfinite(clip[3])||clip[3]<=.000001f) return false;
    vx=clip[0]/clip[3]*.5f+.5f; vy=clip[1]/clip[3]*.5f+.5f;
    return std::isfinite(vx)&&std::isfinite(vy);
}
// The game owns the nonlinear world deformation. Apply it exactly once before
// linear camera projection; never pass the result back through an engine W2S.
template<class Position,class Transform>
bool EspCurvedViewport(const EspMatrix& view,const EspMatrix& projection,Position world,float height,
    Transform&& transform,float& vx,float& vy,float& depth) {
    world.y+=height;
    if(!std::isfinite(world.x)||!std::isfinite(world.y)||!std::isfinite(world.z)) return false;
    const auto curved=transform(world);
    return EspWorldViewport(view,projection,curved.x,curved.y,curved.z,vx,vy,depth);
}
struct EspPoint {
    EspKind kind{};
    float x{},y{},distance{}; // Normalized full-window coordinates, top-left origin.
    uint64_t guid{};
    std::string name;
    int fruitCount{-1}; // Only meaningful for Tree; -1 is unknown.
    std::string resource;
};
struct EspSnapshot {
    bool available{}, cameraReady{}, truncated{};
    uint64_t updated{};
    unsigned entityCount{}, scanned{};
    float updateHz{}, sampleMs{};
    bool fastProjection{};
    std::array<unsigned,EspKindCount> counts{};
    std::vector<EspPoint> points;
    std::string status{"ESP disabled"}, error;
};
inline bool EspEnabled(unsigned mask,EspKind kind) {
    return static_cast<unsigned>(kind)<EspKindCount&&(mask&EspBit(kind));
}
inline bool EspFresh(uint64_t now,uint64_t updated) { return updated&&now>=updated&&now-updated<=500; }
inline bool EspProject(float vx,float vy,float vz,EspRect rect,float& x,float& y) {
    if(!std::isfinite(vx)||!std::isfinite(vy)||!std::isfinite(vz)||vz<=0.01f||
       !std::isfinite(rect.x)||!std::isfinite(rect.y)||!std::isfinite(rect.width)||!std::isfinite(rect.height)||
       rect.width<=0||rect.height<=0||vx<0||vx>1||vy<0||vy>1) return false;
    x=rect.x+vx*rect.width; y=1.f-(rect.y+vy*rect.height);
    return x>=0&&x<=1&&y>=0&&y<=1;
}
class SharedEsp {
    std::mutex mutex_;
    EspSettings settings_;
    EspSnapshot snapshot_;
public:
    EspSettings Settings() { std::lock_guard<std::mutex> lock(mutex_); return settings_; }
    void Configure(EspSettings value) {
        value.mask&=EspAll;
        if(!std::isfinite(value.maxDistance)) value.maxDistance=300;
        if(value.maxDistance<25) value.maxDistance=25;
        if(value.maxDistance>1000) value.maxDistance=1000;
        if(!std::isfinite(value.anchorHeight)) value.anchorHeight=0;
        if(value.anchorHeight<-2) value.anchorHeight=-2;
        if(value.anchorHeight>3) value.anchorHeight=3;
        std::lock_guard<std::mutex> lock(mutex_); settings_=value;
    }
    EspSnapshot Read() { std::lock_guard<std::mutex> lock(mutex_); return snapshot_; }
    void Write(const EspSnapshot& value) { std::lock_guard<std::mutex> lock(mutex_); snapshot_=value; }
};
inline SharedEsp esp;
}
