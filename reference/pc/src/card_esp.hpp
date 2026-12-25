#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>
namespace gm {
struct CardEvent { uint32_t actor{},affected{},played{},index{}; int action{}; bool reset{}; std::vector<uint32_t> added; };
struct CardHand { uint32_t uid{},total{}; std::vector<uint32_t> known; };
struct CardSample { uint64_t table{},time{}; uint32_t local{},round{},turn{}; std::vector<CardHand> hands; std::vector<CardEvent> events; bool active{true}; };
struct CardTracker {
    uint64_t table{},time{}; uint32_t local{},round{},turn{};
    std::vector<CardHand> hands;
    std::vector<std::string> seen;
    void Apply(const CardSample& s) {
        if(!s.active||std::none_of(s.hands.begin(),s.hands.end(),[&](auto& h){return h.uid==s.local;})) {
            if(s.table==table) *this={}; return;
        }
        if(table!=s.table||local!=s.local||s.round<round||s.time>time+60000) *this={};
        if(s.round!=round||s.turn!=turn) seen.clear();
        table=s.table; local=s.local; round=s.round; turn=s.turn; time=s.time;
        std::map<uint32_t,unsigned> removals;
        for(auto& e:s.events) {
            std::string key=std::to_string(e.index)+":"+std::to_string(e.action)+":"+std::to_string(e.actor)+":"+
                std::to_string(e.affected)+":"+std::to_string(e.played);
            for(auto id:e.added) key+=":"+std::to_string(id);
            if(std::find(seen.begin(),seen.end(),key)!=seen.end()) continue;
            if(seen.size()>=512) { for(auto& h:hands) h.known.clear(); continue; }
            seen.push_back(key);
            if(e.reset) for(auto& h:hands) h.known.clear();
            auto get=[&](uint32_t uid)->CardHand* {
                if(!uid||uid==local) return nullptr;
                for(auto& h:hands) if(h.uid==uid) return &h;
                hands.push_back({uid,0,{}}); return &hands.back();
            };
            if(e.played) if(auto h=get(e.actor)) {
                auto found=std::find(h->known.begin(),h->known.end(),e.played);
                if(found!=h->known.end()) h->known.erase(found);
                ++removals[e.actor];
            }
            if(auto h=get(e.affected)) for(auto id:e.added) if(id&&h->known.size()<256) h->known.push_back(id);
        }
        std::vector<CardHand> next;
        for(auto h:s.hands) if(h.uid&&h.uid!=local) {
            for(auto& old:hands) if(old.uid==h.uid) {
                h.known=old.known;
                if(old.total>h.total&&old.total-h.total>removals[h.uid]) h.known.clear();
                if(h.known.size()>h.total) h.known.clear();
                break;
            }
            std::sort(h.known.begin(),h.known.end()); next.push_back(std::move(h));
        }
        hands=std::move(next);
    }
};
struct CardLabel { uint32_t id{},rgb{0xBBBBBB}; std::string text; };
struct CardEspRow { unsigned number{},total{},unknown{}; std::vector<CardLabel> cards; uint32_t uid{}; };
struct CardEspSnapshot { uint64_t time{}; std::vector<CardEspRow> rows; };
inline std::mutex cardEspMutex;
inline CardEspSnapshot cardEspSnapshot;
inline void WriteCardEsp(CardEspSnapshot s) { std::lock_guard<std::mutex> l(cardEspMutex); cardEspSnapshot=std::move(s); }
inline CardEspSnapshot ReadCardEsp() { std::lock_guard<std::mutex> l(cardEspMutex); return cardEspSnapshot; }
// Shifts and enum values come from the game's runtime constants, not guessed IDs.
struct CardDecoder {
    std::map<std::string,int> shifts,faces,suits,actions,wilds;
    uint32_t Field(uint32_t id,const char* name) const {
        auto it=shifts.find(name); if(it==shifts.end()||it->second<0||it->second>31) return UINT32_MAX;
        unsigned end=32; for(auto& x:shifts) if(x.second>it->second) end=std::min(end,unsigned(x.second));
        unsigned width=end-it->second;
        return (id>>it->second)&(width==32?UINT32_MAX:((1u<<width)-1));
    }
    static std::string Name(const std::map<std::string,int>& values,uint32_t value) {
        for(auto& v:values) if(uint32_t(v.second)==value) return v.first; return {};
    }
    CardLabel Decode(uint32_t id) const {
        CardLabel out{id,0xBBBBBB,"ID "+std::to_string(id)};
        for(auto name:{"Face","Suit","Number","Action","Wild"}) {
            auto found=shifts.find(name); if(found==shifts.end()||found->second<0||found->second>31) return out;
        }
        auto face=Name(faces,Field(id,"Face")),suit=Name(suits,Field(id,"Suit"));
        std::string body;
        if(face=="Number"&&Field(id,"Number")<=9) body=std::to_string(Field(id,"Number"));
        if(face=="ColoredAction") body=Name(actions,Field(id,"Action"));
        if(face=="Wild") body=Name(wilds,Field(id,"Wild"));
        if(body.empty()||body=="Unknown"||(face!="Wild"&&(suit.empty()||suit=="None"))) return out;
        if(suit=="Red") out.rgb=0xFF7070;
        if(suit=="Yellow") out.rgb=0xFFDE66;
        if(suit=="Blue") out.rgb=0x70B8FF;
        if(suit=="Green") out.rgb=0x7BDF99;
        out.text=(face=="Wild"?std::string():suit+" ")+body; return out;
    }
};
}
