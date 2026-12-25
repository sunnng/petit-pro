#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace gm {
inline bool BuildingZoomEditorActive(bool editing,uint64_t stamp,uint64_t now) {
    return editing&&stamp&&now>=stamp&&now-stamp<500;
}
// Grow with the camera instead of installing a huge fixed zoom range. Keep
// arithmetic finite; infinity/FLT_MAX can break camera smoothing and matrices.
inline float BuildingZoomLimit(float native,float distance,bool enabled) {
    if(!enabled||!std::isfinite(native)||native<=0.f||!std::isfinite(distance)||distance<0.f) return native;
    constexpr float numericLimit=1000000.f;
    if(native>=numericLimit) return native;
    float grown=distance>=numericLimit/2.f?numericLimit:std::min(numericLimit,distance+std::max(100.f,distance));
    return std::max(native,grown);
}
inline float RestoreBuildingZoom(float distance,float native) {
    return std::isfinite(distance)&&std::isfinite(native)&&native>0.f?std::min(distance,native):distance;
}
}
