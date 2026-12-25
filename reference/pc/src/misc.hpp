#pragma once
#include <cstdint>
#include <cmath>
namespace gm {
// WM_KEYDOWN's previous-state bit suppresses OS key-repeat, including Ctrl.
inline int FlightKeyStep(unsigned key,bool repeated,bool enabled,bool menuOpen,bool foreground,bool capturing) {
    if(!enabled||menuOpen||!foreground||capturing||repeated) return 0;
    if(key==0x20) return 1; // Space
    if(key==0x11||key==0xA2||key==0xA3) return -1; // Ctrl / left / right
    return 0;
}
inline bool SuppressLocalGravity(bool enabled,uint64_t local,uint64_t owner,bool fresh) {
    return enabled&&fresh&&local&&local==owner;
}
template<class Position> bool FlightTarget(Position current,int step,Position& target) {
    if(step!=1&&step!=-1) return false;
    current.y+=float(step);
    if(!std::isfinite(current.x)||!std::isfinite(current.y)||!std::isfinite(current.z)||
        std::abs(current.x)>1000000.f||std::abs(current.y)>1000000.f||std::abs(current.z)>1000000.f) return false;
    target=current; return true;
}
}
