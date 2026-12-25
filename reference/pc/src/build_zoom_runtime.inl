// Legacy editing modules and the current editor's spherical camera. The shared
// spherical controller requires a fresh RuntimeWorldEditor edit-state sample.
struct BuildZoomBinding {
    Ptr cls{},maxMethod{};
    float (*originalMax)(Ptr,Ptr){};
    void (*originalPull)(Ptr,float,Ptr){};
    void (*originalUpdate)(Ptr,Ptr){};
    void (*originalDisable)(Ptr,Ptr){};
    size_t distance{},smoothed{},maxField{};
    std::atomic<Ptr> owner{}; // Identity only; dereferenced only when passed by the game.
    std::atomic<Ptr> temporaryOwner{};
    std::atomic<float> temporaryNative{},temporaryApplied{};
};
std::array<BuildZoomBinding,2> buildZoomApi;
BuildZoomBinding buildSphere;
struct BuildEditorBinding {
    Ptr cls{}; size_t editing{},exiting{},lastTarget{},velocity{};
    void (*originalTick)(Ptr,Ptr){};
    void (*originalDisable)(Ptr,Ptr){};
    std::atomic<bool> active{}; std::atomic<uint64_t> heartbeat{};
} buildEditor;
bool BuildZoomAllowed() { return unlimitedBuildZoom&&buildZoomState==1&&!HasThreadFlag(InBuildZoomRestore); }
void BuildZoomFault() {
    unlimitedBuildZoom=false;
    if(buildZoomState.exchange(2)!=2) Log("[BUILD-ZOOM] Camera access failed; extension disabled");
}
bool BuildZoomRead(Ptr self,BuildZoomBinding& binding,float& distance) {
    __try {
        if(!self||api.objectClass(self)!=binding.cls) return false;
        memcpy(&distance,static_cast<unsigned char*>(self)+binding.distance,4);
        return std::isfinite(distance)&&distance>=0.f;
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        BuildZoomFault(); return false;
    }
}
void BuildZoomMark(BuildZoomBinding& binding,Ptr self,unsigned index) {
    if(binding.owner.exchange(self)!=self) Log("[BUILD-ZOOM] Extended %s editing camera",index==2?"spherical":index?"terrain":"building");
}
template<unsigned Index> float BuildZoomMaxHook(Ptr self,Ptr method) {
    auto& binding=buildZoomApi[Index];
    float native=binding.originalMax(self,method),distance{};
    if(!BuildZoomAllowed()||!BuildZoomRead(self,binding,distance)) return native;
    float limit=BuildingZoomLimit(native,distance,true);
    if(limit>native) BuildZoomMark(binding,self,Index);
    return limit;
}
bool BuildZoomPatchLimit(Ptr self,BuildZoomBinding& binding,float& saved,float& patched) {
    if(!binding.maxField||!BuildZoomAllowed()) return false;
    __try {
        float distance{}; if(!BuildZoomRead(self,binding,distance)) return false;
        auto field=static_cast<unsigned char*>(self)+binding.maxField;
        memcpy(&saved,field,4); patched=BuildingZoomLimit(saved,distance,true);
        if(!(patched>saved)) return false;
        binding.temporaryNative=saved; binding.temporaryApplied=patched; binding.temporaryOwner=self;
        memcpy(field,&patched,4); return true;
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        BuildZoomFault(); return false;
    }
}
void BuildZoomUnpatchLimit(Ptr self,BuildZoomBinding& binding,float saved,float patched) {
    __try {
        auto field=static_cast<unsigned char*>(self)+binding.maxField; float current{};
        memcpy(&current,field,4);
        if(current==patched) memcpy(field,&saved,4); // Retain any native reconfiguration.
        Ptr expected=self; binding.temporaryOwner.compare_exchange_strong(expected,nullptr);
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { BuildZoomFault(); }
}
template<unsigned Index> void BuildZoomPullHook(Ptr self,float input,Ptr method) {
    auto& binding=buildZoomApi[Index]; float saved{},patched{};
    // Room editing may inline its maximum getter. Temporarily extend this
    // instance field during its native scroll handler, then restore it exactly.
    bool changed=BuildZoomPatchLimit(self,binding,saved,patched);
    if(changed) BuildZoomMark(binding,self,Index);
    __try { binding.originalPull(self,input,method); }
    __finally { if(changed) BuildZoomUnpatchLimit(self,binding,saved,patched); }
}
void RestoreBuildZoom(Ptr self,BuildZoomBinding& binding) {
    if(!self||binding.owner.load()!=self) return;
    float native=binding.originalMax(self,binding.maxMethod);
    if(binding.temporaryOwner==self&&native==binding.temporaryApplied.load()) native=binding.temporaryNative.load();
    if(!std::isfinite(native)||native<=0.f) return;
    __try {
        if(api.objectClass(self)!=binding.cls) return;
        for(auto offset:{binding.distance,binding.smoothed}) {
            auto field=static_cast<unsigned char*>(self)+offset; float value{};
            memcpy(&value,field,4); float restored=RestoreBuildingZoom(value,native);
            if(restored!=value) memcpy(field,&restored,4);
        }
        Ptr expected=self; binding.owner.compare_exchange_strong(expected,nullptr);
        Log("[BUILD-ZOOM] Restored native editing distance limit %.2f",native);
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { BuildZoomFault(); }
}
template<unsigned Index> void BuildZoomUpdateHook(Ptr self,Ptr method) {
    auto& binding=buildZoomApi[Index];
    if(!BuildZoomAllowed()) RestoreBuildZoom(self,binding);
    binding.originalUpdate(self,method);
}
template<unsigned Index> void BuildZoomDisableHook(Ptr self,Ptr method) {
    ThreadScope restoring(InBuildZoomRestore);
    auto& binding=buildZoomApi[Index]; RestoreBuildZoom(self,binding);
    binding.originalDisable(self,method);
}
void SampleBuildEditor(Ptr self) {
    bool editing=false;
    __try {
        if(self&&api.objectClass(self)==buildEditor.cls) {
            bool exiting{};
            memcpy(&editing,static_cast<unsigned char*>(self)+buildEditor.editing,1);
            memcpy(&exiting,static_cast<unsigned char*>(self)+buildEditor.exiting,1);
            editing=editing&&!exiting;
        }
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { editing=false; BuildZoomFault(); }
    buildEditor.active=editing; buildEditor.heartbeat=GetTickCount64();
}
void BuildEditorTickHook(Ptr self,Ptr method) {
    SampleBuildEditor(self); buildEditor.originalTick(self,method); SampleBuildEditor(self);
}
void BuildEditorDisableHook(Ptr self,Ptr method) {
    buildEditor.active=false; buildEditor.heartbeat=0;
    buildEditor.originalDisable(self,method);
}
void RestoreBuildSphere(Ptr self) {
    if(!self||buildSphere.owner.load()!=self) return;
    __try {
        if(api.objectClass(self)!=buildSphere.cls) return;
        auto bytes=static_cast<unsigned char*>(self); float native{};
        memcpy(&native,bytes+buildSphere.maxField,4);
        // A zoom callback can switch camera states inside the temporarily
        // extended native update. Restore against the true, unpatched bound.
        if(buildSphere.temporaryOwner==self&&native==buildSphere.temporaryApplied.load()) native=buildSphere.temporaryNative.load();
        if(!std::isfinite(native)||native<=0.f) return;
        for(auto offset:{buildSphere.distance,buildSphere.smoothed,buildEditor.lastTarget}) {
            float value{}; memcpy(&value,bytes+offset,4);
            value=RestoreBuildingZoom(value,native); memcpy(bytes+offset,&value,4);
        }
        float zero=0.f; memcpy(bytes+buildEditor.velocity,&zero,4);
        Ptr expected=self; buildSphere.owner.compare_exchange_strong(expected,nullptr);
        Log("[BUILD-ZOOM] Restored native spherical editing limit %.2f",native);
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        buildSphere.owner=nullptr; BuildZoomFault();
    }
}
void RunBuildSphere(Ptr self,float input,Ptr method,bool preUpdate) {
    auto now=GetTickCount64(),stamp=buildEditor.heartbeat.load();
    bool allowed=BuildZoomAllowed()&&BuildingZoomEditorActive(buildEditor.active.load(),stamp,now);
    float saved{},patched{}; bool changed=false;
    if(allowed) changed=BuildZoomPatchLimit(self,buildSphere,saved,patched);
    else RestoreBuildSphere(self);
    if(changed) BuildZoomMark(buildSphere,self,2);
    __try {
        if(preUpdate) buildSphere.originalUpdate(self,method);
        else buildSphere.originalPull(self,input,method);
    } __finally { if(changed) BuildZoomUnpatchLimit(self,buildSphere,saved,patched); }
}
void BuildSphereZoomHook(Ptr self,float input,Ptr method) {
    ThreadScope scope(InBuildZoomPatch);
    if(scope.entered) RunBuildSphere(self,input,method,false);
    else buildSphere.originalPull(self,input,method);
}
void BuildSphereUpdateHook(Ptr self,Ptr method) {
    ThreadScope scope(InBuildZoomPatch);
    if(scope.entered) RunBuildSphere(self,0.f,method,true);
    else buildSphere.originalUpdate(self,method);
}
void BuildSphereDisableHook(Ptr self,Ptr method) {
    ThreadScope restoring(InBuildZoomRestore);
    buildEditor.active=false; buildEditor.heartbeat=0;
    RestoreBuildSphere(self); buildSphere.originalDisable(self,method);
}
bool InitBuildZoom() {
    if(!autoDropImage||!table.ready) return false;
    constexpr const char* classes[]={"HYGCameraRoomEditControl","HYGCameraTerrainEditControl"};
    std::array<Ptr,13> addresses{},methods{};
    auto rollback=[&] { for(auto address:addresses) if(address) { MH_DisableHook(address); MH_RemoveHook(address); } };
    for(unsigned i=0;i<2;++i) {
        auto& b=buildZoomApi[i];
        b.cls=metadata::Class(api,autoDropImage,"miHoYo.HYG.HYGCamera",classes[i]);
        b.distance=metadata::InstanceOffset(api,b.cls,"_camDistanceToFocusPoint","System.Single",4);
        b.smoothed=metadata::InstanceOffset(api,b.cls,"_curCalCamDistanceToFocusPoint","System.Single",4);
        if(i==0) b.maxField=metadata::InstanceOffset(api,b.cls,"_maxCameraDistanceToFocusPoint","System.Single",4);
        b.maxMethod=CookProperty(b.cls,"MaxCameraDistanceToFocusPoint","System.Single");
        methods[4*i]=b.maxMethod;
        methods[4*i+1]=metadata::Method(api,b.cls,"PullCamera",false,"System.Void",{"System.Single"});
        methods[4*i+2]=metadata::Method(api,b.cls,"UpdateData",false,"System.Void",{});
        methods[4*i+3]=metadata::Method(api,b.cls,"OnStateDisable",false,"System.Void",{});
        if(!b.distance||!b.smoothed||(!i&&!b.maxField)) return false;
    }
    buildSphere.cls=metadata::Class(api,autoDropImage,"miHoYo.HYG.HYGCamera","HYGCameraSphericalControl");
    buildSphere.distance=metadata::InstanceOffset(api,buildSphere.cls,"_targetLen","System.Single",4);
    buildSphere.smoothed=metadata::InstanceOffset(api,buildSphere.cls,"_currLen","System.Single",4);
    size_t range=metadata::InstanceOffset(api,buildSphere.cls,"zoomRange","UnityEngine.Vector2",8);
    buildSphere.maxField=range?range+sizeof(float):0;
    buildEditor.lastTarget=metadata::InstanceOffset(api,buildSphere.cls,"_lastTargetLen","System.Single",4);
    buildEditor.velocity=metadata::InstanceOffset(api,buildSphere.cls,"_zoomVelocity","System.Single",4);
    buildEditor.cls=metadata::Class(api,autoDropImage,"miHoYo.HYG.WorldEdit.Runtime","RuntimeWorldEditor");
    buildEditor.editing=metadata::InstanceOffset(api,buildEditor.cls,"<IsInEditMode>k__BackingField","System.Boolean",1);
    buildEditor.exiting=metadata::InstanceOffset(api,buildEditor.cls,"_isExitingEditMode","System.Boolean",1);
    if(!buildSphere.distance||!buildSphere.smoothed||!buildSphere.maxField||!buildEditor.lastTarget||!buildEditor.velocity||!buildEditor.editing||!buildEditor.exiting) return false;
    methods[8]=metadata::Method(api,buildSphere.cls,"UpdateZoom",false,"System.Void",{"System.Single"});
    methods[9]=metadata::Method(api,buildSphere.cls,"PreUpdateData",false,"System.Void",{});
    methods[10]=metadata::Method(api,buildSphere.cls,"OnStateDisable",false,"System.Void",{});
    methods[11]=metadata::Method(api,buildEditor.cls,"Tick",false,"System.Void",{});
    methods[12]=metadata::Method(api,buildEditor.cls,"DisableEditHandlers",false,"System.Void",{});
    Ptr detours[]={reinterpret_cast<Ptr>(BuildZoomMaxHook<0>),reinterpret_cast<Ptr>(BuildZoomPullHook<0>),
        reinterpret_cast<Ptr>(BuildZoomUpdateHook<0>),reinterpret_cast<Ptr>(BuildZoomDisableHook<0>),
        reinterpret_cast<Ptr>(BuildZoomMaxHook<1>),reinterpret_cast<Ptr>(BuildZoomPullHook<1>),
        reinterpret_cast<Ptr>(BuildZoomUpdateHook<1>),reinterpret_cast<Ptr>(BuildZoomDisableHook<1>),
        reinterpret_cast<Ptr>(BuildSphereZoomHook),reinterpret_cast<Ptr>(BuildSphereUpdateHook),reinterpret_cast<Ptr>(BuildSphereDisableHook),
        reinterpret_cast<Ptr>(BuildEditorTickHook),reinterpret_cast<Ptr>(BuildEditorDisableHook)};
    Ptr* originals[]={reinterpret_cast<Ptr*>(&buildZoomApi[0].originalMax),reinterpret_cast<Ptr*>(&buildZoomApi[0].originalPull),
        reinterpret_cast<Ptr*>(&buildZoomApi[0].originalUpdate),reinterpret_cast<Ptr*>(&buildZoomApi[0].originalDisable),
        reinterpret_cast<Ptr*>(&buildZoomApi[1].originalMax),reinterpret_cast<Ptr*>(&buildZoomApi[1].originalPull),
        reinterpret_cast<Ptr*>(&buildZoomApi[1].originalUpdate),reinterpret_cast<Ptr*>(&buildZoomApi[1].originalDisable),
        reinterpret_cast<Ptr*>(&buildSphere.originalPull),reinterpret_cast<Ptr*>(&buildSphere.originalUpdate),reinterpret_cast<Ptr*>(&buildSphere.originalDisable),
        reinterpret_cast<Ptr*>(&buildEditor.originalTick),reinterpret_cast<Ptr*>(&buildEditor.originalDisable)};
    for(unsigned i=0;i<methods.size();++i) {
        if(!methods[i]) { rollback(); return false; }
        Ptr address=FixedNativeMethod(methods[i]);
        MEMORY_BASIC_INFORMATION region{};
        if(!Executable(address)||!VirtualQuery(address,&region,sizeof(region))||region.AllocationBase!=GetModuleHandleW(L"GameAssembly.dll")) { rollback(); return false; }
        if(MH_CreateHook(address,detours[i],originals[i])!=MH_OK) { rollback(); return false; }
        addresses[i]=address;
    }
    for(auto address:addresses) if(MH_EnableHook(address)!=MH_OK) { rollback(); return false; }
    Log("[BUILD-ZOOM] ready: spherical/room/terrain editing, live editor gate, adaptive distance limit, restore on disable/exit");
    return true;
}
void UpdateBuildZoom() {
    if(!unlimitedBuildZoom||buildZoomState!=0) return;
    buildZoomState=InitBuildZoom()?1u:2u;
    if(buildZoomState==2) Log("[BUILD-ZOOM] Exact editing camera bindings unavailable; native zoom retained");
}
