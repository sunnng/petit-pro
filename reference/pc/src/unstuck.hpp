#pragma once
#include <cstdint>
namespace gm {
enum class UnstuckResult { Idle, Requested, Rejected, Failed, Cooldown, Cancelled };
struct UnstuckAction {
    uint64_t next{};
    template<class Invoke> UnstuckResult Run(uint64_t now,Invoke invoke) {
        if(now<next) return UnstuckResult::Cooldown;
        next=now+1000; // Local click debounce, not the game's cooldown.
        bool accepted=false;
        if(!invoke(accepted)) return UnstuckResult::Failed;
        return accepted?UnstuckResult::Requested:UnstuckResult::Rejected;
    }
};
}
