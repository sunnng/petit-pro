#include "common.hpp"
#include <cstdarg>
#include <cstdio>
#include <filesystem>

namespace gm {
void PumpDialogueInput() {
    static DialogueSpacePulse pulse;
    static DialogueKeyResult previous=DialogueKeyResult::Idle;
    auto request=dialogueSpace.Read();
    HWND window=gameWindow.load();
    bool allowed=window&&GetForegroundWindow()==window&&dialogueState==1&&
        (autoDialogueEnabled||skipDialogueEnabled)&&!menuVisible&&!menuHotkeyCapturing&&
        !automationHotkeyCapturing&&!autoDropHotkeyCapturing&&
        request.manualEpoch==collectionManualInputEpoch.load()&&
        !(GetAsyncKeyState(VK_LBUTTON)&0x8000)&&!(GetAsyncKeyState(VK_RBUTTON)&0x8000)&&
        !(GetAsyncKeyState(VK_CONTROL)&0x8000)&&!(GetAsyncKeyState(VK_MENU)&0x8000)&&
        !(GetAsyncKeyState(VK_SHIFT)&0x8000)&&!(GetAsyncKeyState(VK_LWIN)&0x8000)&&!(GetAsyncKeyState(VK_RWIN)&0x8000);
    auto send=[](bool release) {
        INPUT input{}; input.type=INPUT_KEYBOARD;
        input.ki.wScan=static_cast<WORD>(MapVirtualKeyW(VK_SPACE,MAPVK_VK_TO_VSC));
        input.ki.dwFlags=KEYEVENTF_SCANCODE|(release?KEYEVENTF_KEYUP:0);
        input.ki.dwExtraInfo=DialogueSpaceInputTag;
        return SendInput(1,&input,sizeof(input))==1;
    };
    auto result=pulse.Drive(GetTickCount64(),request,allowed,(GetAsyncKeyState(VK_SPACE)&0x8000)!=0,
        [&]{return send(false);},[&]{return send(true);});
    if(result==DialogueKeyResult::Pressed) Log("[DIALOGUE] v11 SPACE down; normal game input");
    if(result==DialogueKeyResult::Released) Log("[DIALOGUE] v11 SPACE up");
    if(result!=previous&&(result==DialogueKeyResult::PressFailed||result==DialogueKeyResult::ReleaseFailed))
        Log("[DIALOGUE] v11 SendInput failed: phase=%u Win32=%lu",unsigned(result),GetLastError());
    previous=result;
}
void PumpFishingInput() {
    static FishingMouseGuard guard;
    auto s=fishing.Read(); ULONGLONG now=GetTickCount64();
    HWND w=gameWindow.load(), foreground=GetForegroundWindow();
    bool fresh=s.observed&&now>=s.observed&&now-s.observed<=300;
    bool valid=autoReelEnabled&&!fishingInstantMode&&s.available&&fresh&&!menuVisible&&w&&foreground&&
        GetAncestor(w,GA_ROOT)==GetAncestor(foreground,GA_ROOT);
    bool wasHeld=guard.Held();
    auto send=[](DWORD flags) { INPUT input{}; input.type=INPUT_MOUSE; input.mi.dwFlags=flags; return SendInput(1,&input,sizeof(input))==1; };
    auto result=guard.Drive(now,s.generation,s.wantHold,valid,(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0,
        [&] { return send(MOUSEEVENTF_LEFTDOWN); },[&] { return send(MOUSEEVENTF_LEFTUP); });
    fishingMouseHeld=guard.Held();
    auto previous=fishingInputResult.exchange(result);
    if(!wasHeld&&guard.Held()) { ++fishingHoldsSent; Log("[FISH] Left mouse DOWN; auto reel #%u",fishingHoldsSent.load()); }
    if(wasHeld&&!guard.Held()) Log("[FISH] Left mouse UP; state=%s, foreground/stale/menu check=%d",s.stage.c_str(),valid);
    if(result!=previous&&result==FishInputResult::Manual) Log("[FISH] Manual left mouse already held; skipping this bite");
    if(result!=previous&&(result==FishInputResult::PressFailed||result==FishInputResult::ReleaseFailed))
        Log("[FISH] SendInput failed (%s), Win32=%lu",result==FishInputResult::PressFailed?"down":"up",GetLastError());
}
namespace {
std::mutex logMutex;
constexpr UINT TickMessage=WM_APP+0x641;
std::atomic<bool> tickPending{false};
HANDLE consoleOutput=INVALID_HANDLE_VALUE;
HANDLE instanceGuard{}; // Kept for the lifetime of the process, across copies of the DLL.
HMODULE audioSessionReference{};
// Logging switch: when false, Log() is a no-op (no ཉིན་དེབ.log, no console).
constexpr bool kLogEnabled = true;
void ReloadAudioSession() {
    // Explicitly requested: release ONE existing reference, then load System32.
    // Do not loop FreeLibrary: other references must remain owned by their callers.
    HMODULE existing=GetModuleHandleW(L"AudioSes.dll");
    if(existing) {
        Log("[INFO] AudioSes.dll: releasing one existing module reference (%p)",existing);
        if(!FreeLibrary(existing)) Log("[WARN] AudioSes.dll FreeLibrary failed: %lu",GetLastError());
        else Log("[OK] AudioSes.dll reference released; module still resident=%s",GetModuleHandleW(L"AudioSes.dll")?"yes":"no");
    } else Log("[INFO] AudioSes.dll is not loaded; loading it from System32");
    wchar_t systemPath[32768]{};
    UINT length=GetSystemDirectoryW(systemPath,static_cast<UINT>(std::size(systemPath)));
    if(!length||length>=std::size(systemPath)) { Log("[ERROR] Cannot resolve System32 for AudioSes.dll"); return; }
    std::filesystem::path audio=std::filesystem::path(systemPath)/L"AudioSes.dll";
    audioSessionReference=LoadLibraryExW(audio.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(audioSessionReference) Log("[OK] AudioSes.dll loaded from System32: module=%p",audioSessionReference);
    else Log("[ERROR] AudioSes.dll reload failed: Win32 error %lu",GetLastError());
}
DWORD InitializeConsole() {
    // Console allocation is disabled: the injector/loader owns the console and
    // the DLL logs only when kLogEnabled is true.
    return ERROR_SUCCESS;
}
}
#if 0
void Log(const char* format,...) {
    if(!kLogEnabled) return;
    char text[2048]{}; va_list args; va_start(args,format); vsnprintf_s(text,sizeof(text),_TRUNCATE,format,args); va_end(args);
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(selfModule,path,32768)) GetModuleFileNameW(nullptr,path,32768);
    auto file=std::filesystem::path(path).parent_path()/L"ཉིན་དེབ.log";
    std::lock_guard<std::mutex> lock(logMutex);
    SYSTEMTIME t{}; GetLocalTime(&t);
    char line[2304]{};
    sprintf_s(line,"%04u-%02u-%02u %02u:%02u:%02u [%lu] %s\n",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,GetCurrentThreadId(),text);
    if(consoleOutput!=INVALID_HANDLE_VALUE) {
        wchar_t wide[2304]{};
        int length=MultiByteToWideChar(CP_UTF8,0,line,-1,wide,static_cast<int>(std::size(wide)));
        if(length>1) { DWORD written{}; WriteConsoleW(consoleOutput,wide,static_cast<DWORD>(length-1),&written,nullptr); }
    }
    FILE* f{}; if(!_wfopen_s(&f,file.c_str(),L"a")) {
        fputs(line,f); fclose(f);
    }
}
#endif
LRESULT CALLBACK MessageHook(int code,WPARAM removed,LPARAM data) {
    if(code>=0&&removed==PM_REMOVE) {
        auto msg=reinterpret_cast<MSG*>(data);
        if(msg->message==TickMessage&&msg->hwnd==gameWindow.load()) {
            msg->message=WM_NULL; RuntimeTick(); tickPending=false;
        }
    }
    return CallNextHookEx(nullptr,code,removed,data);
}
static void VehLog(const char* text) {
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(selfModule,path,32768)) return;
    std::wstring p(path); auto pos=p.find_last_of(L'\\');
    if(pos!=std::wstring::npos) p.resize(pos+1); p+=L"veh.log";
    HANDLE h=CreateFileW(p.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h!=INVALID_HANDLE_VALUE) { DWORD w{}; WriteFile(h,text,(DWORD)strlen(text),&w,nullptr); CloseHandle(h); }
}
static LONG CALLBACK GmVeh(PEXCEPTION_POINTERS info) {
    auto* r=info->ExceptionRecord; char text[512]{};
    sprintf_s(text,"[VEH] code=%08lX addr=%p tid=%lu info=%p/%p\n",(unsigned long)r->ExceptionCode,r->ExceptionAddress,
        GetCurrentThreadId(),(void*)r->ExceptionInformation[0],(void*)r->ExceptionInformation[1]);
    VehLog(text);
    void* frames[32]{};
    USHORT n=RtlCaptureStackBackTrace(0,32,frames,nullptr);
    char line[1024]{}; int at=0;
    for(USHORT i=0;i<n;i++) {
        int left=(int)sizeof(line)-at;
        if(left<16) break;
        uintptr_t f=(uintptr_t)frames[i], base=(uintptr_t)selfModule;
        int w;
        if(base&&f>=base&&f<base+0x800000)
            w=snprintf(line+at,left," rva=%llX",(unsigned long long)(f-base));
        else
            w=snprintf(line+at,left," adr=%llX",(unsigned long long)f);
        if(w<0||w>=left) break;
        at+=w;
    }
    if(at<(int)sizeof(line)-2) { line[at++]='\n'; line[at]=0; VehLog(line); }
    return EXCEPTION_CONTINUE_SEARCH;
}
BOOL CALLBACK FindWindow(HWND window,LPARAM) {
    DWORD pid{}; GetWindowThreadProcessId(window,&pid);
    if(pid!=GetCurrentProcessId()||GetWindow(window,GW_OWNER)) return TRUE;
    wchar_t name[128]{}; GetClassNameW(window,name,128);
    if(wcscmp(name,L"UnityWndClass")&&wcscmp(name,L"GmRenderHarness")) return TRUE;
    gameWindow=window; return FALSE;
}
DWORD WINAPI Worker(void*) {
    wchar_t guardName[96]{}; swprintf_s(guardName,L"Local\\ཁྱོད་ཀྱི་ངོ་བོ-%lu",GetCurrentProcessId());
    HANDLE guard=CreateMutexW(nullptr,FALSE,guardName);
    DWORD guardError=GetLastError();
    if(!guard||guardError==ERROR_ALREADY_EXISTS) {
        if(guard) CloseHandle(guard);
        if(guard) Log("[WARN] Duplicate DLL initialization blocked in PID=%lu, module=%p; restart game before replacing an active DLL",GetCurrentProcessId(),selfModule);
        else Log("[ERROR] Cannot create process instance guard: Win32 error %lu",guardError);
        return 0;
    }
    instanceGuard=guard;
    DWORD consoleError=InitializeConsole();
    Log("[OK] DLL injected. ཁྱོད་ཀྱི་སྲུང་སྐྱོབ loaded in PID=%lu, module=%p, build=%s %s",GetCurrentProcessId(),selfModule,__DATE__,__TIME__);
    if(consoleError) Log("[WARN] Console unavailable (Win32 error %lu); continuing with ཉིན་དེབ.log",consoleError);
    else Log("[OK] Status console ready; output is also saved to ཉིན་དེབ.log");
    threadStateIndex=TlsAlloc();
    if(threadStateIndex==TLS_OUT_OF_INDEXES) { Log("[ERROR] TlsAlloc failed; initialization stopped"); return 1; }
    Log("[OK] Dynamic TLS ready: slot=%lu (Manual Map compatible reentrancy guards)",threadStateIndex);
    ReloadAudioSession();
    // Pin the module. Hot unloading while DXGI/Win32 callbacks are active is unsafe.
    HMODULE pinned{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&Worker),&pinned))
        Log("[INFO] Module is not registered with the Windows loader (Manual Map); injector controls its lifetime");
    Log("GMTool starting, PID=%lu; Insert toggles panel",GetCurrentProcessId());
    bool installed=InstallGraphicsHooks(); startupReady=true;
    Log("[DBG] hooks returned=%d",int(installed));
    wchar_t eventName[96]{}; swprintf_s(eventName,L"Local\\ཁྱོད་ཀྱི་གྲ་སྒྲིག-%lu",GetCurrentProcessId());
    HANDLE ready=OpenEventW(EVENT_MODIFY_STATE,FALSE,eventName);
    Log("[DBG] readyEvent=%p err=%lu",ready,GetLastError());
    if(ready) { SetEvent(ready); CloseHandle(ready); }
    Log("[DBG] event set");
    if(!installed) { Log("Graphics hooks failed. No runtime commands will execute."); return 1; }
    Log("[INFO] Graphics hooks ready. Waiting for the game window and IL2CPP runtime...");
    HHOOK hook{}; HWND hookedWindow{};
    DWORD lastHookError{};
    ULONGLONG nextStatus=GetTickCount64()+10000;
    for(;;) {
        HWND w=gameWindow.load();
        if(!w||!IsWindow(w)) { gameWindow=nullptr; EnumWindows(FindWindow,0); w=gameWindow.load(); }
        if(w&&w!=hookedWindow) {
            tickPending=false;
            if(hook) UnhookWindowsHookEx(hook);
            DWORD thread=GetWindowThreadProcessId(w,nullptr);
            hook=SetWindowsHookExW(WH_GETMESSAGE,MessageHook,nullptr,thread);
            hookedWindow=hook?w:nullptr;
            if(hook) {
                lastHookError=0; wchar_t className[128]{}; GetClassNameW(w,className,128);
                Log("Main-thread command dispatcher attached: TID=%lu, HWND=%p, class=%ls",thread,w,className);
            }
            else {
                DWORD error=GetLastError();
                if(error!=lastHookError) Log("[ERROR] Main-thread dispatcher hook failed: Win32 error %lu",error);
                lastHookError=error;
            }
        }
        PumpFishingInput(); // Releases even if the Unity/main thread stops responding.
        PumpDialogueInput(); // Independent key-up even when the Unity UI stops updating.
        if(w&&hook&&!tickPending.exchange(true)) {
            if(!PostMessageW(w,TickMessage,0,0)) tickPending=false;
        }
        if(GetTickCount64()>=nextStatus) {
            nextStatus=GetTickCount64()+10000; LogGraphicsStatus();
            auto s=state.Read();
            if(!s.heartbeat) Log("[WAIT] No main-thread heartbeat yet; window=%p, messageHook=%p",w,hook);
            else if(!s.runtimeReady) Log("[WAIT] IL2CPP not ready: %s",s.error.empty()?s.status.c_str():s.error.c_str());
        }
        Sleep(esp.Settings().mask?8:50);
    }
}
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH) {
        static LONG started{};
        if(InterlockedCompareExchange(&started,1,0)!=0) return TRUE;
        gm::selfModule=instance; DisableThreadLibraryCalls(instance);
        HANDLE thread=CreateThread(nullptr,0,gm::Worker,nullptr,0,nullptr);
        if(thread) CloseHandle(thread);
    }
    return TRUE;
}
