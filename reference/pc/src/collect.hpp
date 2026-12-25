#pragma once
#include <algorithm>
#include <atomic>
#include "tree.hpp"
#include "watering.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace gm {
// Input presence only; no key values or text are retained.
inline std::atomic<uint64_t> collectionManualInputEpoch{0};
enum class CollectKind : unsigned { Flower, Crop, Dew, Material, Tree, Beach, Insect, Fish, Water, None };
constexpr unsigned CollectKindCount=9, CollectNearKindCount=5, CollectAll=(1u<<CollectKindCount)-1;
constexpr unsigned CollectDefaults=(1u<<unsigned(CollectKind::Tree))-1;
inline CollectKind CollectActionKind(uint32_t tag,const std::array<uint32_t,6>& ids) {
    constexpr CollectKind kinds[]={CollectKind::Flower,CollectKind::Crop,CollectKind::Crop,CollectKind::Dew,CollectKind::Material,CollectKind::Tree};
    if(tag) for(size_t i=0;i<ids.size();++i) if(tag==ids[i]) return kinds[i];
    return CollectKind::None;
}
inline constexpr CollectKind CollectActionAt(unsigned i) {
    constexpr CollectKind kinds[]={CollectKind::Flower,CollectKind::Crop,CollectKind::Crop,CollectKind::Dew,CollectKind::Material,CollectKind::Tree};
    return i<6?kinds[i]:CollectKind::None;
}
inline const char* CollectName(CollectKind k) {
    constexpr const char* names[]={"Flowers","Crops","Dew","Materials / dropped items","Chop trees / mine ore (axe)","Beach creatures (pliers)","Insects (net)","Fish (held rod, experimental)","Water flower buds","Excluded"};
    return names[std::min(unsigned(k),CollectKindCount)];
}
inline constexpr float NearbyAutomationMaxRadius=60.f;
inline constexpr float AreaAutomationMaxRadius=200.f;
struct CollectSettings { bool enabled{}; float radius{5}; unsigned intervalMs{750}, mask{CollectDefaults}; };
struct CollectFacts {
    bool valid{}, active{}, player{}, npc{}, blacklisted{}, furniture{}, specialItem{};
    bool flower{}, crop{}, immatureCrop{}, naturalMaterial{}, drop{}, fruit{}, farmingBlacklist{};
    bool tree{}, shakeAllowed{}; int fruitCount{-1};
    int dropCount{-1}; // remaining chops reported by Trees.GetDropCount (3 fresh, 0 done)
    bool canMine{}; // entity exposes the axe "mine" interaction (ore / rocky outcrop)
    bool flowerStateKnown{}, flowerHarvested{};
    FlowerWaterState water;
    bool beach{}, insect{}, fish{}, creatureCatchable{};
    bool clientOnly{}; // Client-created display/rack model, never a world collectable.
};
// QuickFarming's private blacklist is not a universal pickup prohibition.
// Override it only for a typed loose fruit with an exact normal pickup slot.
inline bool FruitPickupOverride(const CollectFacts& f,unsigned slots) {
    return f.valid&&f.active&&f.fruit&&(slots&(1u<<4))&&!f.player&&!f.npc&&!f.furniture&&!f.specialItem&&
        !f.tree&&!f.flower&&!f.crop&&!f.beach&&!f.insect&&!f.fish;
}
inline bool CollectCropIdentity(bool cropTag,bool flower,unsigned slots) {
    // A flower plant can expose both pickflower and harvest (observed 0x3).
    // The harvest slot alone is not evidence that a known flower is a crop.
    return cropTag||(!flower&&(slots&6u));
}
// Action must already match an EXACT whitelisted tag ID, never a prefix/parent.
inline bool CollectAllowed(CollectKind action,const CollectFacts& f,unsigned mask) {
    if(unsigned(action)>=CollectKindCount||!(mask&(1u<<unsigned(action)))||!f.valid||!f.active||
       f.player||f.npc||f.blacklisted||f.furniture||f.specialItem||f.clientOnly) return false;
    switch(action) {
    case CollectKind::Flower: return f.flower;
    case CollectKind::Crop: return f.crop&&!f.immatureCrop;
    case CollectKind::Dew: return true; // Dedicated pick_dew action, not generic pickup.
    case CollectKind::Material: return !f.canMine&&(f.naturalMaterial||f.drop);
    // Chopping replaces shaking: any tree with chops left is worth an axe hit, and
    // the drop count is what tells us whether it can still be chopped.
    // dropCount<0 means the read failed: still try, the game rejects harmlessly.
    case CollectKind::Tree: return f.tree&&f.dropCount!=0;
    default: return false;
    }
}
inline int CollectSelect(const CollectFacts& facts,unsigned slots,unsigned categories) {
    for(unsigned i=0;i<6;++i) if((slots&(1u<<i))&&CollectAllowed(CollectActionAt(i),facts,categories)) return int(i);
    return -1;
}
enum class CollectSkip : unsigned { Invalid, Excluded, NoResource, Disabled, NoAction, Range, Reach, Slot, EmptyTree, ReadError, Count };
inline const char* CollectSkipName(CollectSkip reason) {
    constexpr const char* names[]={"Invalid entity","Excluded type / blacklist","Unrecognized resource type","Category disabled",
        "No allowed interaction slot","Outside radius","Game reach / condition rejected","No usable slot","No fruit / no shake permission","Read error"};
    return unsigned(reason)<unsigned(CollectSkip::Count)?names[unsigned(reason)]:"Eligible";
}
enum class CollectObservation { Pending, WorldChanged, Unconfirmed, Interrupted };
inline CollectObservation ObserveCollection(bool sameContext,bool readOk,bool targetActive,uint32_t beforeConfig,uint32_t afterConfig,
    bool tree,int beforeFruit,int afterFruit,uint64_t elapsed,bool manualInput=false) {
    if(!sameContext) return CollectObservation::Unconfirmed;
    if(manualInput) return CollectObservation::Interrupted;
    if(readOk&&(!targetActive||(beforeConfig&&afterConfig&&beforeConfig!=afterConfig)||(tree&&beforeFruit>0&&afterFruit>=0&&afterFruit<beforeFruit)))
        return CollectObservation::WorldChanged;
    return elapsed>=5000?CollectObservation::Unconfirmed:CollectObservation::Pending;
}
template<class Press,class Shake> bool DispatchCollection(CollectKind kind,Press press,Shake shake) {
    if(unsigned(kind)>=CollectKindCount) return false;
    if(kind==CollectKind::Tree) shake(); else press();
    return true;
}
// A full button press creates the game's interaction context. Release on a
// later heartbeat so an ability can subscribe to phase events first.
class CollectPressSequence {
    bool active_{}; uint64_t started_{};
public:
    bool Active() const { return active_; }
    void Begin(uint64_t now) { active_=true; started_=now; }
    void Clear() { active_=false; }
    bool Due(uint64_t now,bool force) const { return active_&&(force||now<started_||now-started_>=50); }
    template<class Release> bool Finish(uint64_t now,bool force,Release release) {
        if(!Due(now,force)) return false;
        // Do not replay after a partially dispatched/throwing release.
        active_=false; release(); return true;
    }
};
inline bool CollectInRange(float distance,float radius) {
    return std::isfinite(distance)&&std::isfinite(radius)&&radius>=1&&radius<=NearbyAutomationMaxRadius&&distance>=0&&distance<=radius;
}
inline bool FarPickupAllowed(const CollectFacts& f,unsigned slots) {
    return (f.drop||(slots&(1u<<4)))&&!f.tree&&!f.canMine&&!f.flower&&!f.crop&&!f.beach&&!f.insect&&!f.fish&&
        CollectAllowed(CollectKind::Material,f,CollectAll);
}
inline unsigned RangePickupPriority(CollectKind kind,bool drop) {
    return kind==CollectKind::Material&&drop?0:kind==CollectKind::Tree?2:1;
}
constexpr unsigned FarMaterialMask=1u<<unsigned(CollectKind::Material), FarTreeMask=1u<<unsigned(CollectKind::Tree),
    FarFlowerMask=1u<<unsigned(CollectKind::Flower), FarBeachMask=1u<<unsigned(CollectKind::Beach),
    FarInsectMask=1u<<unsigned(CollectKind::Insect), FarFishMask=1u<<unsigned(CollectKind::Fish),
    FarCreatureMask=FarBeachMask|FarInsectMask|FarFishMask;
inline bool IsCreatureCollection(CollectKind kind) { return kind==CollectKind::Beach||kind==CollectKind::Insect||kind==CollectKind::Fish; }
constexpr unsigned FarWaterMask=1u<<unsigned(CollectKind::Water);
inline bool WaterFlowerIdentity(const CollectFacts& f) {
    // QuickFarming's harvest blacklist also contains unharvestable buds. The
    // native water-benefit query, not harvest eligibility, governs watering.
    return f.valid&&f.active&&f.flower&&!f.tree&&!f.crop&&!f.drop&&!f.player&&!f.npc&&
        !f.furniture&&!f.specialItem&&!f.clientOnly&&(!f.blacklisted||f.farmingBlacklist);
}
inline bool WaterFlowerAllowed(const CollectFacts& f,unsigned mask) {
    return (mask&FarWaterMask)&&WaterFlowerIdentity(f)&&f.water.CanWater();
}
struct CreatureToolIdentity {
    uint64_t entity{},make{}; uint32_t serial{};
    bool Same(const CreatureToolIdentity& other) const {
        return entity&&make&&entity==other.entity&&make==other.make&&serial==other.serial;
    }
};
struct CreatureCatchArgs {
    uint64_t picker{},toolMake{},target{}; uint32_t operation{},index{}; bool enabled{true},npc{};
};
// RealGetFish request call at RVA A1D470A..A1D472B: operation=1, index=0,
// bool=false, isNpc(player). This is distinct from generic Attack_Collect.
inline CreatureCatchArgs MakeRangeFishArgs(uint64_t picker,uint64_t target,uint64_t toolMake) {
    CreatureCatchArgs a; a.picker=picker; a.target=target; a.toolMake=toolMake;
    a.operation=1; a.enabled=false; return a;
}
inline CollectKind FarCreatureKind(const CollectFacts& f,unsigned slots,unsigned mask) {
    if(!f.valid||!f.active||f.player||f.npc||f.blacklisted||f.furniture||f.specialItem||
        f.tree||f.flower||f.crop||f.drop||!f.creatureCatchable||
        unsigned(f.beach)+unsigned(f.insect)+unsigned(f.fish)!=1) return CollectKind::None;
    // Beach catchability is provided by the game's dedicated entity query.
    // Unlike the net route, a normal interaction slot is not required.
    if(f.beach&&(mask&FarBeachMask)) return CollectKind::Beach;
    if(f.insect&&(mask&FarInsectMask)&&(slots&(1u<<7))) return CollectKind::Insect;
    if(f.fish&&(mask&FarFishMask)) return CollectKind::Fish;
    return CollectKind::None;
}
// Native SendPickSubEntityReqTaskNode's task uses operation 12, tool=0,
// index=0, bool=true, isNpc(picker). Do not infer enum values from dump order.
struct FlowerPickArgs { uint64_t picker{}, tool{}, target{}; uint32_t operation{12}, index{}; bool enabled{true}, npc{}; };
inline FlowerPickArgs MakeFlowerPickArgs(uint64_t picker,uint64_t target) { FlowerPickArgs a; a.picker=picker; a.target=target; return a; }
template<class Pickup,class Flower,class Axe,class Press>
bool DispatchFarCollection(CollectKind kind,Pickup pickup,Flower flower,Axe axe,Press press) {
    switch(kind) {
    case CollectKind::Material: pickup(); return true;
    case CollectKind::Flower: flower(); return true;
    case CollectKind::Tree: axe(); return true;
    case CollectKind::Crop: case CollectKind::Dew: press(); return true;
    default: return false;
    }
}
// Bits 6/7 belong to pliers/net. Keep axe slots distinct from creature slots.
constexpr unsigned CollectCutSlot=1u<<8, CollectMineSlot=1u<<9;
inline unsigned CollectSlotBit(unsigned action) { return 1u<<(action<6?action:action+2); }
inline bool CollectInspectAction(bool tree,unsigned action) {
    return tree?(action==5||action==6):action!=5&&action!=6;
}
inline bool FarAxeAllowed(const CollectFacts& f,unsigned mask) {
    return (mask&FarTreeMask)&&f.valid&&f.active&&!f.player&&!f.npc&&!f.blacklisted&&!f.furniture&&
        !f.specialItem&&!f.clientOnly&&!f.flower&&!f.crop&&!f.drop&&!f.fruit&&!f.beach&&!f.insect&&!f.fish&&
        (f.tree?!f.canMine&&f.dropCount!=0:f.canMine);
}
inline bool AxeDropsChanged(int before,int after) { return before>0&&after>=0&&after<before; }
inline bool AxeReachReady(float distance,bool gameAllows) {
    return gameAllows&&std::isfinite(distance)&&distance>=0&&distance<=3.f;
}
struct AxeInteractionSlot { int id{-1}; float score{}; };
inline bool AxeFacingRotation(float dx,float dz,std::array<float,4>& rotation) {
    float length2=dx*dx+dz*dz;
    if(!std::isfinite(length2)||length2<0.000001f) return false;
    float halfYaw=std::atan2(dx,dz)*0.5f;
    rotation={0,std::sin(halfYaw),0,std::cos(halfYaw)}; return true;
}
inline bool AxeFacingAligned(float dx,float dz,float fx,float fz) {
    float target2=dx*dx+dz*dz,forward2=fx*fx+fz*fz;
    if(!std::isfinite(target2)||!std::isfinite(forward2)||target2<0.000001f||forward2<0.000001f) return false;
    float dot=(dx/std::sqrt(target2))*(fx/std::sqrt(forward2))+(dz/std::sqrt(target2))*(fz/std::sqrt(forward2));
    return dot>=0.98480775f; // Within ten degrees; verify the actual entity facing.
}
// An interaction anchor may be the node's center, not a place for the avatar.
// These are bounded proposals only; native interaction and collision checks
// must accept a proposal before it can become a destination.
inline std::vector<std::array<float,2>> AxeStandOffsets(float dx,float dz,float nativeRadius) {
    if(!std::isfinite(dx)||!std::isfinite(dz)) return {};
    float angle=(dx==0&&dz==0)?0.f:std::atan2(dz,dx);
    std::vector<float> radii;
    if(std::isfinite(nativeRadius)&&nativeRadius>=0.75f&&nativeRadius<=2.5f) radii.push_back(nativeRadius);
    for(float r:{1.25f,1.75f,2.25f})
        if(std::none_of(radii.begin(),radii.end(),[&](float old){return std::abs(old-r)<0.05f;})) radii.push_back(r);
    std::vector<std::array<float,2>> offsets;
    for(float r:radii) for(int step:{0,1,-1,2,-2,3,-3,4}) {
        float a=angle+step*0.7853981634f;
        offsets.push_back({r*std::cos(a),r*std::sin(a)});
    }
    return offsets;
}
enum class AxePositionResult { Ready, Waiting, Rejected };
// Planning slots may exist when the current position has no usable slot.
// A move can only return Waiting; dispatch requires a fresh current-position check.
template<class Search,class Place>
AxePositionResult ResolveAxeApproach(bool reachable,bool alreadyPlaced,Search search,Place place) {
    if(reachable) return AxePositionResult::Ready;
    if(alreadyPlaced) return AxePositionResult::Rejected;
    std::vector<AxeInteractionSlot> slots;
    if(!search(slots)) return AxePositionResult::Rejected;
    slots.erase(std::remove_if(slots.begin(),slots.end(),[](const auto& s) {
        return s.id<0||!std::isfinite(s.score);
    }),slots.end());
    std::stable_sort(slots.begin(),slots.end(),[](const auto& a,const auto& b) { return a.score<b.score; });
    for(size_t i=0;i<std::min(slots.size(),size_t(16));++i)
        if(place(slots[i].id)) return AxePositionResult::Waiting;
    return AxePositionResult::Rejected;
}
inline uint64_t AxeActionInterval(unsigned interval) { return std::max(interval,600u); }
struct AxeRequestIdentity {
    uint64_t player{},target{}; uint32_t playerSerial{},targetSerial{}; bool mine{};
    bool Same(const AxeRequestIdentity& other) const {
        return player&&target&&player==other.player&&target==other.target&&playerSerial==other.playerSerial&&
            targetSerial==other.targetSerial&&mine==other.mine;
    }
};
struct AxeRequestResult { AxeRequestIdentity id; int code{}; bool replied{}; };
// Only one axe request may be in flight, so a delayed success cannot trigger a
// second strike or be confused with the unrelated shake callback.
class RangeAxePipeline {
    std::mutex mutex_; AxeRequestResult pending_{}; uint64_t issued_{},pauseUntil_{}; unsigned failures_{};
public:
    bool Ready(uint64_t now) { std::lock_guard<std::mutex> lock(mutex_); return !pending_.id.target&&now>=pauseUntil_; }
    bool Active() { std::lock_guard<std::mutex> lock(mutex_); return pending_.id.target!=0; }
    bool Begin(AxeRequestIdentity id,uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!id.player||!id.target||pending_.id.target||now<pauseUntil_) return false;
        pending_={id,0,false}; issued_=now; return true;
    }
    bool Reply(AxeRequestIdentity id,int code,uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!pending_.id.Same(id)||pending_.replied||now<issued_||now-issued_>=2000) return false;
        pending_.code=code; pending_.replied=true; return true;
    }
    AxeRequestResult Take(uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!pending_.id.target||(!pending_.replied&&now>=issued_&&now-issued_<2000)) return {};
        auto result=pending_; pending_={};
        if(result.replied&&result.code==0) failures_=0;
        else if(++failures_>=3) { pauseUntil_=now+30000; failures_=0; }
        else pauseUntil_=now+1000;
        return result;
    }
    void Clear() { std::lock_guard<std::mutex> lock(mutex_); pending_={}; issued_=pauseUntil_=0; failures_=0; }
};
inline uint64_t AxeTargetCooldown(const AxeRequestResult& result) {
    return result.replied?(result.code==0?200:30000):10000;
}
inline RangeAxePipeline rangeAxePipeline;
inline CollectKind FarPickupKind(const CollectFacts& f,unsigned slots,unsigned mask,bool dropsOnly=false) {
    if(!dropsOnly&&WaterFlowerAllowed(f,mask)) return CollectKind::Water;
    if(f.beach||f.insect||f.fish) return dropsOnly?CollectKind::None:FarCreatureKind(f,slots,mask);
    // Axe helpers take the target directly. Ore never falls through to pickup,
    // including when only the material category is enabled.
    if(f.tree||f.canMine) return !dropsOnly&&FarAxeAllowed(f,mask)?CollectKind::Tree:CollectKind::None;
    if(!dropsOnly&&!f.tree&&!f.crop&&f.flowerStateKnown&&!f.flowerHarvested&&
        CollectAllowed(CollectKind::Flower,f,mask)) return CollectKind::Flower;
    // Crops and dew are harvested through the game's own interaction (button),
    // not a network request. Require the exact harvest / pick_dew slot.
    if(!dropsOnly&&!f.tree&&!f.flower&&CollectAllowed(CollectKind::Crop,f,mask)&&(slots&6u)) return CollectKind::Crop;
    if(!dropsOnly&&!f.tree&&!f.flower&&!f.crop&&CollectAllowed(CollectKind::Dew,f,mask)&&(slots&(1u<<3))) return CollectKind::Dew;
    if((mask&FarMaterialMask)&&(!dropsOnly||f.drop)&&FarPickupAllowed(f,slots)) return CollectKind::Material;
    return CollectKind::None;
}
inline bool FarPickupInRange(float distance,float radius) {
    return std::isfinite(distance)&&std::isfinite(radius)&&radius>=1&&radius<=AreaAutomationMaxRadius&&distance>=0&&distance<=radius;
}
// Shared across repeated scans. Reserve BEFORE calling into the game, including
// failed/partial calls, so unresolved targets cannot monopolize every scan.
class RangePickupCooldown {
    struct Entry { uint32_t serial; uint64_t at,until; float distance; bool approach; };
    std::unordered_map<uint64_t,Entry> entries_;
public:
    bool Ready(uint64_t guid,uint32_t serial,uint64_t now,float distance=NAN) const {
        auto it=entries_.find(guid);
        if(!guid) return false;
        if(it==entries_.end()||it->second.serial!=serial) return true;
        const auto& e=it->second;
        return now>=e.until||(e.approach&&now>=e.at+500&&std::isfinite(distance)&&distance>=0&&
            e.distance-distance>=std::max(1.f,e.distance*.25f));
    }
    bool Attempted(uint64_t guid,uint32_t serial) const {
        auto it=entries_.find(guid); return it!=entries_.end()&&it->second.serial==serial;
    }
    void Reserve(uint64_t guid,uint32_t serial,uint64_t now,uint64_t delay=2000,float distance=NAN,bool approach=false) {
        for(auto it=entries_.begin();it!=entries_.end();) {
            if(now>=it->second.until&&now>=it->second.at+60000) it=entries_.erase(it); else ++it;
        }
        entries_[guid]={serial,now,now+delay,distance,approach&&std::isfinite(distance)&&distance>=0};
    }
    void Clear() { entries_.clear(); }
};
inline bool RangePickupRefresh(bool settingsChanged,bool scanning,uint64_t sinceScan) {
    return settingsChanged||(!scanning&&sinceScan>=250);
}
inline uint64_t RangeObservationTime(CollectKind kind) { return kind==CollectKind::Tree||kind==CollectKind::Water?5000:1500; }
inline unsigned RangeDispatchLimit(unsigned interval) { return interval==0?4:1; }
inline bool RangeDropInteraction(bool drop,bool readOk,bool reachable,int slot) {
    return drop&&readOk&&reachable&&slot>=0;
}
inline bool RangeQueueBefore(bool retryA,unsigned priorityA,float distanceA,bool retryB,unsigned priorityB,float distanceB) {
    // Unattempted targets cannot be starved by repeatedly unresolved targets.
    if(retryA!=retryB) return !retryA;
    return priorityA==priorityB?distanceA<distanceB:priorityA<priorityB;
}
struct RangeQueueRank { bool drop{},focus{},retry{}; unsigned priority{}; float distance{}; };
inline bool RangeWorkBefore(RangeQueueRank a,RangeQueueRank b) {
    if(a.drop!=b.drop) return a.drop; // Free space for the next wood/ore drop first.
    if(a.focus!=b.focus) return a.focus;
    return RangeQueueBefore(a.retry,a.priority,a.distance,b.retry,b.priority,b.distance);
}
inline std::atomic<bool> farPickupEnabled{false}, farPickupActive{false};
inline bool ShakeReplyNeedsBackoff(int code) { return code!=0&&code!=169; }
struct ShakeOutcome { uint64_t guid{}; uint32_t serial{}; int code{}; bool replied{}; };
class RangeShakePipeline {
    std::mutex mutex_; ShakeOutcome pending_{}; uint64_t issued_{},next_{};
public:
    bool Ready(uint64_t now) { std::lock_guard<std::mutex> lock(mutex_); return !pending_.guid&&now>=next_; }
    bool Begin(uint64_t guid,uint32_t serial,uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!guid||pending_.guid||now<next_) return false;
        pending_={guid,serial,0,false}; issued_=now; return true;
    }
    bool Reply(uint64_t guid,int code,uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!guid||guid!=pending_.guid||pending_.replied||now<issued_||now-issued_>=3000) return false;
        pending_.code=code; pending_.replied=true; return true;
    }
    ShakeOutcome Take(uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!pending_.guid||(!pending_.replied&&now>=issued_&&now-issued_<1500)) return {};
        auto result=pending_; pending_={}; next_=now+150; return result;
    }
    void Clear() { std::lock_guard<std::mutex> lock(mutex_); pending_={}; issued_=next_=0; }
};
inline RangeShakePipeline rangeShakePipeline;
inline std::atomic<int> rangeShakeLastReply{0};
inline std::atomic<unsigned> rangeShakeReplyCount{0};
inline std::atomic<int> rangeBeachLastReply{0};
inline std::atomic<unsigned> rangeBeachReplyCount{0};
inline std::atomic<float> farPickupRadius{30.f};
inline std::atomic<unsigned> farPickupMask{FarMaterialMask|FarTreeMask|FarFlowerMask};
struct FarPickupSnapshot {
    bool available{},creatureAvailable{}; unsigned scanned{}, total{}, processed{}, calls{}, changed{}, unconfirmed{}, skipped{};
    unsigned chopCalls{}, mineCalls{}, axeAccepted{}, axeRejected{}, axeTimeouts{}, flowerCalls{}, dropCalls{}, emptyTrees{}, emptyFlowers{}, excluded{}, unsupported{}, noSlot{}, readErrors{};
    unsigned queued{}, observing{};
    unsigned beachCalls{}, insectCalls{}, fishCalls{}, creatureBlocked{};
    unsigned beachSeen{},beachReady{},beachNoSlot{},beachNotCatchable{},beachToolBlocked{};
    unsigned dropInteractionCalls{};
    std::string status{"Automatic range collection disabled"}, error;
};
class SharedFarPickup {
    std::mutex mutex_; FarPickupSnapshot value_;
public:
    FarPickupSnapshot Read() { std::lock_guard<std::mutex> lock(mutex_); return value_; }
    void Write(const FarPickupSnapshot& value) { std::lock_guard<std::mutex> lock(mutex_); value_=value; }
};
inline SharedFarPickup farPickup;
struct CollectSnapshot {
    bool available{}; unsigned sceneCount{}, candidates{}, attempted{}, dispatched{}, rejected{};
    float targetDistance{};
    unsigned observedChanges{}, unconfirmed{}, interrupted{}, shakeCalls{};
    unsigned examined{}, inRange{}; std::array<unsigned,unsigned(CollectSkip::Count)> skipped{};
    std::string lastFilter;
    std::string status{"Auto collect disabled"}, target, error;
};
class SharedCollect {
    std::mutex mutex_; CollectSettings settings_; CollectSnapshot snapshot_;
public:
    CollectSettings Settings() { std::lock_guard<std::mutex> l(mutex_); return settings_; }
    void Configure(CollectSettings s) {
        s.radius=std::isfinite(s.radius)?std::clamp(s.radius,1.f,NearbyAutomationMaxRadius):5.f;
        s.intervalMs=std::min(s.intervalMs,3000u); s.mask&=CollectAll;
        std::lock_guard<std::mutex> l(mutex_); settings_=s;
    }
    CollectSnapshot Read() { std::lock_guard<std::mutex> l(mutex_); return snapshot_; }
    void Write(const CollectSnapshot& s) { std::lock_guard<std::mutex> l(mutex_); snapshot_=s; }
};
inline SharedCollect collection;

// Native identities only: an old GUID/serial must not act on a replacement entity.
class CollectCooldown {
    struct Entry { uint32_t serial; uint64_t until; };
    std::unordered_map<uint64_t,Entry> entries_;
    uint64_t next_{};
public:
    bool Ready(uint64_t guid,uint32_t serial,uint64_t now) const {
        auto it=entries_.find(guid);
        return guid&&now>=next_&&(it==entries_.end()||it->second.serial!=serial||now>=it->second.until);
    }
    void Attempt(uint64_t guid,uint32_t serial,uint64_t now,unsigned interval,bool accepted) {
        for(auto it=entries_.begin();it!=entries_.end();) {
            if(now>=it->second.until) it=entries_.erase(it); else ++it;
        }
        next_=now+std::min(interval,3000u);
        entries_[guid]={serial,now+(accepted?5000u:3000u)};
    }
    void Defer(uint64_t guid,uint32_t serial,uint64_t now) {
        // An unreachable nearest target must not starve other resources.
        entries_[guid]={serial,now+1000};
        for(auto it=entries_.begin();it!=entries_.end();) {
            if(now>=it->second.until) it=entries_.erase(it); else ++it;
        }
    }
    void Clear() { entries_.clear(); next_=0; }
};
}
