#pragma once
#include "imgui.h"
#include <string>
#include <windows.h>
namespace gm { namespace ui {
inline ImTextureID FrogTexture{};
inline constexpr char BrandName[] = "奶蛙辅助";
inline constexpr char MenuWindowName[] = "奶蛙辅助##GM";

constexpr ImVec4 Rgb(unsigned hex) {
    return ImVec4(float((hex >> 16) & 255) / 255.f, float((hex >> 8) & 255) / 255.f,
        float(hex & 255) / 255.f, 1.f);
}

namespace palette {
inline constexpr auto Accent = Rgb(0xFCDB5C);        // frog yellow
inline constexpr auto Primary = Rgb(0xF2C93B);
inline constexpr auto PrimaryHover = Rgb(0xFFE98A);
inline constexpr auto PrimaryActive = Rgb(0xCFA324);
inline constexpr auto PrimaryInk = Rgb(0x241C00);
inline constexpr auto NavigationSelected = Rgb(0x3A2F0E);
inline constexpr auto SwitchOn = Rgb(0xC9A227);
inline constexpr auto SwitchOnHover = Rgb(0xE4BC3F);
inline constexpr auto SwitchOff = Rgb(0x3A3320);
inline constexpr auto SwitchOffHover = Rgb(0x4A4028);
inline constexpr auto SwitchKnob = Rgb(0xFFF6D8);
inline constexpr auto Connected = Rgb(0xFCDB5C);
inline constexpr auto Attention = Rgb(0xF18F43);
}

enum class Language { Chinese,English };
enum class Page { General,Esp,Collection,Misc,Appearance,Count };
inline Language language=Language::Chinese;
inline Page page=Page::General;
inline const char* T(const char* zh,const char* en) { return language==Language::Chinese?zh:en; }
inline std::string Label(const char* id,const char* zh,const char* en) { return std::string(T(zh,en))+"###"+id; }
inline const char* PageName(Page value) {
    switch(value) {
    case Page::General:return T("通用","General");
    case Page::Esp:return T("透视","ESP");
    case Page::Collection:return T("自动化","Automation");
    case Page::Misc:return T("杂项","Misc");
    default:return T("外观","Appearance");
    }
}
inline bool LoadFonts() {
    auto& io=ImGui::GetIO(); char windowsPath[MAX_PATH]{};
    // ImGui keeps this pointer until the atlas is built. ChineseFull alone
    // excludes Hangul, Vietnamese extended Latin and CJK compatibility forms.
    static const ImWchar ranges[]={
        0x0020,0x024F, 0x0300,0x052F, 0x1100,0x11FF, 0x1E00,0x1EFF,
        0x2000,0x26FF, 0x3000,0x318F, 0x31F0,0x31FF, 0x3400,0x9FFF,
        0xA960,0xA97F, 0xAC00,0xD7FF, 0xF900,0xFAFF, 0xFF00,0xFFEF,
        0xFFFD,0xFFFD, 0};
    bool loaded=false,cjk=false;
    io.Fonts->TexDesiredWidth=4096;
    if(GetWindowsDirectoryA(windowsPath,MAX_PATH)) {
        // Retain the existing menu face, then fill missing glyphs. Windows
        // language packs vary, so no single optional font is assumed present.
        for(const char* file:{"msyh.ttc","YuGothR.ttc","meiryo.ttc","malgun.ttf","simsun.ttc","segoeui.ttf","arial.ttf"}) {
            std::string path=std::string(windowsPath)+"\\Fonts\\"+file;
            if(GetFileAttributesA(path.c_str())==INVALID_FILE_ATTRIBUTES) continue;
            ImFontConfig config; config.MergeMode=loaded;
            config.OversampleH=1; config.OversampleV=1;
            if(io.Fonts->AddFontFromFileTTF(path.c_str(),17.f,&config,ranges)) {
                loaded=true;
                if(std::string(file)!="segoeui.ttf"&&std::string(file)!="arial.ttf") cjk=true;
            }
        }
    }
    if(!loaded) io.Fonts->AddFontDefault();
    return cjk;
}
inline void ApplyTheme() {
    ImGui::StyleColorsDark(); auto& s=ImGui::GetStyle();
    s.WindowRounding=10; s.ChildRounding=6; s.FrameRounding=4; s.PopupRounding=6;
    s.GrabRounding=4; s.ScrollbarRounding=8; s.WindowBorderSize=1; s.ChildBorderSize=1;
    s.WindowPadding=ImVec2(20,18); s.FramePadding=ImVec2(10,7); s.ItemSpacing=ImVec2(10,10);
    s.ItemInnerSpacing=ImVec2(8,6); s.ScrollbarSize=6; s.GrabMinSize=12;
    auto& colors = s.Colors;
    colors[ImGuiCol_WindowBg] = Rgb(0x15120A);
    colors[ImGuiCol_WindowBg].w = .98f;
    colors[ImGuiCol_ChildBg] = Rgb(0x1E1808);
    colors[ImGuiCol_PopupBg] = Rgb(0x2A2110);
    colors[ImGuiCol_Border] = Rgb(0x7A6020);
    colors[ImGuiCol_Text] = Rgb(0xFFF3D0);
    colors[ImGuiCol_TextDisabled] = Rgb(0xC8B88A);
    colors[ImGuiCol_FrameBg] = Rgb(0x2E2513);
    colors[ImGuiCol_FrameBgHovered] = Rgb(0x3E3219);
    colors[ImGuiCol_FrameBgActive] = Rgb(0x4E3F1E);
    colors[ImGuiCol_Button] = Rgb(0x3A2F16);
    colors[ImGuiCol_ButtonHovered] = Rgb(0x52401C);
    colors[ImGuiCol_ButtonActive] = Rgb(0x6B5522);
    colors[ImGuiCol_CheckMark] = palette::Accent;
    colors[ImGuiCol_SliderGrab] = palette::Primary;
    colors[ImGuiCol_SliderGrabActive] = palette::PrimaryHover;
    colors[ImGuiCol_Header] = palette::NavigationSelected;
    colors[ImGuiCol_HeaderHovered] = colors[ImGuiCol_ButtonHovered];
    colors[ImGuiCol_HeaderActive] = colors[ImGuiCol_ButtonActive];
    colors[ImGuiCol_Separator] = colors[ImGuiCol_Border];
    colors[ImGuiCol_SeparatorHovered] = Rgb(0xB8942E);
    colors[ImGuiCol_SeparatorActive] = palette::Primary;
    colors[ImGuiCol_ResizeGrip] = Rgb(0x4A3A18);
    colors[ImGuiCol_ResizeGripHovered] = colors[ImGuiCol_SeparatorHovered];
    colors[ImGuiCol_ResizeGripActive] = palette::Primary;
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0,0,0,0);
    colors[ImGuiCol_ScrollbarGrab] = Rgb(0x6B5A2A);
    colors[ImGuiCol_ScrollbarGrabHovered] = colors[ImGuiCol_SeparatorHovered];
    colors[ImGuiCol_ScrollbarGrabActive] = palette::Primary;
    colors[ImGuiCol_TextSelectedBg] = ImVec4(.82f,.68f,.22f,.42f);
    colors[ImGuiCol_NavCursor] = palette::Accent;
    colors[ImGuiCol_PlotHistogram] = palette::Primary;
}
}}
