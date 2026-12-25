#pragma once
#include <cstdint>
#include <utility>
#include <array>
namespace gm {
inline bool InstantFishingEligible(bool enabled,bool instant,bool ready,bool foreground,bool menu,
    bool mainThread,uint64_t player,uint32_t serial,uint64_t owner,uint32_t ownerSerial,bool valid) {
    return enabled&&instant&&ready&&foreground&&!menu&&mainThread&&valid&&player&&
        player==owner&&serial==ownerSerial;
}
// Execute the game's node first, then change only its boolean output. The game
// still owns bite timing, success animation, request dispatch and cleanup.
template<class Original,class SetOutput,class Revalidate>
void EvaluateInstantFishingNode(bool eligible,Original original,SetOutput setOutput,Revalidate revalidate) {
    original();
    if(eligible&&revalidate()) setOutput(true);
}
template<class Original,class SetOutput>
void EvaluateInstantFishingNode(bool eligible,Original original,SetOutput setOutput) {
    EvaluateInstantFishingNode(eligible,original,setOutput,[] { return true; });
}
struct InstantDragKey {
    uintptr_t task{};
    uint64_t player{}, fish{};
    uint32_t playerSerial{}, fishSerial{};
    bool operator==(const InstantDragKey& other) const {
        return task==other.task&&player==other.player&&fish==other.fish&&
            playerSerial==other.playerSerial&&fishSerial==other.fishSerial;
    }
};
// Main-thread only. Retain numeric identities, never managed references.
class InstantDragClaims {
    std::array<InstantDragKey,32> keys_{};
    size_t next_{};
public:
    void Activate(uintptr_t task) { for(auto& key:keys_) if(key.task==task) key={}; }
    bool Claim(InstantDragKey key) {
        if(!key.task||!key.player||!key.fish) return false;
        for(const auto& old:keys_) if(old==key) return false;
        keys_[next_++%keys_.size()]=key; return true;
    }
};
inline bool InstantDragEligible(bool localEligible,bool remote,bool active,bool initialized,bool fishValid,bool biting) {
    return localEligible&&!remote&&active&&initialized&&fishValid&&biting;
}
template<class Original,class Success>
bool EvaluateInstantFishingDrag(bool eligible,InstantDragClaims& claims,InstantDragKey key,Original original,Success success) {
    if(!eligible) return original();
    // Claim before broadcasting: downstream graph callbacks may reenter.
    if(!claims.Claim(key)) return false;
    return success();
}
}
