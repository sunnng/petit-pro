#pragma once
#include <algorithm>
#include <atomic>
#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
namespace gm {
struct CookSettings { unsigned ingredient1{},ingredient2{},ware{},target{1},recipe{}; };
struct CookOption { unsigned id{},count{}; std::string name; };
struct CookView { std::vector<CookOption> ingredients,wares; std::string status; unsigned completed{},target{}; bool ready{},pending{}; std::string catalogStatus; std::vector<CookOption> recipes; };
struct CookStack { uint64_t guid{}; unsigned config{},count{}; bool locked{}; };
// The same item may be exposed by more than one inventory view. Never reserve it twice.
inline bool MergeCookStack(std::vector<CookStack>& bag,const CookStack& stack) {
    if(!stack.guid||!stack.config||!stack.count) return true;
    auto it=std::find_if(bag.begin(),bag.end(),[&](const auto& s){return s.guid==stack.guid;});
    if(it==bag.end()) { bag.push_back(stack); return true; }
    return it->config==stack.config&&it->count==stack.count&&it->locked==stack.locked;
}
struct CookUse { uint64_t guid{}; unsigned count{},before{}; };
inline std::vector<uint64_t> ExpandCookUses(const std::vector<CookUse>& uses) {
    std::vector<uint64_t> guids;
    for(const auto& use:uses) {
        if(!use.guid||!use.count||use.count>use.before||use.count>32||guids.size()+use.count>32) return {};
        for(unsigned n=0;n<use.count;++n) guids.push_back(use.guid);
    }
    return guids;
}
// A zero module GUID does not mean the manager-backed cooking screen is closed.
// If the module does name a target, never silently substitute a different table.
inline uint64_t ResolveCookStove(uint64_t moduleGuid,bool moduleValid,uint64_t tableGuid,bool tableValid) {
    if(moduleGuid) return moduleValid?moduleGuid:0;
    return tableGuid&&tableValid?tableGuid:0;
}
// Match ingredient slots against stack capacities, reassigning flexible slots when
// a restrictive slot needs their item. Candidates are bag snapshot indices.
inline std::vector<CookUse> AllocateCookRecipe(const std::vector<CookStack>& bag,const std::vector<std::vector<size_t>>& slots) {
    if(slots.empty()||slots.size()>32||bag.size()>4096) return {};
    std::vector<size_t> start(bag.size()+1);
    for(size_t i=0;i<bag.size();++i)
        start[i+1]=start[i]+(bag[i].locked||!bag[i].guid?0:std::min(size_t(bag[i].count),slots.size()));
    std::vector<int> owners(start.back(),-1);
    auto assign=[&](auto&& self,size_t slot,std::vector<bool>& seen)->bool {
        for(size_t stack:slots[slot]) {
            if(stack>=bag.size()) continue;
            for(size_t u=start[stack];u<start[stack+1];++u) {
                if(seen[u]) continue; seen[u]=true;
                if(owners[u]<0||self(self,size_t(owners[u]),seen)) { owners[u]=int(slot); return true; }
            }
        }
        return false;
    };
    for(size_t slot=0;slot<slots.size();++slot) {
        std::vector<bool> seen(owners.size());
        if(!assign(assign,slot,seen)) return {};
    }
    std::vector<CookUse> uses;
    for(size_t i=0;i<bag.size();++i) {
        unsigned count{}; for(size_t u=start[i];u<start[i+1];++u) if(owners[u]>=0) ++count;
        if(count) uses.push_back({bag[i].guid,count,bag[i].count});
    }
    return uses;
}
inline std::vector<CookUse> ChooseCookIngredients(const std::vector<CookStack>& bag,unsigned first,unsigned second) {
    if(!first||!second) return {};
    std::vector<CookUse> uses;
    for(auto config:{first,second}) {
        bool found=false;
        for(const auto& stack:bag) {
            if(stack.config!=config||stack.locked||!stack.guid) continue;
            auto it=std::find_if(uses.begin(),uses.end(),[&](const auto& u){return u.guid==stack.guid;});
            unsigned used=it==uses.end()?0:it->count;
            if(stack.count<=used) continue;
            if(it==uses.end()) uses.push_back({stack.guid,1,stack.count}); else ++it->count;
            found=true; break;
        }
        if(!found) return {};
    }
    return uses;
}
inline bool CookIngredientsConsumed(const std::vector<CookUse>& uses,const std::vector<CookStack>& bag) {
    if(uses.empty()) return false;
    for(const auto& u:uses) {
        auto it=std::find_if(bag.begin(),bag.end(),[&](const auto& s){return s.guid==u.guid;});
        if(it!=bag.end()&&it->count>u.before-u.count) return false;
    }
    return true;
}
inline bool CookUsesMatch(const std::vector<CookUse>& a,const std::vector<CookUse>& b) {
    if(a.empty()||a.size()!=b.size()) return false;
    for(const auto& x:a) if(std::count_if(b.begin(),b.end(),[&](const auto& y){return x.guid==y.guid&&x.count==y.count;})!=1) return false;
    return true;
}
struct CookProgress {
    unsigned target{},completed{},reward{}; uint64_t stove{},sent{};
    std::vector<uint64_t> seenRewards;
    std::vector<CookUse> pending;
    bool Begin(uint64_t at,uint64_t table,const std::vector<CookUse>& uses) {
        if(!pending.empty()||!target||completed>=target||!table||uses.empty()) return false;
        stove=table; pending=uses; reward=0; sent=at; return true;
    }
    bool Accept(uint64_t table,const std::vector<CookUse>& uses,uint64_t item,unsigned count) {
        if(reward||table!=stove||!CookUsesMatch(pending,uses)||!item||!count||count>9999||
            std::find(seenRewards.begin(),seenRewards.end(),item)!=seenRewards.end()) return false;
        reward=count; seenRewards.push_back(item); return true;
    }
    bool Confirm(const std::vector<CookStack>& bag) {
        if(!reward||!CookIngredientsConsumed(pending,bag)) return false;
        completed+=reward; pending.clear(); reward=0; return true;
    }
};
// Inventory confirmation and native session teardown are separate milestones.
// Keep ownership until the game reports that the session has actually ended.
enum class CookEndAction { None, WaitForResult, WaitForSession, RequestFinish, RequestClose, Complete };
struct CookSessionEnd {
    bool owned{},stopping{},requested{},closeRequested{};
    void Started() { owned=true; }
    void Stop() { if(owned) stopping=true; }
    CookEndAction Next(bool pending,bool sessionKnown,bool sessionActive) const {
        if(!stopping) return CookEndAction::None;
        if(pending) return CookEndAction::WaitForResult;
        if(!sessionKnown) return CookEndAction::WaitForSession;
        if(!sessionActive) return closeRequested?CookEndAction::Complete:CookEndAction::RequestClose;
        return requested?CookEndAction::WaitForSession:CookEndAction::RequestFinish;
    }
};
class CookShared {
    std::mutex mutex_; CookSettings settings_; CookView view_;
public:
    CookSettings Settings() { std::lock_guard<std::mutex> l(mutex_); return settings_; }
    void Configure(CookSettings s) { s.target=std::clamp(s.target,1u,9999u); std::lock_guard<std::mutex> l(mutex_); settings_=s; }
    CookView Read() { std::lock_guard<std::mutex> l(mutex_); return view_; }
    void Write(CookView v) { std::lock_guard<std::mutex> l(mutex_); view_=std::move(v); }
};
inline CookShared autoCook;
inline std::atomic<bool> autoCookEnabled{false},autoCookRefresh{false},autoCookPending{false};
inline bool AutoCookBusy() { return autoCookEnabled||autoCookPending; }
}
