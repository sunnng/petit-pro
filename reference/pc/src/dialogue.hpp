#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <mutex>
namespace gm {
// These are the only additional native exports used by the UI observer. Keep
// the dependency list testable against the project's actual resolver table.
inline constexpr const char* DialogueUiNativeApis[]={
    "il2cpp_string_length","il2cpp_string_chars","il2cpp_string_new_utf16"
};
inline constexpr uintptr_t DialogueSpaceInputTag=0x495249534449414Cull;
struct DialogueSpaceRequest { uint64_t observed{},sequence{}; bool ready{}; uint64_t manualEpoch{}; };
inline bool DialogueOwnSpace(unsigned key,uintptr_t extra) { return key==0x20&&extra==DialogueSpaceInputTag; }
class SharedDialogueSpace {
    std::mutex mutex_; DialogueSpaceRequest value_;
public:
    DialogueSpaceRequest Read() { std::lock_guard<std::mutex> lock(mutex_); return value_; }
    void Write(DialogueSpaceRequest value) { std::lock_guard<std::mutex> lock(mutex_); value_=value; }
};
enum class DialogueKeyResult { Idle,Pressed,Released,Manual,PressFailed,ReleaseFailed };
class DialogueSpacePulse {
    uint64_t consumed_{},pressed_{}; bool held_{};
public:
    bool Held() const { return held_; }
    template<class Down,class Up>
    DialogueKeyResult Drive(uint64_t now,DialogueSpaceRequest request,bool allowed,bool physical,Down down,Up up) {
        bool fresh=request.ready&&request.observed&&now>=request.observed&&now-request.observed<=250;
        if(held_) {
            if(allowed&&fresh&&now>=pressed_&&now-pressed_<60) return DialogueKeyResult::Idle;
            if(!up()) return DialogueKeyResult::ReleaseFailed;
            held_=false; return DialogueKeyResult::Released;
        }
        if(!request.sequence||request.sequence==consumed_) return DialogueKeyResult::Idle;
        consumed_=request.sequence; // Never queue an input through a focus/menu change.
        if(!allowed||!fresh) return DialogueKeyResult::Idle;
        if(physical) return DialogueKeyResult::Manual;
        if(!down()) return DialogueKeyResult::PressFailed;
        held_=true; pressed_=now; return DialogueKeyResult::Pressed;
    }
};
// Dialogue can be the first optional feature enabled in a fresh process.
// Do not rely on the appearance panel having initialized this shared API.
template<class Api,class Resolve,class Validate>
bool PrepareDialogueMetadata(Api& api,Resolve resolve,Validate executable) {
    auto getType=api.classGetType;
    if(!getType) getType=reinterpret_cast<decltype(getType)>(resolve("il2cpp_class_get_type"));
    if(!getType||!executable(reinterpret_cast<void*>(getType))) {
        api.classGetType=nullptr;
        return false;
    }
    api.classGetType=getType;
    return true;
}
enum class DialogueMode { Off, Auto, Skip };
inline DialogueMode SelectDialogueMode(bool automatic,bool skip,bool authorized,bool menu,bool foreground) {
    if(!authorized||menu||!foreground) return DialogueMode::Off;
    return skip?DialogueMode::Skip:automatic?DialogueMode::Auto:DialogueMode::Off;
}
inline bool DialoguePageName(std::u16string name) {
    for(auto& c:name) if(c>=u'A'&&c<=u'Z') c+=u'a'-u'A';
    return name==u"dialogpage"||name==u"dialogpage(clone)"||
        name==u"uidialogpage"||name==u"uidialogpage(clone)";
}
// Repeated normal key presses, not a held key. No line/choice state is needed.
class DialogueSpaceRepeater {
    uint64_t next_{},sequence_{},activeSequence_{}; DialogueMode mode_=DialogueMode::Off;
public:
    void Reset() { next_=activeSequence_=0; mode_=DialogueMode::Off; } // sequence_ stays monotonic.
    DialogueSpaceRequest Observe(uint64_t now,bool pageActive,DialogueMode mode,uint64_t epoch) {
        DialogueSpaceRequest request{now,activeSequence_,false,epoch};
        if(!pageActive||mode==DialogueMode::Off) { Reset(); return request; }
        uint64_t interval=mode==DialogueMode::Skip?250:500;
        if(mode_!=mode) { mode_=mode; next_=now+interval; activeSequence_=request.sequence=0; }
        request.ready=true; // Refresh held-key validity between consecutive pulses.
        if(now>=next_) { activeSequence_=request.sequence=++sequence_; next_=now+interval; }
        return request;
    }
};
}
