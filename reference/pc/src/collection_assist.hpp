#pragma once
#include "collect.hpp"
namespace gm {
inline std::atomic<bool> autoCollectTools{false},autoEatFood{false};
struct CollectionAssistSnapshot {
    bool toolAvailable{},eatAvailable{},staminaKnown{};
    uint32_t stamina{},foodSlot{},foodConfig{},foodCount{}; uint64_t observed{},pauseUntil{};
    unsigned toolCalls{},eatCalls{},eatAttempts{}; uint64_t eatRetryAt{};
    std::string toolStatus{"Automatic tools disabled"},eatStatus{"Automatic food disabled"};
};
class SharedCollectionAssist {
    std::mutex mutex_; CollectionAssistSnapshot value_;
public:
    CollectionAssistSnapshot Read() { std::lock_guard<std::mutex> lock(mutex_); return value_; }
    void Write(const CollectionAssistSnapshot& value) { std::lock_guard<std::mutex> lock(mutex_); value_=value; }
};
inline SharedCollectionAssist collectionAssist;
// A normal EatFood call is not proof of consumption. Observe stamina recovery
// before retrying; no calls on unknown readings or busy UI.
class AutoEatCycle {
    unsigned attempts_{}; uint64_t positiveSince_{},retryAt_{};
public:
    unsigned Attempts() const { return attempts_; }
    uint64_t RetryAt() const { return retryAt_; }
    bool Exhausted() const { return attempts_>=3; }
    bool Ready(uint64_t now) const { return !Exhausted()&&now>=retryAt_; }
    bool Step(uint64_t now,bool known,uint32_t stamina,bool allowed) {
        if(!known) { positiveSince_=0; return false; }
        if(stamina) {
            if(!positiveSince_) positiveSince_=now;
            if(now>=positiveSince_&&now-positiveSince_>=500) { attempts_=0; retryAt_=0; }
            return false;
        }
        positiveSince_=0;
        if(!allowed||Exhausted()||now<retryAt_) return false;
        ++attempts_; retryAt_=now+4000; return true;
    }
};
struct AssistFoodItem {
    uint64_t guid{},make{}; uint32_t config{},count{};
};
inline bool FoodMatchesSlot(uint64_t slotGuid,const AssistFoodItem& item) {
    return slotGuid&&slotGuid==item.guid&&item.make&&item.config&&item.count;
}
inline CollectKind CreatureToolCandidate(const CollectFacts& f,unsigned mask) {
    // Identity-only planning. This does NOT authorize capture; live catchability
    // and the real held tool are checked again after equipping.
    if(!f.valid||!f.active||f.player||f.npc||f.blacklisted||f.furniture||f.specialItem||
       f.tree||f.flower||f.crop||f.drop||unsigned(f.beach)+unsigned(f.insect)+unsigned(f.fish)!=1) return CollectKind::None;
    auto kind=f.beach?CollectKind::Beach:f.insect?CollectKind::Insect:CollectKind::Fish;
    return (mask&(1u<<unsigned(kind)))?kind:CollectKind::None;
}
class CollectionToolSwitch {
    CollectKind pending_{CollectKind::None}; uint64_t make_{},issued_{};
    std::array<uint64_t,CollectKindCount> retry_{};
public:
    CollectKind Pending() const { return pending_; }
    // Tree/ore switching uses the axe, so it must pass the same gates as creatures.
    static bool Switchable(CollectKind kind) { return IsCreatureCollection(kind)||kind==CollectKind::Tree||kind==CollectKind::Water; }
    bool Ready(CollectKind kind,uint64_t now) const {
        return Switchable(kind)&&pending_==CollectKind::None&&now>=retry_[unsigned(kind)];
    }
    void Backoff(CollectKind kind,uint64_t now) { if(Switchable(kind)) retry_[unsigned(kind)]=now+5000; }
    bool Begin(CollectKind kind,uint64_t make,uint64_t now) {
        if(!make||!Ready(kind,now)) return false;
        pending_=kind; make_=make; issued_=now; Backoff(kind,now); return true;
    }
    bool Observe(CollectKind held,uint64_t make,bool busy,uint64_t now) {
        if(pending_==CollectKind::None) return false;
        if(!busy&&held==pending_&&make==make_) { pending_=CollectKind::None; return true; }
        if(now<issued_||now-issued_>=3000) pending_=CollectKind::None;
        return false;
    }
    bool Cooling(CollectKind kind,uint64_t now) const {
        return Switchable(kind)&&pending_!=kind&&now<retry_[unsigned(kind)];
    }
};

}
