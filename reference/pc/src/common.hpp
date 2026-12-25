#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>
#include "esp.hpp"
#include "fishing.hpp"
#include "collect.hpp"
#include "loadlimit.hpp"
#include "collection_assist.hpp"
#include "uid_display.hpp"
#include "outfit.hpp"
#include "misc.hpp"
#include "auto_drop.hpp"
#include "auto_cook.hpp"
#include "card_esp.hpp"
#include "hotkeys.hpp"
#include "unstuck.hpp"
#include "dialogue.hpp"
#include "obfuscate.hpp"

namespace gm {
struct Vec3 { float x{}, y{}, z{}; };
inline bool ValidPosition(Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
        std::abs(p.x) <= 1000000.f && std::abs(p.y) <= 1000000.f && std::abs(p.z) <= 1000000.f;
}
template<class Read> Vec3 ReadPositionOrInvalid(Read read) {
    Vec3 position{};
    // Zero is a valid world position. A failed read must never become a nearby
    // target at the origin, even if the entity was valid immediately beforehand.
    if(!read(position)||!ValidPosition(position)) return {NAN,NAN,NAN};
    return position;
}
inline bool ValidScale(float v) { return std::isfinite(v) && v >= 0.f && v <= 10.f; }
enum class Action { SetScale, RestoreScale, Teleport, SavePosition, ReturnPosition, Retry, UnlockFps, RestoreFps, ApplyOutfit, RestoreOutfit, FlyStep, Unstuck };
struct Command { Action action{}; float scale{1}; Vec3 position{}; uint64_t playerGuid{}; uint32_t playerSerial{}; ULONGLONG issued{}; uint32_t outfitId{}; };
struct Snapshot {
    bool runtimeReady{}, playerReady{}, hasSaved{}, scaleChanged{};
    bool unstuckAvailable{},unstuckReady{};
    UnstuckResult unstuckResult{UnstuckResult::Idle};
    ULONGLONG unstuckNext{};
    bool fpsAvailable{}, fpsRequested{}, fpsUnlocked{}, fpsRestoring{};
    int targetFrameRate{}, vSyncCount{};
    std::string fpsError;
    float scale{1}, originalScale{1};
    Vec3 position{}, saved{};
    uint64_t playerGuid{};
    uint32_t playerSerial{};
    ULONGLONG heartbeat{};
    std::string status{"Waiting for game main thread..."};
    std::string error;
};
class SharedState {
    std::mutex mutex_;
    Snapshot snapshot_;
    std::deque<Command> commands_;
public:
    Snapshot Read() { std::lock_guard<std::mutex> l(mutex_); return snapshot_; }
    void Write(const Snapshot& s) { std::lock_guard<std::mutex> l(mutex_); snapshot_ = s; }
    bool Push(Command c) {
        std::lock_guard<std::mutex> l(mutex_);
        if (commands_.size() >= 16) return false;
        c.issued = GetTickCount64(); commands_.push_back(c); return true;
    }
    std::deque<Command> Drain() { std::lock_guard<std::mutex> l(mutex_); std::deque<Command> result; result.swap(commands_); return result; }
};
inline SharedState state;
// Deliberately session-only: bulk inventory actions never resume from saved settings.
inline std::atomic<bool> autoDropEnabled{false},autoDropReady{false};
inline std::atomic<unsigned> autoDropIntervalMs{AutoDropIntervalMinMs};
struct AutoDropStatus { std::string text; unsigned stacks{},observed{}; std::string inventory; };
inline std::mutex autoDropStatusMutex;
inline AutoDropStatus autoDropStatus;
inline AutoDropStatus ReadAutoDropStatus() { std::lock_guard<std::mutex> lock(autoDropStatusMutex); return autoDropStatus; }
inline void WriteAutoDropStatus(const AutoDropStatus& value) {
    std::lock_guard<std::mutex> lock(autoDropStatusMutex);
    auto previous=autoDropStatus.inventory;
    autoDropStatus=value;
    if(autoDropStatus.inventory.empty()) autoDropStatus.inventory=std::move(previous);
}
inline std::atomic<bool> menuVisible{true};
inline std::atomic<bool> zeroGravityEnabled{false},flightEnabled{false},miscReady{false};
inline std::atomic<bool> autoDialogueEnabled{false},skipDialogueEnabled{false};
inline std::atomic<unsigned> dialogueState{0}; // 0 deferred, 1 ready, 2 unavailable.
inline SharedDialogueSpace dialogueSpace;
inline std::atomic<bool> unlimitedBuildZoom{false};
inline std::atomic<unsigned> buildZoomState{0}; // 0 deferred, 1 ready, 2 unavailable.
inline std::atomic<bool> cardProbeEnabled{false};
inline std::atomic<unsigned> cardEspEpoch{0};
inline std::atomic<unsigned> cardProbeState{0},cardProbeSamples{0},cardProbeOtherEvents{0};
// Menu toggle hotkey (a Win32 virtual-key code). Captured in the window proct.
inline std::atomic<unsigned> menuHotkey{0x2D};        // VK_INSERT
inline std::atomic<bool> menuHotkeyCapturing{false};
inline std::atomic<bool> menuHotkeyCaptured{false};
inline std::atomic<unsigned> menuHotkeyCapturedValue{0};
inline std::atomic<unsigned> automationHotkey{VK_F6};
inline std::atomic<bool> automationHotkeyCapturing{false},automationHotkeyCaptured{false};
inline std::atomic<unsigned> automationHotkeyCapturedValue{0},automationToggleRequests{0};
inline std::atomic<unsigned> autoDropHotkey{0};
inline std::atomic<bool> autoDropHotkeyCapturing{false},autoDropHotkeyCaptured{false};
inline std::atomic<unsigned> autoDropHotkeyCapturedValue{0},autoDropToggleRequests{0};
inline std::atomic<bool> fpsUnlockActive{false};
inline std::atomic<HWND> gameWindow{nullptr};
inline std::atomic<bool> startupReady{false};
inline HMODULE selfModule{};
// Dynamic Win32 TLS also works when a manual mapper does not register static TLS.
inline DWORD threadStateIndex=TLS_OUT_OF_INDEXES;
enum ThreadFlag : uintptr_t { InRender=1, InPresent=2, OverlayRecording=4, InRuntime=8, InUidDisplay=16, InOutfit=32, InDialogue=128, InBuildZoomRestore=256, InBuildZoomPatch=512, InDialogueUi=1024 };
inline uintptr_t ThreadState() {
    return threadStateIndex==TLS_OUT_OF_INDEXES?0:reinterpret_cast<uintptr_t>(TlsGetValue(threadStateIndex));
}
inline bool HasThreadFlag(ThreadFlag flag) { return (ThreadState()&flag)!=0; }
inline bool SetThreadFlag(ThreadFlag flag,bool enabled) {
    if(threadStateIndex==TLS_OUT_OF_INDEXES) return false;
    uintptr_t bits=ThreadState(); bits=enabled?(bits|flag):(bits&~uintptr_t(flag));
    return TlsSetValue(threadStateIndex,reinterpret_cast<void*>(bits))!=FALSE;
}
struct ThreadScope {
    ThreadFlag flag; bool entered;
    explicit ThreadScope(ThreadFlag value):flag(value),entered(!HasThreadFlag(value)&&SetThreadFlag(value,true)){}
    ~ThreadScope(){if(entered) SetThreadFlag(flag,false);}
};
// Logging is disabled at compile time: no file or console output is produced,
// and OBFS(...) log literals are never evaluated, so their plaintext never
// enters process memory.
#define Log(...) ((void)0)
void RuntimeTick(); // Only the owning Unity window thread may call this.
void DrawPanel(const char* renderer);
bool InstallGraphicsHooks();
void LogGraphicsStatus();
}
