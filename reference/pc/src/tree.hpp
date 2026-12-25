#pragma once
#include <atomic>
#include <cstdint>
#include <string>
namespace gm {
inline std::atomic<bool> treeRuntimeReady{false};
// -1 means unavailable, never reinterpret a failed read as an empty tree.
inline std::string TreeFruitLabel(int count) {
    return count<0?"Fruit: unknown":count==0?"No fruit":"Fruit: "+std::to_string(count);
}
inline bool TreeHasFruit(bool tree,int count) { return tree&&count>0; }
// Chopping visibility is independent of fruit, interaction slots and the
// temporary active state during a hit. A failed read (-1) is not depletion.
struct TreeChopVisibility {
    int remaining{-1};
    uint64_t checked{};
    bool Due(uint64_t now) const { return !checked||now<checked||now-checked>=250; }
    void Observe(int count,uint64_t now) { if(count>=0) remaining=count; checked=now; }
    bool Visible() const { return remaining!=0; }
};
}
