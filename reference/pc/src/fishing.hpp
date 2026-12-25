#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include "fishing_instant.hpp"

namespace gm {
enum class FishStage { Unknown, Idle, Throw, Wait, Touch, Eat, Struggle, Lose, Success, GetEmpty, Perform };
inline FishStage ParseFishStage(const char* text) {
    constexpr const char* names[]={"Unknown","Idle","Throw","Wait","Touch","Eat","Struggle","Lose","Success","GetEmpty","Perform"};
    for(unsigned i=0;i<11;++i) if(!strcmp(text,names[i])) return static_cast<FishStage>(i);
    return FishStage::Unknown;
}
inline bool InstantFishingBiteStage(FishStage stage) {
    return stage==FishStage::Eat||stage==FishStage::Struggle;
}
// Only a locally completed instant drag arms this one-shot cleanup. No managed
// object is retained; a new cast, changed owner/rod or expiry cancels it.
class InstantReelCleanup {
    uint64_t player_{}, started_{};
    uint32_t serial_{};
    uintptr_t rod_{};
public:
    void Arm(uint64_t player,uint32_t serial,uintptr_t rod,uint64_t now) {
        player_=player; serial_=serial; rod_=rod; started_=now;
    }
    void Clear() { player_=0; }
    bool Pending(uint64_t now) {
        if(now<started_||now-started_>8000) Clear();
        return player_!=0;
    }
    bool Step(uint64_t now,uint64_t player,uint32_t serial,uintptr_t rod,FishStage stage) {
        if(!Pending(now)) return false;
        if(player!=player_||serial!=serial_||(rod&&rod!=rod_)||stage==FishStage::Throw||
            stage==FishStage::Wait||stage==FishStage::Touch) { Clear(); return false; }
        if(!rod||stage==FishStage::Idle||stage==FishStage::Success||stage==FishStage::Perform||
            stage==FishStage::Lose||stage==FishStage::GetEmpty) { Clear(); return true; }
        return false;
    }
};
class FishingController {
    uint64_t player_{}, rod_{}, generation_{}, biteAt_{}, holdAt_{};
    uint32_t serial_{};
    bool used_{}, holding_{}, timing_{}, timedOut_{};
public:
    bool Step(FishStage stage,uint64_t now,uint64_t player,uint32_t serial,uint64_t rod,bool allowed,unsigned delayMs) {
        if(player!=player_||serial!=serial_||rod!=rod_) {
            player_=player; serial_=serial; rod_=rod;
            used_=holding_=timing_=timedOut_=false;
        }
        if(stage==FishStage::Idle||stage==FishStage::Throw||stage==FishStage::Wait) used_=timedOut_=false;
        if(!allowed||!player||!rod||stage==FishStage::Unknown) { holding_=timing_=false; return false; }
        if(holding_) {
            if(now<holdAt_||now-holdAt_>=30000) { holding_=false; timedOut_=true; }
            else if(stage!=FishStage::Eat&&stage!=FishStage::Struggle) holding_=false;
            return holding_;
        }
        if(stage!=FishStage::Eat||used_) { timing_=false; return false; }
        if(!timing_) { timing_=true; biteAt_=now; }
        if(now<biteAt_||now-biteAt_<delayMs) return false;
        used_=holding_=true; timing_=false; holdAt_=now; ++generation_;
        return true;
    }
    uint64_t Generation() const { return generation_; }
    bool TimedOut() const { return timedOut_; }
};
enum class FishInputResult { Idle, Holding, Released, Manual, PressFailed, ReleaseFailed, Cancelled };
// Backend-independent output guard; tests supply fake mouse callbacks.
class FishingMouseGuard {
    bool held_{};
    uint64_t heldGeneration_{}, blockedGeneration_{}, heldAt_{};
public:
    bool Held() const { return held_; }
    template<class Down,class Up>
    FishInputResult Drive(uint64_t now,uint64_t generation,bool want,bool valid,bool manualDown,Down down,Up up) {
        if(held_) {
            if(!want||!valid||generation!=heldGeneration_||now<heldAt_||now-heldAt_>=30000) {
                if(!up()) return FishInputResult::ReleaseFailed;
                held_=false; blockedGeneration_=heldGeneration_; return FishInputResult::Released;
            }
            return FishInputResult::Holding;
        }
        if(!want||!valid) { if(generation) blockedGeneration_=generation; return FishInputResult::Idle; }
        if(!generation||generation==blockedGeneration_) return FishInputResult::Cancelled;
        if(manualDown) { blockedGeneration_=generation; return FishInputResult::Manual; }
        if(!down()) { blockedGeneration_=generation; return FishInputResult::PressFailed; }
        held_=true; heldGeneration_=generation; heldAt_=now; return FishInputResult::Holding;
    }
};
struct FishingSnapshot {
    bool available{}, wantHold{};
    uint64_t observed{}, generation{};
    std::string stage{"No rod"}, status{"Auto reel disabled"}, error;
};
class SharedFishing {
    std::mutex mutex_;
    FishingSnapshot snapshot_;
public:
    FishingSnapshot Read() { std::lock_guard<std::mutex> lock(mutex_); return snapshot_; }
    void Write(const FishingSnapshot& s) { std::lock_guard<std::mutex> lock(mutex_); snapshot_=s; }
};
inline SharedFishing fishing;
inline std::atomic<bool> autoReelEnabled{false}, fishingMouseHeld{false};
inline std::atomic<bool> fishingInstantMode{true}, fishingInstantReady{false};
inline std::atomic<unsigned> fishingAutoEvaluations{0}, fishingCatchRequests{0}, fishingServerOk{0}, fishingServerRejected{0};
inline std::atomic<unsigned> fishingDragCompletions{0};
inline std::atomic<int> fishingLastRetcode{0};
inline std::atomic<unsigned> fishingDelayMs{100}, fishingHoldsSent{0};
inline std::atomic<FishInputResult> fishingInputResult{FishInputResult::Idle};
void PumpFishingInput();
}
