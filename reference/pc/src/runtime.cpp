#include "common.hpp"
#include "fixed_rva.hpp"
#include "fps_unlocker.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include "MinHook.h"
#include "dynamic_binding.hpp"
#include "managed_read.hpp"
#include "metadata_lookup.hpp"
#include "display_text.hpp"
#include "dialogue.hpp"
#include "build_zoom.hpp"

namespace gm { namespace {
using Ptr = void*;
struct Api {
    Ptr (*domain)(); Ptr* (*assemblies)(Ptr,size_t*); Ptr (*image)(Ptr);
    const char* (*imageName)(Ptr); size_t (*classCount)(Ptr); Ptr (*classAt)(Ptr,size_t);
    const char* (*className)(Ptr); const char* (*classNamespace)(Ptr); uint32_t (*instanceSize)(Ptr);
    Ptr (*methods)(Ptr,Ptr*); const char* (*methodName)(Ptr); uint32_t (*paramCount)(Ptr);
    Ptr (*param)(Ptr,uint32_t); Ptr (*returnType)(Ptr); char* (*typeName)(Ptr);
    uint32_t (*methodFlags)(Ptr,uint32_t*); bool (*generic)(Ptr);
    Ptr (*properties)(Ptr,Ptr*); const char* (*propertyName)(Ptr); Ptr (*getter)(Ptr); Ptr (*setter)(Ptr);
    Ptr (*invoke)(Ptr,Ptr,Ptr*,Ptr*); Ptr (*unbox)(Ptr); int (*valueSize)(Ptr,uint32_t*);
    Ptr (*objectClass)(Ptr); Ptr (*threadCurrent)();
    Ptr (*fields)(Ptr,Ptr*); const char* (*fieldName)(Ptr); size_t (*fieldOffset)(Ptr);
    Ptr (*fieldType)(Ptr); void (*fieldStaticGetValue)(Ptr,void*);
    Ptr (*classGetType)(Ptr); uint32_t (*methodToken)(Ptr);
} api{};
fixed_rva::Resolver table;
bool initialized{}, failed{}, scaleCaptured{}, cursorCaptured{}, cursorWasVisible{};
int cursorLock{};
float originalScale{1};
bool lastMenu{};
ULONGLONG nextInit{}, nextSample{};
ULONGLONG nextAuxiliarySample{};
Ptr timeGet{}, timeSet{}, playerGet{}, positionGet{}, teleport{}, validGet{};
Ptr cursorGetLock{}, cursorSetLock{}, cursorGetVisible{}, cursorSetVisible{};
Ptr fpsGet{}, fpsSet{}, vsyncGet{}, vsyncSet{};
FpsUnlocker fpsUnlocker;
std::string fpsBindingError;
ULONGLONG nextFpsLog{};
size_t entityGuidOffset{}, entitySerialOffset{};
size_t entitySize{}, placementSize{};
uint64_t savedGuid{}; uint32_t savedSerial{};
void InitEsp(Ptr game,Ptr core);
void InitTrees(Ptr game);
void UpdateEsp(const Snapshot& local);
void InitFishing(Ptr game);
void UpdateFishing();
void InitCollect(Ptr game);
void UpdateCollect();
void InitLoadLimit(Ptr game);
void UpdateLoadLimit();
void InitUidDisplay(Ptr game);
void InitMisc(Ptr game);
Ptr autoDropImage{};
bool SkipAutoDropPickup(uint64_t guid);
bool AutoDropRelocating();
void TrackOutfits(const Snapshot& s,std::array<unsigned char,16>& entity);
unsigned GuardTrackOutfits(const Snapshot& s,std::array<unsigned char,16>& entity);
void OutfitPublishRuntime();
void OutfitResetPlayer(uint64_t guid,uint32_t serial);
void OutfitFault();
unsigned GuardOutfitNameLookup();

bool Executable(Ptr p) {
    MEMORY_BASIC_INFORMATION i{};
    return p && VirtualQuery(p,&i,sizeof(i)) && i.State==MEM_COMMIT &&
        !(i.Protect & (PAGE_GUARD|PAGE_NOACCESS)) &&
        (i.Protect & (PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
template<class T> void Bind(T& target,const char* name) {
    target=reinterpret_cast<T>(table.find(name));
    if(!Executable(reinterpret_cast<Ptr>(target))) throw std::runtime_error(std::string("Missing API: ")+name);
}
Ptr Invoke(Ptr method,Ptr object=nullptr,Ptr* args=nullptr) {
    if(!method) throw std::runtime_error("Missing method");
    Ptr exception{};
    Ptr result=api.invoke(method,object,args,&exception);
    if(exception) {
        const char* name=api.className(api.objectClass(exception));
        throw std::runtime_error(std::string("Managed exception in ")+api.methodName(method)+": "+(name?name:"unknown"));
    }
    return result;
}
void LogManagedReadFailure(Ptr method,ManagedReadError error) {
    // All callers are on the Unity thread. Avoid allocations/exception conversion.
    static ULONGLONG nextLog{};
    auto now=GetTickCount64();
    if(now<nextLog) return;
    nextLog=now+5000;
    Log("[READ-SKIP] v30 method=%s reason=%u; managed call failed without C++ throw (1=missing,2=managed exception,3=null value)",
        method?api.methodName(method):"missing",static_cast<unsigned>(error));
}
bool TryInvokeObject(Ptr method,Ptr object,Ptr* args,Ptr& value) {
    ManagedReadError error{};
    if(ReadManagedObject(method,object,args,value,error,api.invoke)) return true;
    LogManagedReadFailure(method,error); return false;
}
template<class T> bool TryInvokeValue(Ptr method,Ptr object,Ptr* args,T& value) {
    ManagedReadError error{};
    if(ReadManagedValue(method,object,args,value,error,api.invoke,api.unbox)) return true;
    LogManagedReadFailure(method,error); return false;
}
template<class T> T Unbox(Ptr object) {
    if(!object) throw std::runtime_error("Unexpected null value result");
    T result{}; memcpy(&result,api.unbox(object),sizeof(T)); return result;
}
Ptr FindClass(Ptr image,const char* namespaze,const char* expected,const char* anchor=nullptr) {
    if(!image) throw std::runtime_error("Class lookup image missing");
    dynamic_binding::Unique<Ptr> match;
    for(size_t i=0;i<api.classCount(image);++i) {
        Ptr c=api.classAt(image,i);
        if(strcmp(api.className(c),expected)||strcmp(api.classNamespace(c),namespaze)) continue;
        if(anchor) {
            bool found=false; Ptr it{};
            while(Ptr m=api.methods(c,&it)) if(!strcmp(api.methodName(m),anchor)) { found=true; break; }
            if(!found) continue;
        }
        match.Add(c);
    }
    if(match.Get()) return match.Get();
    throw std::runtime_error(std::string(match.ambiguous?"Ambiguous class: ":"Class missing: ")+namespaze+"."+expected);
}
Ptr FindImage(const char* name) {
    size_t count{}; auto images=api.assemblies(api.domain(),&count);
    for(size_t i=0;i<count;++i) { Ptr image=api.image(images[i]); if(!strcmp(api.imageName(image),name)) return image; }
    return nullptr;
}
Ptr Method(Ptr c,const char* name,const char* result,std::initializer_list<const char*> types) {
    Ptr iter{}; dynamic_binding::Unique<Ptr> selected;
    while(Ptr m=api.methods(c,&iter)) {
        if(strcmp(api.methodName(m),name)||api.paramCount(m)!=types.size()||api.generic(m)) continue;
        if(strcmp(api.typeName(api.returnType(m)),result)) continue;
        uint32_t index=0; bool match=true;
        for(auto type:types) if(strcmp(api.typeName(api.param(m,index++)),type)) match=false;
        if(match) selected.Add(m);
    }
    if(selected.Get()) return selected.Get();
    throw std::runtime_error(std::string(selected.ambiguous?"Ambiguous signature: ":"Signature not found: ")+name);
}
Ptr Property(Ptr c,const char* name,bool set=false) {
    dynamic_binding::Unique<Ptr> selected;
    Ptr it{}; while(Ptr p=api.properties(c,&it))
        if(!strcmp(api.propertyName(p),name)) { Ptr m=set?api.setter(p):api.getter(p); if(m) selected.Add(m); }
    if(selected.Get()) return selected.Get();
    throw std::runtime_error(std::string(selected.ambiguous?"Ambiguous property: ":"Property not found: ")+name);
}
size_t Field(Ptr c,const char* name) {
    Ptr it{}; while(Ptr f=api.fields(c,&it)) if(!strcmp(api.fieldName(f),name)) {
        size_t offset=api.fieldOffset(f);
        if(offset<16 || offset>=16+entitySize) throw std::runtime_error("Invalid entity field layout");
        return offset-16;
    }
    throw std::runtime_error(std::string("Field not found: ")+name);
}
size_t InstanceField(Ptr cls,const char* name,const char* type,size_t width) {
    Ptr it{}; size_t objectSize=api.instanceSize(cls);
    while(Ptr f=api.fields(cls,&it)) if(!strcmp(api.fieldName(f),name)) {
        size_t offset=api.fieldOffset(f);
        if(strcmp(api.typeName(api.fieldType(f)),type)||offset<2*sizeof(void*)||offset>objectSize||width>objectSize-offset)
            throw std::runtime_error(std::string("Field type/bounds mismatch: ")+name);
        return offset;
    }
    throw std::runtime_error(std::string("Instance field missing: ")+name);
}
// Metadata selects a token/context only; all native code addresses come from
// the offline profile. No MethodInfo pointer reads or live instruction decode.
Ptr FixedNativeMethod(Ptr method) {
    if(!method||!table.ready||!api.methodToken) return nullptr;
    Ptr address=table.method(api.methodToken(method));
    return Executable(address)?address:nullptr;
}
Ptr ResolveNativeMethod(Ptr method) {
    Ptr address=FixedNativeMethod(method);
    if(!address) throw std::runtime_error("Method missing from fixed native RVA profile");
    Log("[RESOLVE] %s address=%p RVA=%llX (fixed offline profile)",api.methodName(method),address,
        reinterpret_cast<uintptr_t>(address)-table.base);
    return address;
}
bool Init() {
    auto module=GetModuleHandleW(L"GameAssembly.dll"); if(!module) return false;
    const auto base=reinterpret_cast<unsigned char*>(module);
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);

    if(!table.initialize(base,nt->OptionalHeader.SizeOfImage,nt->FileHeader.TimeDateStamp))
        throw std::runtime_error("GameAssembly differs from fixed RVA profile (PE/SHA-256). Refresh the offline profile. No game calls made.");
    Bind(api.domain,"il2cpp_domain_get"); Bind(api.assemblies,"il2cpp_domain_get_assemblies");
    Bind(api.image,"il2cpp_assembly_get_image"); Bind(api.imageName,"il2cpp_image_get_name");
    Bind(api.classCount,"il2cpp_image_get_class_count"); Bind(api.classAt,"il2cpp_image_get_class");
    Bind(api.classNamespace,"il2cpp_class_get_namespace"); Bind(api.className,"il2cpp_class_get_name");
    Bind(api.instanceSize,"il2cpp_class_instance_size"); Bind(api.fieldType,"il2cpp_field_get_type");
    Bind(api.methods,"il2cpp_class_get_methods"); Bind(api.methodName,"il2cpp_method_get_name");
    Bind(api.methodToken,"il2cpp_method_get_token");
    Bind(api.paramCount,"il2cpp_method_get_param_count"); Bind(api.param,"il2cpp_method_get_param");
    Bind(api.returnType,"il2cpp_method_get_return_type"); Bind(api.typeName,"il2cpp_type_get_name");
    Bind(api.methodFlags,"il2cpp_method_get_flags"); Bind(api.generic,"il2cpp_method_is_generic");
    Bind(api.properties,"il2cpp_class_get_properties"); Bind(api.propertyName,"il2cpp_property_get_name");
    Bind(api.getter,"il2cpp_property_get_get_method"); Bind(api.setter,"il2cpp_property_get_set_method");
    Bind(api.valueSize,"il2cpp_class_value_size"); Bind(api.fields,"il2cpp_class_get_fields");
    Bind(api.fieldName,"il2cpp_field_get_name"); Bind(api.fieldOffset,"il2cpp_field_get_offset");
    // Verified against this build's disassembly, NOT stock Unity slot numbers.
    // 170: four-argument Invoke with r9 exception output; 161: lea rax,[rcx+10h].
    // 157: object class pointer at [rcx]. 184: TLS-backed Thread::Current.
    Bind(api.invoke,"il2cpp_runtime_invoke"); Bind(api.unbox,"il2cpp_object_unbox");
    Bind(api.objectClass,"il2cpp_object_get_class"); Bind(api.threadCurrent,"il2cpp_thread_current");
    const unsigned char unboxCode[]={0x48,0x8d,0x41,0x10,0xc3};
    const unsigned char invokeCode[]={0x55,0x56,0x57,0x53,0x48,0x83,0xec,0x48};
    if(memcmp(reinterpret_cast<Ptr>(api.unbox),unboxCode,sizeof(unboxCode))||
       memcmp(reinterpret_cast<Ptr>(api.invoke),invokeCode,sizeof(invokeCode)))
        throw std::runtime_error("Runtime API implementation fingerprint mismatch");
    if(!api.domain() || !api.threadCurrent()) return false;
    Log("[RESOLVE] Fixed native/API RVA profile ready; runtime address discovery disabled");
    Ptr game=FindImage("Assembly-CSharp.dll"), core=FindImage("UnityEngine.CoreModule.dll");
    if(!game||!core) return false;
    Ptr tc=FindClass(core,"UnityEngine","Time");
    Ptr pc=FindClass(game,"","Player","GetEntityControlledByLocalPlayer");
    Ptr ec=FindClass(game,"miHoYo.HYG.Entities","Entity");
    Ptr qc=FindClass(game,"miHoYo.HYG.Entities","EntityQueryExtension");
    Ptr lc=FindClass(game,"","Locomotion");
    Ptr placement=FindClass(game,"",OBFS("E70E8CA3FE7F4B93"));
    uint32_t align{};
    entitySize=api.valueSize(ec,&align); placementSize=api.valueSize(placement,&align);
    if(entitySize!=16 || placementSize!=120) throw std::runtime_error("Value type layout does not match dump");
    entityGuidOffset=Field(ec,"_guid"); entitySerialOffset=Field(ec,"_serial");
    if(entityGuidOffset+8>entitySize||entitySerialOffset+4>entitySize) throw std::runtime_error("Invalid entity offsets");
    timeGet=Property(tc,"timeScale"); timeSet=Property(tc,"timeScale",true);
    if(api.paramCount(timeGet)!=0||api.paramCount(timeSet)!=1||
       strcmp(api.typeName(api.param(timeSet,0)),"System.Single")) throw std::runtime_error("Time signature mismatch");
    playerGet=Method(pc,"GetEntityControlledByLocalPlayer","miHoYo.HYG.Entities.Entity",{});
    positionGet=Method(qc,"GetPosition","UnityEngine.Vector3",{"miHoYo.HYG.Entities.Entity"});
    teleport=Method(lc,OBFS("TryResolveAndSetPosition"),"System.Boolean",{"miHoYo.HYG.Entities.Entity","UnityEngine.Vector3","System.Boolean","System.Boolean","E70E8CA3FE7F4B93&"});
    validGet=Property(ec,"IsValid");
    for(Ptr m:{timeGet,timeSet,playerGet,positionGet,teleport}) {
        uint32_t impl{}; if(!(api.methodFlags(m,&impl)&0x10)) throw std::runtime_error("Expected static method");
    }
    Ptr cursor=FindClass(core,"UnityEngine","Cursor");
    cursorGetLock=Property(cursor,"lockState"); cursorSetLock=Property(cursor,"lockState",true);
    cursorGetVisible=Property(cursor,"visible"); cursorSetVisible=Property(cursor,"visible",true);
    Log("Runtime resolved: Time.timeScale, Player.GetEntityControlledByLocalPlayer, Locomotion.TryResolveAndSetPosition");
    // Optional feature: an FPS binding failure must not disable time/teleport.
    try {
        Ptr application=FindClass(core,"UnityEngine","Application");
        Ptr quality=FindClass(core,"UnityEngine","QualitySettings");
        fpsGet=Property(application,"targetFrameRate"); fpsSet=Property(application,"targetFrameRate",true);
        vsyncGet=Property(quality,"vSyncCount"); vsyncSet=Property(quality,"vSyncCount",true);
        for(Ptr m:{fpsGet,vsyncGet}) {
            uint32_t impl{};
            if(api.paramCount(m)!=0||strcmp(api.typeName(api.returnType(m)),"System.Int32")||!(api.methodFlags(m,&impl)&0x10))
                throw std::runtime_error("FPS getter signature mismatch");
        }
        for(Ptr m:{fpsSet,vsyncSet}) {
            uint32_t impl{};
            if(api.paramCount(m)!=1||strcmp(api.typeName(api.param(m,0)),"System.Int32")||
               strcmp(api.typeName(api.returnType(m)),"System.Void")||!(api.methodFlags(m,&impl)&0x10))
                throw std::runtime_error("FPS setter signature mismatch");
        }
        Log("[FPS] Resolved Application.targetFrameRate and QualitySettings.vSyncCount");
    } catch(const std::exception& e) {
        fpsGet=fpsSet=vsyncGet=vsyncSet=nullptr; fpsBindingError=e.what();
        Log("[FPS] Feature unavailable: %s",e.what());
    }
    InitTrees(game);
    InitEsp(game,core);
    InitFishing(game);
    InitCollect(game);
    InitLoadLimit(game);
    InitUidDisplay(game);
    InitMisc(game);
    autoDropImage=game; // Auto-drop binds only after the user enables it in a playable world.
    Log("[AUTO-DROP] v2 deferred binding; disabled at startup");
    return true;
}
void UpdateFps(Snapshot& s,const std::deque<Command>& commands) {
    s.fpsAvailable=fpsGet&&fpsSet&&vsyncGet&&vsyncSet;
    if(!s.fpsAvailable) { s.fpsError=fpsBindingError; return; }
    bool requestedBefore=fpsUnlocker.Requested();
    for(const auto& c:commands) {
        if(s.heartbeat-c.issued>2000) continue;
        if(c.action==Action::UnlockFps) fpsUnlocker.Request(true);
        if(c.action==Action::RestoreFps) fpsUnlocker.Request(false);
    }
    s.fpsRequested=fpsUnlocker.Requested();
    if(!s.fpsRequested) fpsUnlockActive=false;
    try {
        bool corrected=false;
        auto limits=fpsUnlocker.Update(
            [] { return FrameLimits{Unbox<int>(Invoke(fpsGet)),Unbox<int>(Invoke(vsyncGet))}; },
            [&](int value) { Ptr a[]={&value}; Invoke(fpsSet,nullptr,a); corrected=true; },
            [&](int value) { Ptr a[]={&value}; Invoke(vsyncSet,nullptr,a); corrected=true; });
        s.targetFrameRate=limits.target; s.vSyncCount=limits.vsync;
        s.fpsUnlocked=s.fpsRequested; fpsUnlockActive=s.fpsUnlocked;
        if(requestedBefore!=s.fpsRequested||!s.fpsError.empty()||(corrected&&s.heartbeat>=nextFpsLog)) {
            Log("[FPS] %s: targetFrameRate=%d, vSyncCount=%d, Present sync override=%s",
                s.fpsUnlocked?"Unlocked / enforced":"Original settings restored",limits.target,limits.vsync,s.fpsUnlocked?"on":"off");
            nextFpsLog=s.heartbeat+5000;
        }
        s.fpsError.clear();
    } catch(const std::exception& e) {
        fpsUnlockActive=false; s.fpsUnlocked=false;
        if(s.fpsError!=e.what()) Log("[FPS] %s",e.what());
        s.fpsError=e.what();
    }
    s.fpsRestoring=fpsUnlocker.Restoring();
}
void Cursor(bool show) {
    if(!cursorGetLock||!cursorGetVisible) return;
    if(show&&!cursorCaptured) {
        cursorLock=Unbox<int>(Invoke(cursorGetLock)); cursorWasVisible=Unbox<bool>(Invoke(cursorGetVisible)); cursorCaptured=true;
    }
    if(!show&&!cursorCaptured) return;
    int lock=show?0:cursorLock; bool visible=show?true:cursorWasVisible;
    Ptr a[]={&lock}; Invoke(cursorSetLock,nullptr,a);
    Ptr b[]={&visible}; Invoke(cursorSetVisible,nullptr,b);
    if(!show) cursorCaptured=false;
}
#include "esp_runtime.inl"
#include "fishing_runtime.inl"
#include "collect_runtime.inl"
#include "uid_display_runtime.inl"
#include "outfit_runtime.inl"
#include "misc_runtime.inl"
#include "loadlimit_runtime.inl"
#include "auto_drop_runtime.inl"
#include "card_probe_runtime.inl"
#include "auto_cook_runtime.inl"
#include "dialogue_runtime.inl"
#include "build_zoom_runtime.inl"
#include "unstuck_runtime.inl"
void TickImpl() {
    auto s=state.Read(); s.heartbeat=GetTickCount64();
    auto commands=state.Drain();
    for(const auto& c:commands) if(c.action==Action::Retry) { failed=false; nextInit=0; s.error.clear(); }
    try {
        if(failed) { state.Write(s); return; }
        if(!initialized) {
            if(s.heartbeat<nextInit) { state.Write(s); return; }
            nextInit=s.heartbeat+1500;
            if(!Init()) { state.Write(s); return; }
            initialized=true; s.runtimeReady=true; s.status="Connected to Unity main thread";
        }
        bool visible=menuVisible.load();
        if(visible!=lastMenu) {
            try { Cursor(visible); }
            catch(const std::exception& e) { Log("Cursor operation: %s",e.what()); }
            lastMenu=visible;
        }
        if(unsigned code=GuardOutfitCatalog(s.heartbeat)) {
            (void)code;
            outfitApi.catalogResolved=false;
            outfitBuild.failed=true;
            outfitBuild.requested=false;
            outfits.SetCatalog(false,false,false,0,0,"Outfit catalog native fault");
            Log("[OUTFIT] Catalog native access fault; list disabled");
        }
        if(unsigned code=GuardOutfitNameLookup()) {
            (void)code;
            Log("[OUTFIT] Name lookup native access fault");
        }
        // ESP uses a faster heartbeat. Keep other managed polling at 50 ms.
        if(s.heartbeat>=nextAuxiliarySample||!commands.empty()) {
            nextAuxiliarySample=s.heartbeat+50;
            UpdateFps(s,commands);
            UpdateFishing();
            UpdateCollect();
            UpdateLoadLimit();
        }
        UpdateEsp(s);
        if(s.heartbeat<nextSample&&commands.empty()) { state.Write(s); return; }
        nextSample=s.heartbeat+150;
        s.scale=Unbox<float>(Invoke(timeGet));
        // Time controls must remain usable at login/loading screens where no player exists.
        for(const auto& c:commands) {
            if(c.action!=Action::SetScale&&c.action!=Action::RestoreScale) continue;
            if(s.heartbeat-c.issued>2000) { s.status="Expired command discarded"; continue; }
            float value=c.action==Action::RestoreScale?(scaleCaptured?originalScale:1.f):c.scale;
            if(!ValidScale(value)) { s.status="Time scale must be 0 .. 10"; continue; }
            if(!scaleCaptured) { originalScale=s.scale; scaleCaptured=true; s.originalScale=originalScale; }
            Ptr args[]={&value}; Invoke(timeSet,nullptr,args);
            s.scale=Unbox<float>(Invoke(timeGet)); s.scaleChanged=std::abs(s.scale-originalScale)>0.0001f;
            s.status="Time scale applied"; s.error.clear();
            Log("Time scale requested=%.3f readback=%.3f",value,s.scale);
        }
        alignas(16) std::array<unsigned char,16> entity{};
        s.playerReady=false; s.playerGuid=0; s.playerSerial=0;
        if(TryInvokeValue(playerGet,nullptr,nullptr,entity)) {
            memcpy(&s.playerGuid,entity.data()+entityGuidOffset,8);
            memcpy(&s.playerSerial,entity.data()+entitySerialOffset,4);
            bool valid{};
            s.playerReady=s.playerGuid&&TryInvokeValue(validGet,entity.data(),nullptr,valid)&&valid;
        }
        const bool unstuckEntityReady=s.playerReady;
        UpdateUnstuck(s,unstuckEntityReady);
        if(s.playerReady) {
            Ptr args[]={entity.data()};
            s.position=ReadPositionOrInvalid([&](Vec3& value) { return TryInvokeValue(positionGet,nullptr,args,value); });
            s.playerReady=ValidPosition(s.position);
        }
        UpdateMiscIdentity(s);
        UpdateAutoDrop(s);
        UpdateAutoCook(s);
        UpdateDialogue();
        UpdateBuildZoom();
        UpdateCardProbe(s);
        if(unsigned code=GuardTrackOutfits(s,entity)) { (void)code; OutfitFault(); }
        if(s.hasSaved && (savedGuid!=s.playerGuid||savedSerial!=s.playerSerial||!s.playerReady)) s.hasSaved=false;
        Vec3 flightCursor=s.position;
        for(const auto& c:commands) {
            if(c.action==Action::Retry||c.action==Action::SetScale||c.action==Action::RestoreScale||
               c.action==Action::UnlockFps||c.action==Action::RestoreFps) continue;
            if(c.action==Action::Unstuck) {
                // Recovery must also work when a valid character's position is
                // invalid. Bind to the entity identity, not the position read.
                if(!s.unstuckReady||s.heartbeat<c.issued||s.heartbeat-c.issued>2000||
                    c.playerGuid!=s.playerGuid||c.playerSerial!=s.playerSerial) {
                    s.unstuckResult=UnstuckResult::Cancelled; continue;
                }
                ExecuteUnstuck(s);
                // Scene recovery can change the player/scene. Do not process
                // remaining movement commands against the pre-recovery snapshot.
                break;
            }
            if(s.heartbeat-c.issued>2000) { s.status="Expired command discarded"; continue; }
            if(!s.playerReady||c.playerGuid!=s.playerGuid||c.playerSerial!=s.playerSerial) {
                s.status="Player changed or is unavailable; command discarded"; continue;
            }
            if(c.action==Action::FlyStep) {
                s.status=ApplyFlightStep(c,s,flightCursor)?"Flight step sent":"Flight step unavailable or cancelled";
                continue;
            }
            if(c.action==Action::SavePosition) {
                s.saved=s.position; s.hasSaved=true; savedGuid=s.playerGuid; savedSerial=s.playerSerial;
                s.status="Position saved for this player session"; continue;
            }
            if(c.action==Action::ApplyOutfit) {
                unsigned code=GuardApplyOutfit(entity,c.outfitId);
                if(code) OutfitFault();
                continue;
            }
            if(c.action==Action::RestoreOutfit) {
                unsigned code=GuardRestoreOutfit(entity);
                if(code) OutfitFault();
                continue;
            }
            if(c.action==Action::ReturnPosition&&!s.hasSaved) { s.status="No saved position in this session"; continue; }
            Vec3 target=c.action==Action::ReturnPosition?s.saved:c.position;
            if(!ValidPosition(target)) { s.status="Invalid coordinates"; continue; }
            // Use the game's own placement validation, with both optional flags off.
            bool optionA=false,optionB=false;
            alignas(16) std::array<unsigned char,120> result{};
            Ptr args[]={entity.data(),&target,&optionA,&optionB,result.data()};
            bool accepted{};
            if(!TryInvokeValue(teleport,nullptr,args,accepted)) { s.status="Placement call failed; not replayed"; continue; }
            Ptr readArgs[]={entity.data()};
            s.position=ReadPositionOrInvalid([&](Vec3& value) { return TryInvokeValue(positionGet,nullptr,readArgs,value); });
            s.playerReady=ValidPosition(s.position);
            if(!s.playerReady) { s.status="Placement called; waiting for valid player position"; continue; }
            flightCursor=s.position;
            s.status=accepted?"Placement accepted; current position refreshed":"Game rejected target placement";
            s.error.clear();
            Log("Teleport accepted=%d target=(%.3f,%.3f,%.3f) actual=(%.3f,%.3f,%.3f)",accepted,target.x,target.y,target.z,s.position.x,s.position.y,s.position.z);
        }
    } catch(const std::exception& e) {
        s.error=e.what(); s.status="Runtime operation failed";
        if(!initialized) { failed=true; s.runtimeReady=false; }
        s.playerReady=false;
        UpdateMiscIdentity(s);
        if(state.Read().error!=s.error) Log("Runtime error: %s",e.what());
    }
    state.Write(s);
}
// SEH belongs in this separate function: MSVC disallows destructors in a __try function.
unsigned GuardedTick() {
    __try { TickImpl(); return 0; }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
}
void RuntimeTick() {
    HWND w=gameWindow.load(); if(!w||GetWindowThreadProcessId(w,nullptr)!=GetCurrentThreadId()) return;
    ThreadScope scope(InRuntime); if(!scope.entered) return;
    unsigned code=GuardedTick();
    if(code) { miscApi.localGuid=0; miscApi.heartbeat=0; failed=true; fpsUnlockActive=false; auto s=state.Read(); s.fpsUnlocked=false; s.runtimeReady=s.playerReady=false; s.error="Native runtime fault; actions disabled. See ཉིན་དེབ.log."; state.Write(s); auto overlay=esp.Read(); overlay.points.clear(); overlay.updated=0; esp.Write(overlay); Log("Runtime native fault: 0x%08X",code); outfitApi.ready=false; OutfitPublishRuntime(); }
}
}
