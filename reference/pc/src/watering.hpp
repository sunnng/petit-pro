#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
namespace gm {
constexpr float PlantActionReach=2.5f;
inline bool PlantInReach(float distance) { return std::isfinite(distance)&&distance>=0&&distance<=PlantActionReach; }
struct FlowerWaterState {
    bool known{},bud{},watered{},benefit{};
    bool NeedsWater() const { return known&&bud&&!watered; }
    bool CanWater() const { return NeedsWater()&&benefit; }
};
// Local workload cap, not a claim about the server's maximum batch size.
struct WaterBatch {
    static constexpr size_t Limit=16;
    std::vector<uint64_t> targets;
    bool Add(uint64_t guid,const FlowerWaterState& state,float distance,bool ready) {
        if(!guid||!ready||!state.CanWater()||!PlantInReach(distance)||targets.size()>=Limit||
            std::find(targets.begin(),targets.end(),guid)!=targets.end()) return false;
        targets.push_back(guid); return true;
    }
};
}
