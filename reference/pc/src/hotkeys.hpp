#pragma once
#include <windows.h>
namespace gm {
inline bool BindableAutomationKey(unsigned key,unsigned menuKey) {
    return key>=VK_BACK&&key<=254&&key!=menuKey&&key!=VK_ESCAPE&&
        key!=VK_SHIFT&&key!=VK_CONTROL&&key!=VK_MENU&&key!=VK_LSHIFT&&key!=VK_RSHIFT&&
        key!=VK_LCONTROL&&key!=VK_RCONTROL&&key!=VK_LMENU&&key!=VK_RMENU&&
        key!=VK_LWIN&&key!=VK_RWIN&&key!=VK_PACKET&&key!=VK_PROCESSKEY;
}
inline bool BindableFeatureKey(unsigned key,unsigned menuKey,unsigned otherFeatureKey) {
    return BindableAutomationKey(key,menuKey)&&key!=otherFeatureKey;
}
// Require a matching press/release in the foreground. Holding a key, releasing
// after Alt-Tab, or changing a binding while a key is held must not toggle.
struct ToggleHotkey {
    unsigned armed{};
    void Reset() { armed=0; }
    bool Down(unsigned key,bool repeat,bool allowed,unsigned binding) {
        if(!allowed||!binding||key!=binding) return false;
        if(!repeat) armed=key;
        return armed==key;
    }
    bool Up(unsigned key,bool allowed,unsigned binding) {
        bool fire=armed&&armed==key&&key==binding&&allowed;
        if(armed==key||!allowed) Reset();
        return fire;
    }
};
}
