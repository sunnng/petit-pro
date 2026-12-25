#include "common.hpp"
#include "menu_ui.hpp"
#include "imgui.h"
#include "frog_icon.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx12.h"
#include "backends/imgui_impl_dx11.h"
#include "MinHook.h"
#include <d3d12.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <map>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <imm.h>
#pragma comment(lib,"imm32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
using Microsoft::WRL::ComPtr;
namespace gm { namespace {
using PresentFn=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT);
using Present1Fn=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*,UINT,UINT,const DXGI_PRESENT_PARAMETERS*);
using ResizeFn=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT,UINT,DXGI_FORMAT,UINT);
using Resize1Fn=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*,UINT,UINT,UINT,DXGI_FORMAT,UINT,const UINT*,IUnknown* const*);
using CreateFn=HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*,IUnknown*,DXGI_SWAP_CHAIN_DESC*,IDXGISwapChain**);
using CreateHwndFn=HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*,IUnknown*,HWND,const DXGI_SWAP_CHAIN_DESC1*,const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,IDXGIOutput*,IDXGISwapChain1**);
using ExecuteFn=void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*,UINT,ID3D12CommandList* const*);
using BarrierFn=void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*,UINT,const D3D12_RESOURCE_BARRIER*);
using ResetListFn=HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*,ID3D12CommandAllocator*,ID3D12PipelineState*);
PresentFn originalPresent{},originalPresentAlt{};
Present1Fn originalPresent1{};
ResizeFn originalResize{},originalResizeAlt{};
Resize1Fn originalResize1{};
CreateFn originalCreate{};
CreateHwndFn originalCreateHwnd{};
ExecuteFn originalExecute{}; BarrierFn originalBarrier{}; ResetListFn originalResetList{};
std::recursive_mutex graphicsMutex;
// Protected by graphicsMutex. Keep this raised across the native resize call,
// without holding our mutex while DXGI may synchronously send window messages.
unsigned resizeDepth{};
std::map<void*,ComPtr<ID3D12CommandQueue>> queues;
// Late injection: identify the real presentation queue by commands that transition
// an actual target backbuffer. Never use "the first DIRECT queue on the device".
void* observedSwap{};
std::atomic<bool> discoveryActive{false};
std::atomic<uint64_t> presents{0};
std::atomic<bool> overlayActive{false};
std::atomic<bool> installingGraphics{false};
void* lastPresentedSwap{};
std::vector<ID3D12Resource*> observedBuffers; // No persistent refs: ResizeBuffers must remain possible.
std::map<ID3D12CommandList*,bool> observedLists;
std::vector<void*> hooks;
struct Frame { ComPtr<ID3D12CommandAllocator> allocator; UINT64 fence{}; };
struct Renderer {
    void* identity{}; HWND window{}; WNDPROC oldProc{};
    ImGuiContext* context{};
    bool win32{}, backend{}, broken{};
    int version{}; UINT count{},frameNumber{};
    ComPtr<ID3D12Device> device12; ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12DescriptorHeap> rtvHeap,srvHeap;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence; HANDLE fenceEvent{}; UINT64 nextFence{};
    std::vector<Frame> frames;
    std::vector<ComPtr<ID3D12Resource>> targets12;
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
    ComPtr<ID3D11Device> device11; ComPtr<ID3D11DeviceContext> context11;
    ComPtr<ID3D11RenderTargetView> target11;
    ComPtr<ID3D11ShaderResourceView> frogSrv;
} renderer;
void Check(HRESULT hr,const char* what) {
    if(FAILED(hr)) { char text[256]; sprintf_s(text,"%s failed (0x%08lX)",what,hr); throw std::runtime_error(text); }
}
void* Identity(IUnknown* object) { ComPtr<IUnknown> id; return SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&id)))?id.Get():nullptr; }
LRESULT CALLBACK WindowProc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if((msg==WM_KEYDOWN||msg==WM_KEYUP)&&DialogueOwnSpace(unsigned(wp),static_cast<uintptr_t>(GetMessageExtraInfo()))) {
        WNDPROC original{};
        { std::lock_guard<std::recursive_mutex> lock(graphicsMutex); original=renderer.oldProc; }
        // A dialogue pulse must reach the game's normal input, never Chion's
        // flight action, a user-configured hotkey, or hotkey-capture UI.
        if(msg==WM_KEYDOWN&&(menuVisible||GetForegroundWindow()!=w)) return 0;
        return original?CallWindowProcW(original,w,msg,wp,lp):DefWindowProcW(w,msg,wp,lp);
    }
    static ToggleHotkey automationKey,dropKey;
    static bool composing{};
    WNDPROC original{}; bool consume=false;
    {
        std::lock_guard<std::recursive_mutex> lock(graphicsMutex);
        original=renderer.oldProc;
        if(w==renderer.window) {
            if(msg==WM_KILLFOCUS||(msg==WM_ACTIVATEAPP&&!wp)) {
                automationKey.Reset(); dropKey.Reset(); composing=false;
                automationHotkeyCapturing=false; menuHotkeyCapturing=false; autoDropHotkeyCapturing=false;
            }
            if(msg==WM_IME_STARTCOMPOSITION) { composing=true; automationKey.Reset(); dropKey.Reset(); }
            if(msg==WM_IME_ENDCOMPOSITION) composing=false;
            const bool capturing=menuHotkeyCapturing||automationHotkeyCapturing||autoDropHotkeyCapturing;
            if(renderer.context) ImGui::SetCurrentContext(renderer.context);
            const bool textInput=renderer.context&&menuVisible&&ImGui::GetIO().WantTextInput;
            const bool allowed=GetForegroundWindow()==w&&!capturing&&!composing&&!textInput&&
                !(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000)&&
                !(GetKeyState(VK_SHIFT)&0x8000)&&!(GetKeyState(VK_LWIN)&0x8000)&&!(GetKeyState(VK_RWIN)&0x8000);
            unsigned binding=automationHotkey.load();
            unsigned dropBinding=autoDropHotkey.load();
            if(!BindableFeatureKey(binding,menuHotkey.load(),dropBinding)) binding=0;
            if(!BindableFeatureKey(dropBinding,menuHotkey.load(),automationHotkey.load())) dropBinding=0;
            if(!allowed) { automationKey.Reset(); dropKey.Reset(); }
            if(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN) {
                if(capturing) { automationKey.Reset(); dropKey.Reset(); return 0; }
                if(automationKey.Down(unsigned(wp),(lp&(LPARAM(1)<<30))!=0,allowed,binding)) return 0;
                if(dropKey.Down(unsigned(wp),(lp&(LPARAM(1)<<30))!=0,allowed,dropBinding)) return 0;
            }
            if((msg==WM_KEYUP||msg==WM_SYSKEYUP)&&automationKey.Up(unsigned(wp),allowed,binding)) {
                ++automationToggleRequests; return 0;
            }
            if((msg==WM_KEYUP||msg==WM_SYSKEYUP)&&dropKey.Up(unsigned(wp),allowed,dropBinding)) {
                ++autoDropToggleRequests; return 0;
            }
        }
        if(w==renderer.window&&(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN)) {
            const bool foreground=GetForegroundWindow()==w;
            const int step=FlightKeyStep(unsigned(wp),(lp&(LPARAM(1)<<30))!=0,
                flightEnabled.load()&&miscReady.load(),menuVisible.load(),foreground,
                menuHotkeyCapturing.load()||automationHotkeyCapturing.load()||autoDropHotkeyCapturing.load()||wp==menuHotkey.load());
            if(step) {
                auto current=state.Read();
                if(current.playerReady&&current.heartbeat&&GetTickCount64()-current.heartbeat<1000) {
                    Command command; command.action=Action::FlyStep; command.scale=float(step);
                    command.playerGuid=current.playerGuid; command.playerSerial=current.playerSerial;
                    state.Push(command);
                }
            }
            // Do not also send a normal jump/crouch, including repeated keydowns.
            if(flightEnabled&&miscReady&&!menuVisible&&foreground&&!menuHotkeyCapturing&&!automationHotkeyCapturing&&!autoDropHotkeyCapturing&&wp!=menuHotkey.load()&&
                (wp==VK_SPACE||wp==VK_CONTROL||wp==VK_LCONTROL||wp==VK_RCONTROL)) return 0;
        }
        if(w==renderer.window&&(msg==WM_KEYUP||msg==WM_SYSKEYUP)) {
            if(autoDropHotkeyCapturing.load()) {
                if(wp!=VK_ESCAPE) {
                    autoDropHotkeyCapturedValue=unsigned(wp); autoDropHotkeyCaptured=true;
                }
                autoDropHotkeyCapturing=false; return 0;
            }
            if(automationHotkeyCapturing.load()) {
                if(wp!=VK_ESCAPE) {
                    automationHotkeyCapturedValue=unsigned(wp); automationHotkeyCaptured=true;
                }
                automationHotkeyCapturing=false; return 0;
            }
            // Hotkey capture: the next released key becomes the menu toggle.
            if(menuHotkeyCapturing.load()) {
                if(wp!=VK_ESCAPE) {
                    menuHotkeyCapturedValue=unsigned(wp);
                    menuHotkeyCaptured=true;
                }
                menuHotkeyCapturing=false;
                return 0;
            }
            if(wp==menuHotkey.load()) { menuVisible=!menuVisible.load(); return 0; }
        }
        if(renderer.context&&w==renderer.window) {
            ImGui::SetCurrentContext(renderer.context);
            if(menuVisible) {
                // This ImGui build's Win32 backend has no IME support, so the
                // composed string of a Chinese IME is fed to ImGui here.
                if(msg==WM_IME_COMPOSITION&&(lp&GCS_RESULTSTR)&&ImGui::GetIO().WantTextInput) {
                    HIMC imc=ImmGetContext(w);
                    if(imc) {
                        LONG bytes=ImmGetCompositionStringW(imc,GCS_RESULTSTR,nullptr,0);
                        if(bytes>0) {
                            std::wstring text(size_t(bytes)/sizeof(wchar_t),L'\0');
                            if(ImmGetCompositionStringW(imc,GCS_RESULTSTR,text.data(),bytes)==bytes) {
                                int need=WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
                                if(need>0) {
                                    std::string utf8(size_t(need),'\0');
                                    WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),utf8.data(),need,nullptr,nullptr);
                                    ImGui::GetIO().AddInputCharactersUTF8(utf8.c_str());
                                }
                            }
                        }
                        ImmReleaseContext(w,imc);
                    }
                    return 0;
                }
                ImGui_ImplWin32_WndProcHandler(w,msg,wp,lp);
                consume=(msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)||(msg>=WM_KEYFIRST&&msg<=WM_KEYLAST);
                if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT) { SetCursor(LoadCursorW(nullptr,IDC_ARROW)); return TRUE; }
            }
        }
    }
    if(consume) return 0;
    if(!menuVisible&&(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN||msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN||
        msg==WM_MBUTTONDOWN||msg==WM_XBUTTONDOWN)) ++collectionManualInputEpoch;
    return original?CallWindowProcW(original,w,msg,wp,lp):DefWindowProcW(w,msg,wp,lp);
}
bool WaitFence(UINT64 value) {
    if(!value||renderer.fence->GetCompletedValue()>=value) return true;
    if(FAILED(renderer.fence->SetEventOnCompletion(value,renderer.fenceEvent))) return false;
    return WaitForSingleObject(renderer.fenceEvent,2000)==WAIT_OBJECT_0;
}
bool ResetRenderer() {
    if(renderer.version==12&&renderer.fence&&!WaitFence(renderer.nextFence)) {
        renderer.broken=true; Log("DX12 fence wait timed out; overlay disabled to avoid reusing GPU resources"); return false;
    }
    if(renderer.context) {
        ImGui::SetCurrentContext(renderer.context);
        if(renderer.backend) { if(renderer.version==12) ImGui_ImplDX12_Shutdown(); else ImGui_ImplDX11_Shutdown(); }
        if(renderer.win32) ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(renderer.context);
    }
    if(renderer.oldProc&&IsWindow(renderer.window)) {
        if(reinterpret_cast<WNDPROC>(GetWindowLongPtrW(renderer.window,GWLP_WNDPROC))==WindowProc)
            SetWindowLongPtrW(renderer.window,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(renderer.oldProc));
    }
    if(renderer.fenceEvent) CloseHandle(renderer.fenceEvent);
    renderer=Renderer{}; ui::FrogTexture=0;
    overlayActive=false;
    return true;
}
DXGI_FORMAT RtvFormat(DXGI_FORMAT format) {
    if(format==DXGI_FORMAT_R8G8B8A8_TYPELESS) return DXGI_FORMAT_R8G8B8A8_UNORM;
    if(format==DXGI_FORMAT_B8G8R8A8_TYPELESS) return DXGI_FORMAT_B8G8R8A8_UNORM;
    return format;
}
bool InitRenderer(IDXGISwapChain* swap) {
    DXGI_SWAP_CHAIN_DESC desc{}; Check(swap->GetDesc(&desc),"Swapchain descriptor");
    HWND target=gameWindow.load();
    if(target&&desc.OutputWindow&&target!=desc.OutputWindow&&
       GetAncestor(desc.OutputWindow,GA_ROOT)==GetAncestor(target,GA_ROOT)) {
        DWORD pid{}; GetWindowThreadProcessId(desc.OutputWindow,&pid);
        if(pid==GetCurrentProcessId()) {
            target=desc.OutputWindow; gameWindow=target;
            Log("[DXGI] Selected the actual presentation child window: %p",target);
        }
    }
    if(!target||target!=desc.OutputWindow) return false;
    renderer.identity=Identity(swap); renderer.window=target; renderer.count=desc.BufferCount;
    if(renderer.count<1||renderer.count>8) throw std::runtime_error("Unsupported swapchain buffer count");
    if(SUCCEEDED(swap->GetDevice(IID_PPV_ARGS(&renderer.device12)))) {
        renderer.version=12;
        auto entry=queues.find(renderer.identity);
        if(entry==queues.end()) {
            if(observedSwap!=renderer.identity) {
                observedSwap=renderer.identity; observedBuffers.clear(); observedLists.clear();
                for(UINT i=0;i<desc.BufferCount;++i) {
                    ComPtr<ID3D12Resource> buffer;
                    Check(swap->GetBuffer(i,IID_PPV_ARGS(&buffer)),"Observe backbuffer");
                    observedBuffers.push_back(buffer.Get());
                }
                discoveryActive=true;
                Log("DX12 detected: waiting for a command queue that transitions this swapchain's backbuffers (late injection)");
            }
            renderer=Renderer{}; return false;
        }
        renderer.queue=entry->second;
        ComPtr<ID3D12Device> queueDevice; Check(renderer.queue->GetDevice(IID_PPV_ARGS(&queueDevice)),"Queue device");
        if(Identity(queueDevice.Get())!=Identity(renderer.device12.Get())) throw std::runtime_error("Swapchain/queue device mismatch");
        auto d=renderer.device12.Get();
        D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors=renderer.count;
        Check(d->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&renderer.rtvHeap)),"RTV heap");
        hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors=1; hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        Check(d->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&renderer.srvHeap)),"SRV heap");
        renderer.frames.resize(renderer.count); renderer.targets12.resize(renderer.count); renderer.rtvs.resize(renderer.count);
        auto handle=renderer.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        UINT increment=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        for(UINT i=0;i<renderer.count;++i) {
            Check(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&renderer.frames[i].allocator)),"Command allocator");
            Check(swap->GetBuffer(i,IID_PPV_ARGS(&renderer.targets12[i])),"Backbuffer");
            renderer.rtvs[i]=handle;
            D3D12_RENDER_TARGET_VIEW_DESC rd{}; rd.Format=RtvFormat(desc.BufferDesc.Format); rd.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
            d->CreateRenderTargetView(renderer.targets12[i].Get(),&rd,handle); handle.ptr+=increment;
        }
        Check(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,renderer.frames[0].allocator.Get(),nullptr,IID_PPV_ARGS(&renderer.list)),"Command list");
        Check(renderer.list->Close(),"Close initial list");
        Check(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&renderer.fence)),"Fence");
        renderer.fenceEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!renderer.fenceEvent) throw std::runtime_error("Fence event creation failed");
    } else {
        Check(swap->GetDevice(IID_PPV_ARGS(&renderer.device11)),"D3D11/D3D12 device query"); renderer.version=11;
        renderer.device11->GetImmediateContext(&renderer.context11);
        ComPtr<ID3D11Texture2D> buffer; Check(swap->GetBuffer(0,IID_PPV_ARGS(&buffer)),"D3D11 backbuffer");
        Check(renderer.device11->CreateRenderTargetView(buffer.Get(),nullptr,&renderer.target11),"D3D11 RTV");
    }
    IMGUI_CHECKVERSION(); renderer.context=ImGui::CreateContext();
    auto& io=ImGui::GetIO(); io.IniFilename=nullptr; io.LogFilename=nullptr;
    io.ConfigFlags=ImGuiConfigFlags_NavEnableKeyboard;
    if(!ui::LoadFonts()) Log("[UI] CJK fonts unavailable; install Windows Chinese/Japanese/Korean supplemental fonts");
    ui::ApplyTheme();
    renderer.win32=ImGui_ImplWin32_Init(target); if(!renderer.win32) throw std::runtime_error("ImGui Win32 init failed");
    if(renderer.version==12) {
        ImGui_ImplDX12_InitInfo info{}; info.Device=renderer.device12.Get(); info.CommandQueue=renderer.queue.Get();
        info.NumFramesInFlight=renderer.count; info.RTVFormat=RtvFormat(desc.BufferDesc.Format);
        info.SrvDescriptorHeap=renderer.srvHeap.Get();
        info.SrvDescriptorAllocFn=[](ImGui_ImplDX12_InitInfo* i,D3D12_CPU_DESCRIPTOR_HANDLE* c,D3D12_GPU_DESCRIPTOR_HANDLE* g) {
            *c=i->SrvDescriptorHeap->GetCPUDescriptorHandleForHeapStart(); *g=i->SrvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
        };
        info.SrvDescriptorFreeFn=[](ImGui_ImplDX12_InitInfo*,D3D12_CPU_DESCRIPTOR_HANDLE,D3D12_GPU_DESCRIPTOR_HANDLE){};
        renderer.backend=ImGui_ImplDX12_Init(&info);
    } else renderer.backend=ImGui_ImplDX11_Init(renderer.device11.Get(),renderer.context11.Get());
    if(!renderer.backend) throw std::runtime_error("ImGui renderer init failed");
    if(renderer.version==11&&renderer.device11) {
        D3D11_TEXTURE2D_DESC td{}; td.Width=kFrogIconSize; td.Height=kFrogIconSize; td.MipLevels=1; td.ArraySize=1;
        td.Format=DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count=1; td.Usage=D3D11_USAGE_IMMUTABLE;
        td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd{}; sd.pSysMem=kFrogIconRgba; sd.SysMemPitch=kFrogIconSize*4;
        ComPtr<ID3D11Texture2D> tex;
        if(SUCCEEDED(renderer.device11->CreateTexture2D(&td,&sd,&tex))&&
           SUCCEEDED(renderer.device11->CreateShaderResourceView(tex.Get(),nullptr,&renderer.frogSrv))) {
            ui::FrogTexture=(ImTextureID)renderer.frogSrv.Get();
        }
    }
    SetLastError(0); renderer.oldProc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(target,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(WindowProc)));
    if(!renderer.oldProc) throw std::runtime_error("Window subclass failed");
    Log("Overlay active: Direct3D %d, buffers=%u, format=%u, HWND=%p",renderer.version,renderer.count,desc.BufferDesc.Format,target);
    overlayActive=true;
    return true;
}
void Render(IDXGISwapChain* swap,UINT flags) {
    if(flags&DXGI_PRESENT_TEST) return;
    ++presents;
    ThreadScope renderScope(InRender); if(!renderScope.entered) return;
    std::lock_guard<std::recursive_mutex> lock(graphicsMutex);
    try {
        if(resizeDepth||renderer.broken) return;
        void* id=Identity(swap);
        if(lastPresentedSwap!=id) {
            lastPresentedSwap=id; DXGI_SWAP_CHAIN_DESC description{};
            HRESULT hr=swap->GetDesc(&description);
            wchar_t name[128]{}; if(SUCCEEDED(hr)) GetClassNameW(description.OutputWindow,name,128);
            Log("[DXGI] Real Present observed: swap=%p, HWND=%p, selected=%p, class=%ls, GetDesc=0x%08lX",
                id,description.OutputWindow,gameWindow.load(),name,hr);
        }
        if(renderer.context&&renderer.identity!=id) {
            DXGI_SWAP_CHAIN_DESC desc{};
            if(FAILED(swap->GetDesc(&desc))||desc.OutputWindow!=gameWindow.load()||!ResetRenderer()) return;
        }
        if(!renderer.context&&!InitRenderer(swap)) return;
        ImGui::SetCurrentContext(renderer.context);
        Frame* frame{};
        if(renderer.version==12) {
            frame=&renderer.frames[renderer.frameNumber++%renderer.count];
            if(!WaitFence(frame->fence)) throw std::runtime_error("GPU frame fence timed out");
            ImGui_ImplDX12_NewFrame();
        } else ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        {
            // The game window normally has no IME context, so an external Chinese
            // IME never produces composition messages. Associate one while a text
            // field wants input, then restore the previous context on exit.
            auto& io=ImGui::GetIO();
            static bool imeActive{};
            static HIMC imePrevious{}, imeOwn{};
            const bool want=menuVisible.load()&&io.WantTextInput&&renderer.window;
            static HKL layoutPrevious{};
            if(want&&!imeActive) {
                if(!imeOwn) imeOwn=ImmCreateContext();
                if(imeOwn) {
                    imePrevious=ImmAssociateContext(renderer.window,imeOwn);
                    imeActive=true;
                    // The game runs with an English keyboard layout, so a fresh IME
                    // context would stay in direct-input mode. Switch the thread to
                    // an installed Chinese layout while a text field is focused.
                    layoutPrevious=GetKeyboardLayout(0);
                    HKL list[32]{}; int count=GetKeyboardLayoutList(32,list);
                    for(int i=0;i<count;++i) {
                        if((LOWORD(reinterpret_cast<UINT_PTR>(list[i]))!=0x0804)&&
                           (LOWORD(reinterpret_cast<UINT_PTR>(list[i]))!=0x0404)) continue;
                        if(ActivateKeyboardLayout(list[i],0)) {
                            Log("[UI] IME keyboard layout switched to 0x%04X",LOWORD(reinterpret_cast<UINT_PTR>(list[i])));
                        }
                        break;
                    }
                    Log("[UI] IME context associated for text input");
                }
            } else if(!want&&imeActive) {
                ImmAssociateContext(renderer.window,imePrevious);
                imePrevious=nullptr; imeActive=false;
                if(layoutPrevious) { ActivateKeyboardLayout(layoutPrevious,0); layoutPrevious=nullptr; }
                Log("[UI] IME context restored");
            }
        }
        ImGui::GetIO().MouseDrawCursor=menuVisible;
        DrawPanel(renderer.version==12?"Direct3D 12":"Direct3D 11");
        ImGui::Render();
        if(renderer.version==12) {
            ComPtr<IDXGISwapChain3> s3; Check(swap->QueryInterface(IID_PPV_ARGS(&s3)),"Swapchain3");
            UINT index=s3->GetCurrentBackBufferIndex(); if(index>=renderer.count) throw std::runtime_error("Backbuffer index out of range");
            Check(frame->allocator->Reset(),"Allocator reset");
            Check(renderer.list->Reset(frame->allocator.Get(),nullptr),"Command list reset");
            if(!SetThreadFlag(OverlayRecording,true)) throw std::runtime_error("Cannot set rendering TLS guard");
            D3D12_RESOURCE_BARRIER barrier{}; barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource=renderer.targets12[index].Get(); barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
            renderer.list->ResourceBarrier(1,&barrier);
            renderer.list->OMSetRenderTargets(1,&renderer.rtvs[index],FALSE,nullptr);
            ID3D12DescriptorHeap* heaps[]={renderer.srvHeap.Get()}; renderer.list->SetDescriptorHeaps(1,heaps);
            ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(),renderer.list.Get());
            std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter); renderer.list->ResourceBarrier(1,&barrier);
            Check(renderer.list->Close(),"Command list close");
            ID3D12CommandList* lists[]={renderer.list.Get()}; renderer.queue->ExecuteCommandLists(1,lists);
            UINT64 value=renderer.nextFence+1; Check(renderer.queue->Signal(renderer.fence.Get(),value),"Queue signal");
            renderer.nextFence=value; frame->fence=value;
            SetThreadFlag(OverlayRecording,false);
        } else {
            ID3D11RenderTargetView* old[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{}; ID3D11DepthStencilView* depth{};
            renderer.context11->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,old,&depth);
            auto target=renderer.target11.Get(); renderer.context11->OMSetRenderTargets(1,&target,nullptr);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            renderer.context11->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,old,depth);
            for(auto v:old) if(v) v->Release(); if(depth) depth->Release();
        }
    } catch(const std::exception& e) { SetThreadFlag(OverlayRecording,false); overlayActive=false; renderer.broken=true; Log("Overlay disabled: %s",e.what()); }
}
struct ResizeScope {
    explicit ResizeScope(IDXGISwapChain* s) {
        std::lock_guard<std::recursive_mutex> l(graphicsMutex);
        ++resizeDepth;
        auto id=Identity(s);
        if(observedSwap==id) { discoveryActive=false; observedSwap=nullptr; observedBuffers.clear(); observedLists.clear(); }
        if(renderer.identity==id) { Log("Swapchain resize: releasing overlay backbuffers"); ResetRenderer(); }
    }
    ~ResizeScope() {
        std::lock_guard<std::recursive_mutex> l(graphicsMutex);
        --resizeDepth;
    }
    ResizeScope(const ResizeScope&)=delete;
    ResizeScope& operator=(const ResizeScope&)=delete;
};
UINT PresentInterval(IDXGISwapChain* swap,UINT sync,UINT flags) {
    if(!fpsUnlockActive||!sync||(flags&DXGI_PRESENT_TEST)) return sync;
    DXGI_SWAP_CHAIN_DESC desc{}; HWND target=gameWindow.load();
    if(target&&SUCCEEDED(swap->GetDesc(&desc))&&desc.OutputWindow&&
       GetAncestor(target,GA_ROOT)==GetAncestor(desc.OutputWindow,GA_ROOT)) return 0;
    return sync;
}
// Preserve all flags: ALLOW_TEARING requires compatible creation flags and mode.
HRESULT STDMETHODCALLTYPE Present(IDXGISwapChain* s,UINT sync,UINT flags) { ThreadScope scope(InPresent); if(scope.entered) Render(s,flags); return originalPresent(s,PresentInterval(s,sync,flags),flags); }
HRESULT STDMETHODCALLTYPE PresentAlt(IDXGISwapChain* s,UINT sync,UINT flags) { ThreadScope scope(InPresent); if(scope.entered) Render(s,flags); return originalPresentAlt(s,PresentInterval(s,sync,flags),flags); }
HRESULT STDMETHODCALLTYPE Present1(IDXGISwapChain1* s,UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS* p) { ThreadScope scope(InPresent); if(scope.entered) Render(s,flags); return originalPresent1(s,PresentInterval(s,sync,flags),flags,p); }
HRESULT STDMETHODCALLTYPE Resize(IDXGISwapChain* s,UINT n,UINT w,UINT h,DXGI_FORMAT f,UINT flags) { ResizeScope scope(s); return originalResize(s,n,w,h,f,flags); }
HRESULT STDMETHODCALLTYPE ResizeAlt(IDXGISwapChain* s,UINT n,UINT w,UINT h,DXGI_FORMAT f,UINT flags) { ResizeScope scope(s); return originalResizeAlt(s,n,w,h,f,flags); }
HRESULT STDMETHODCALLTYPE Resize1(IDXGISwapChain3* s,UINT n,UINT w,UINT h,DXGI_FORMAT f,UINT flags,const UINT* masks,IUnknown* const* q) {
    ResizeScope scope(s);
    HRESULT hr=originalResize1(s,n,w,h,f,flags,masks,q);
    if(SUCCEEDED(hr)&&q&&q[0]) { ComPtr<ID3D12CommandQueue> queue; if(SUCCEEDED(q[0]->QueryInterface(IID_PPV_ARGS(&queue)))) { std::lock_guard<std::recursive_mutex> l(graphicsMutex); queues[Identity(s)]=queue; } }
    return hr;
}
void Capture(IUnknown* device,IDXGISwapChain* swap) {
    if(!swap||installingGraphics) return;
    DXGI_SWAP_CHAIN_DESC desc{};
    if(FAILED(swap->GetDesc(&desc))) return;
    wchar_t name[128]{}; GetClassNameW(desc.OutputWindow,name,128);
    if(!wcscmp(name,L"ཁྱོད་ཀྱི་སྲུང་སྐྱོབ")) return;
    ComPtr<ID3D12CommandQueue> queue;
    if(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&queue)))) {
        if(queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT) return;
        std::lock_guard<std::recursive_mutex> l(graphicsMutex);
        if(queues.size()>16) queues.clear();
        auto id=Identity(swap);
        bool changed=!queues.count(id)||queues[id].Get()!=queue.Get();
        queues[id]=queue;
        if(id==observedSwap) { discoveryActive=false; observedLists.clear(); observedBuffers.clear(); }
        if(changed) Log("Captured DX12 swapchain's exact DIRECT queue: swap=%p, HWND=%p",id,desc.OutputWindow);
    }
}
HRESULT STDMETHODCALLTYPE Create(IDXGIFactory* f,IUnknown* d,DXGI_SWAP_CHAIN_DESC* desc,IDXGISwapChain** out) {
    HRESULT hr=originalCreate(f,d,desc,out); if(SUCCEEDED(hr)&&out) Capture(d,*out); return hr;
}
HRESULT STDMETHODCALLTYPE CreateHwnd(IDXGIFactory2* f,IUnknown* d,HWND w,const DXGI_SWAP_CHAIN_DESC1* desc,const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* full,IDXGIOutput* o,IDXGISwapChain1** out) {
    HRESULT hr=originalCreateHwnd(f,d,w,desc,full,o,out); if(SUCCEEDED(hr)&&out) Capture(d,*out); return hr;
}
void STDMETHODCALLTYPE Barrier(ID3D12GraphicsCommandList* list,UINT count,const D3D12_RESOURCE_BARRIER* barriers) {
    if(discoveryActive&&!HasThreadFlag(OverlayRecording)) {
        std::lock_guard<std::recursive_mutex> l(graphicsMutex);
        if(observedSwap&&!queues.count(observedSwap)) {
            for(UINT i=0;i<count;++i) {
                if(barriers[i].Type!=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) continue;
                auto resource=barriers[i].Transition.pResource;
                if(std::find(observedBuffers.begin(),observedBuffers.end(),resource)!=observedBuffers.end()) {
                    observedLists[list]=true; break;
                }
            }
        }
    }
    originalBarrier(list,count,barriers);
}
HRESULT STDMETHODCALLTYPE ResetList(ID3D12GraphicsCommandList* list,ID3D12CommandAllocator* allocator,ID3D12PipelineState* pipeline) {
    if(discoveryActive) { std::lock_guard<std::recursive_mutex> l(graphicsMutex); observedLists.erase(list); }
    return originalResetList(list,allocator,pipeline);
}
void STDMETHODCALLTYPE Execute(ID3D12CommandQueue* queue,UINT count,ID3D12CommandList* const* lists) {
    if(discoveryActive&&!HasThreadFlag(OverlayRecording)) {
        std::lock_guard<std::recursive_mutex> l(graphicsMutex);
        if(observedSwap&&!queues.count(observedSwap)&&queue->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_DIRECT) {
            for(UINT i=0;i<count;++i) if(observedLists.count(lists[i])) {
                queues[observedSwap]=queue;
                discoveryActive=false;
                observedLists.clear(); observedBuffers.clear();
                Log("Late injection: matched DIRECT queue to the target's actual backbuffer transitions");
                break;
            }
        }
    }
    originalExecute(queue,count,lists);
}
void Hook(void* address,void* detour,void** original) {
    auto status=MH_CreateHook(address,detour,original);
    if(status!=MH_OK) throw std::runtime_error(std::string("CreateHook: ")+MH_StatusToString(status));
    hooks.push_back(address);
}
}
bool InstallGraphicsHooks() {
    installingGraphics=true;
    HWND dummy{};
    try {
        if(MH_Initialize()!=MH_OK) throw std::runtime_error("MinHook initialization failed");
        WNDCLASSW wc{}; wc.lpfnWndProc=DefWindowProcW; wc.hInstance=selfModule; wc.lpszClassName=L"ཁྱོད་ཀྱི་སྲུང་སྐྱོབ";
        RegisterClassW(&wc); dummy=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,32,32,nullptr,nullptr,selfModule,nullptr);
        if(!dummy) throw std::runtime_error("Dummy window failed");
        ComPtr<IDXGIFactory4> factory; Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"DXGI factory");
        ComPtr<ID3D12Device> device; Check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"D3D12 device");
        D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        ComPtr<ID3D12CommandQueue> queue; Check(device->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)),"Dummy queue");
        DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width=sd.Height=32; sd.BufferCount=2; sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count=1;
        sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> swap; Check(factory->CreateSwapChainForHwnd(queue.Get(),dummy,&sd,nullptr,nullptr,&swap),"Dummy swapchain");
        ComPtr<IDXGISwapChain3> s3; Check(swap.As(&s3),"Dummy Swapchain3");
        auto fv=*reinterpret_cast<void***>(factory.Get()), sv=*reinterpret_cast<void***>(s3.Get());
        Hook(fv[10],reinterpret_cast<void*>(Create),reinterpret_cast<void**>(&originalCreate));
        Hook(fv[15],reinterpret_cast<void*>(CreateHwnd),reinterpret_cast<void**>(&originalCreateHwnd));
        Hook(sv[8],reinterpret_cast<void*>(Present),reinterpret_cast<void**>(&originalPresent));
        Hook(sv[13],reinterpret_cast<void*>(Resize),reinterpret_cast<void**>(&originalResize));
        Hook(sv[22],reinterpret_cast<void*>(Present1),reinterpret_cast<void**>(&originalPresent1));
        Hook(sv[39],reinterpret_cast<void*>(Resize1),reinterpret_cast<void**>(&originalResize1));
        ComPtr<ID3D12CommandAllocator> allocator;
        Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"Discovery allocator");
        ComPtr<ID3D12GraphicsCommandList> list;
        Check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"Discovery list");
        auto qv=*reinterpret_cast<void***>(queue.Get()),lv=*reinterpret_cast<void***>(list.Get());
        Hook(qv[10],reinterpret_cast<void*>(Execute),reinterpret_cast<void**>(&originalExecute));
        Hook(lv[26],reinterpret_cast<void*>(Barrier),reinterpret_cast<void**>(&originalBarrier));
        Hook(lv[10],reinterpret_cast<void*>(ResetList),reinterpret_cast<void**>(&originalResetList));
        // DXGI can use a separate implementation for D3D11 swapchains.
        DXGI_SWAP_CHAIN_DESC d11{}; d11.BufferDesc.Width=d11.BufferDesc.Height=32; d11.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d11.SampleDesc.Count=1; d11.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; d11.BufferCount=2; d11.OutputWindow=dummy; d11.Windowed=TRUE; d11.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        ComPtr<IDXGISwapChain> swap11; ComPtr<ID3D11Device> device11; ComPtr<ID3D11DeviceContext> context11;
        if(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d11,&swap11,&device11,nullptr,&context11))) {
            auto v=*reinterpret_cast<void***>(swap11.Get());
            if(v[8]!=sv[8]) Hook(v[8],reinterpret_cast<void*>(PresentAlt),reinterpret_cast<void**>(&originalPresentAlt));
            if(v[13]!=sv[13]) Hook(v[13],reinterpret_cast<void*>(ResizeAlt),reinterpret_cast<void**>(&originalResizeAlt));
        }
        // Enable only this DLL's hooks, after every trampoline has been initialized.
        for(auto address:hooks) MH_QueueEnableHook(address);
        auto status=MH_ApplyQueued(); if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
        DestroyWindow(dummy); UnregisterClassW(wc.lpszClassName,selfModule);
        installingGraphics=false;
        Log("DXGI Present/Present1, ResizeBuffers/ResizeBuffers1, factory hooks installed");
        return true;
    } catch(const std::exception& e) {
        for(auto address:hooks) { MH_DisableHook(address); MH_RemoveHook(address); }
        hooks.clear(); if(dummy) DestroyWindow(dummy); installingGraphics=false; Log("Graphics initialization: %s",e.what()); return false;
    }
}
void LogGraphicsStatus() {
    if(overlayActive) return;
    auto count=presents.load();
    if(!count) Log("[WAIT] DXGI Present callbacks=0. Hooks installed but the game's presentation path has not been reached.");
    else if(discoveryActive) Log("[WAIT] DXGI Present callbacks=%llu; waiting for the target backbuffer's DIRECT queue",static_cast<unsigned long long>(count));
    else Log("[WAIT] DXGI Present callbacks=%llu; overlay inactive. Check the Real Present HWND and any initialization errors above.",static_cast<unsigned long long>(count));
}
}
