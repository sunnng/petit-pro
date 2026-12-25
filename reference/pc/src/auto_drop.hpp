#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include <cmath>
namespace gm {
inline constexpr unsigned AutoDropIntervalMinMs=500,AutoDropIntervalMaxMs=60000;
inline unsigned ClampAutoDropInterval(unsigned value) {
    return std::clamp(value,AutoDropIntervalMinMs,AutoDropIntervalMaxMs);
}
struct DropInterval {
    uint64_t since{};
    bool armed{};
    void Reset() { since=0; armed=false; }
    void Sent(uint64_t now) { since=now; armed=true; }
    bool Ready(uint64_t now,unsigned interval) {
        if(!armed||now<since) { Sent(now); return false; }
        return now-since>=ClampAutoDropInterval(interval);
    }
    unsigned Remaining(uint64_t now,unsigned interval) const {
        interval=ClampAutoDropInterval(interval);
        if(!armed||now<since) return interval;
        return now-since>=interval?0:interval-static_cast<unsigned>(now-since);
    }
};
struct DropStack {
    uint64_t guid{};
    uint32_t config{},count{};
    int index{};
    bool locked{};
    unsigned source{}; // 0: temporary queue; 1: Temporary bag; 2: Momentary bag.
};
inline std::vector<DropStack> SortedDropStacks(const std::vector<DropStack>& bag) {
    std::vector<DropStack> result;
    for(const auto& s:bag) if(s.guid&&s.config&&s.count&&!s.locked) result.push_back(s);
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b) {
        return a.count!=b.count?a.count>b.count:a.guid<b.guid;
    });
    return result;
}
enum class DropObservation { Idle,Waiting,Changed,WaitingDelayed };
struct DropPending {
    uint64_t guid{},sent{};
    uint32_t config{},before{};
    void Begin(const DropStack& item,uint64_t now) { guid=item.guid; config=item.config; before=item.count; sent=now; }
    DropObservation Observe(const std::vector<DropStack>& bag,uint64_t now) {
        if(!guid) return DropObservation::Idle;
        auto it=std::find_if(bag.begin(),bag.end(),[&](const auto& s){return s.guid==guid;});
        if(it==bag.end()||(it->config==config&&it->count<before)) { *this={}; return DropObservation::Changed; }
        // A delayed inventory update must retain the pending request, not stop or resend it.
        if(now>=sent&&now-sent>=5000) return DropObservation::WaitingDelayed;
        return DropObservation::Waiting;
    }
};
// A recovery searches around one fixed origin until a drop is observed. It cannot
// walk the character indefinitely when every placement is refused.
template<class Position> struct DropRelocation {
    bool active{},moving{};
    unsigned next{};
    uint64_t readyAt{},deadline{};
    Position origin{},destination{};
    void Begin(Position current,uint64_t now) {
        if(!next) origin=current;
        active=true; moving=false; readyAt=now+500;
    }
    bool Candidate(uint64_t now,Position& target) {
        if(!active||moving||now<readyAt) return false;
        if(next>=16) { next=0; readyAt=now+5000; return false; }
        constexpr float d=.70710678f;
        constexpr float directions[8][2]={{1,0},{0,1},{-1,0},{0,-1},{d,d},{-d,d},{-d,-d},{d,-d}};
        float radius=next<8?2.5f:4.f;
        target=origin; target.x+=directions[next%8][0]*radius; target.z+=directions[next%8][1]*radius;
        ++next; readyAt=now+500; return true;
    }
    void Sent(Position target,uint64_t now) { destination=target; moving=true; readyAt=now+750; deadline=now+3000; }
    bool Arrived(Position current,uint64_t now) {
        if(!moving||now<readyAt) return false;
        float x=current.x-destination.x,z=current.z-destination.z;
        if(std::isfinite(x)&&std::isfinite(z)&&x*x+z*z<=.75f*.75f&&std::abs(current.y-destination.y)<=2.f) {
            active=moving=false; return true;
        }
        if(now>=deadline) { moving=false; readyAt=now+500; }
        return false;
    }
};
}
