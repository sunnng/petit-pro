#include "common.hpp"
#include "imgui.h"
#include "menu_ui.hpp"
#include "menu_preferences.hpp"
#include <algorithm>

namespace gm {
namespace {
ImU32 EspColor(EspKind kind) {
    constexpr ImU32 colors[]={IM_COL32(80,210,255,255),IM_COL32(255,200,90,255),
        IM_COL32(100,240,135,255),IM_COL32(220,150,255,255),IM_COL32(200,205,215,255),IM_COL32(250,180,65,255),IM_COL32(80,220,240,255),IM_COL32(255,215,0,255)};
    return colors[static_cast<unsigned>(kind)];
}
void DrawEsp() {
    auto settings=esp.Settings(); if(!settings.mask) return;
    auto snapshot=esp.Read();
    if(!snapshot.available||!snapshot.cameraReady||!EspFresh(GetTickCount64(),snapshot.updated)) return;
    auto viewport=ImGui::GetMainViewport(); auto draw=ImGui::GetBackgroundDrawList();
    if(viewport->Size.x<40||viewport->Size.y<40) return;
    for(const auto& p:snapshot.points) {
        if(!EspEnabled(settings.mask,p.kind)||!std::isfinite(p.distance)||p.distance<0||p.distance>settings.maxDistance||
           !std::isfinite(p.x)||!std::isfinite(p.y)||p.x<0||p.x>1||p.y<0||p.y>1) continue;
        ImVec2 at(viewport->Pos.x+p.x*viewport->Size.x,viewport->Pos.y+p.y*viewport->Size.y);
        ImU32 color=EspColor(p.kind);
        if(p.kind==EspKind::Tree) color=p.fruitCount>0?IM_COL32(250,180,65,255):p.fruitCount==0?IM_COL32(150,160,165,255):IM_COL32(120,185,230,255);
        draw->AddCircleFilled(at,4,color,12); draw->AddCircle(at,5,IM_COL32(0,0,0,220),12,1.5f);
        std::string text="["; text+=(ui::language==ui::Language::Chinese?std::array<const char*,EspKindCount>{"玩家","NPC","采集物","掉落物","互动物","树木","未浇水花苞","鱼类"}[unsigned(p.kind)]:EspName(p.kind)); text+="]";
        if(p.kind==EspKind::Tree) { text+=" ["; text+=(ui::language==ui::Language::Chinese?(p.fruitCount<0?std::string("果实未知"):p.fruitCount==0?std::string("无果实"):std::string("果实 ")+std::to_string(p.fruitCount)):TreeFruitLabel(p.fruitCount)); text+="]"; }
        if(!p.resource.empty()) { text+=" ["; text+=p.resource; text+="]"; }
        if(settings.names&&!p.name.empty()) { text+=' '; text+=p.name; }
        if(settings.distances) { char distance[32]{}; sprintf_s(distance," %.0f m",p.distance); text+=distance; }
        ImVec2 size=ImGui::CalcTextSize(text.c_str()); size.x=std::min(size.x,std::max(1.f,viewport->Size.x-12));
        float left=std::clamp(at.x+9,viewport->Pos.x+6,viewport->Pos.x+viewport->Size.x-size.x-6);
        float top=std::clamp(at.y-size.y*.5f,viewport->Pos.y+3,viewport->Pos.y+viewport->Size.y-size.y-3);
        draw->AddRectFilled(ImVec2(left-3,top-2),ImVec2(left+size.x+3,top+size.y+2),IM_COL32(10,14,20,190),3);
        draw->PushClipRect(ImVec2(left,top),ImVec2(left+size.x,top+size.y),true);
        draw->AddText(ImVec2(left,top),color,text.c_str()); draw->PopClipRect();
    }
}
void DrawChionBrand(ImDrawList& draw,ImVec2 origin);
void DrawCardEsp() {
    if(!cardProbeEnabled||cardProbeState!=1) return;
    auto s=ReadCardEsp(); auto now=GetTickCount64();
    if(s.rows.empty()||!s.time||now<s.time||now-s.time>60000) return;
    bool zh=ui::language==ui::Language::Chinese;
    auto vp=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x+vp->WorkSize.x-18,vp->WorkPos.y+65),ImGuiCond_Always,ImVec2(1,0));
    ImGui::SetNextWindowSizeConstraints(ImVec2(280,0),ImVec2(360,vp->WorkSize.y*.7f));
    ImGui::SetNextWindowBgAlpha(.88f);
    ImGui::Begin("Card ESP##hands",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_AlwaysAutoResize|(menuVisible?0:ImGuiWindowFlags_NoInputs)|
        ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove);
    const auto header=ImGui::GetCursorScreenPos();
    const float headerY=ImGui::GetCursorPosY();
    DrawChionBrand(*ImGui::GetWindowDrawList(),header);
    const char* title=zh?"卡牌透视":"Card ESP";
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x-ImGui::CalcTextSize(title).x,headerY+10));
    ImGui::TextColored(ui::palette::Accent,"%s",title);
    ImGui::SetCursorPosY(headerY+52);
    for(auto& row:s.rows) {
        ImGui::PushID(int(row.number));
        ImGui::BeginChild("hand",ImVec2(0,0),ImGuiChildFlags_Borders|ImGuiChildFlags_AutoResizeY|ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::TextColored(ui::palette::Accent,zh?"对手 %u":"Opponent %u",row.number);
        ImGui::TextWrapped(zh?"%u 张手牌 · %u 张未知":"%u cards · %u unknown",row.total,row.unknown);
        if(row.uid) ImGui::TextDisabled("UID %u",row.uid);
        for(auto& card:row.cards) {
            ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(float((card.rgb>>16)&255)/255,float((card.rgb>>8)&255)/255,float(card.rgb&255)/255,1));
            std::string label=card.text;
            if(zh) {
                const std::pair<const char*,const char*> words[]={{"ColorChange","变色"},{"PenaltyWheel","惩罚转盘"},{"StarTide","星潮"},
                    {"Red ","红 "},{"Yellow ","黄 "},{"Blue ","蓝 "},{"Green ","绿 "},{"Skip","跳过"},{"Reverse","反转"},{"Draw","加牌"}};
                for(auto& word:words) { auto at=label.find(word.first); if(at!=std::string::npos) label.replace(at,strlen(word.first),word.second); }
            }
            ImGui::TextWrapped("%s",label.c_str()); ImGui::PopStyleColor();
        }
        if(row.cards.empty()) ImGui::TextDisabled("%s",zh?"尚未收到具体牌面":"No card faces received yet");
        ImGui::EndChild(); ImGui::PopID();
    }
    ImGui::End();
}
#include "menu_pages.inl"
