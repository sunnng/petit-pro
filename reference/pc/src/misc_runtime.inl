struct MiscBindings {
    Ptr setPosition{},clearFallMethod{};
    size_t movementGuidOffset{};
    using GravityFn=bool(*)(Ptr,Ptr);
    using ClearFn=void(*)(Ptr,Ptr);
    using StepFn=void(*)(Ptr,float,Ptr);
    GravityFn originalGravity{};
    StepFn originalGravityIntegral{},originalGroundSnap{},originalAirMovement{};
    ClearFn clearFall{};
    std::atomic<uint64_t> localGuid{},heartbeat{};
} miscApi;

bool TrySuppressGravity(Ptr movement) {
    if(!miscReady||(!zeroGravityEnabled&&!flightEnabled)||!movement) return false;
    const auto stamp=miscApi.heartbeat.load();
    const auto now=GetTickCount64();
    __try {
        uint64_t owner{};
        memcpy(&owner,static_cast<unsigned char*>(movement)+miscApi.movementGuidOffset,sizeof(owner));
        if(!SuppressLocalGravity(true,miscApi.localGuid.load(),owner,stamp&&now>=stamp&&now-stamp<1000)) return false;
        miscApi.clearFall(movement,miscApi.clearFallMethod);
        return true;
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        miscReady=false; miscApi.localGuid=0; return false;
    }
}
bool MiscGravityHook(Ptr movement,Ptr method) {
    return TrySuppressGravity(movement)?false:miscApi.originalGravity(movement,method);
}
void MiscGroundSnapHook(Ptr movement,float delta,Ptr method) {
    if(TrySuppressGravity(movement)) return;
    miscApi.originalGroundSnap(movement,delta,method);
}
void MiscGravityIntegralHook(Ptr movement,float delta,Ptr method) {
    // The native integral advances fall speed without calling IsGravityEnabled.
    if(TrySuppressGravity(movement)) return;
    miscApi.originalGravityIntegral(movement,delta,method);
}
void MiscAirMovementHook(Ptr movement,float delta,Ptr method) {
    // Clear accumulated fall velocity BEFORE the original consumes it as displacement.
    // Keep the original air movement so horizontal movement and collisions still run.
    TrySuppressGravity(movement);
    miscApi.originalAirMovement(movement,delta,method);
}
void InitMisc(Ptr game) {
    if(miscReady) return;
    std::vector<Ptr> hooks;
    try {
        Ptr movement=FindClass(game,"","HygCharacterMovement");
        miscApi.movementGuidOffset=InstanceField(movement,"_entityGuid","System.UInt64",8);
        Ptr gravity=Method(movement,"IsGravityEnabled","System.Boolean",{});
        Ptr integral=Method(movement,"StepGravityIntegral","System.Void",{"System.Single"});
        Ptr snap=Method(movement,"StepGroundSnap","System.Void",{"System.Single"});
        Ptr air=Method(movement,"PerformAirMovement","System.Void",{"System.Single"});
        // ClearGravityFallSpeed only resets _fallSpeed; ClearFallVelocity also removes
        // the gravity-axis component already accumulated in _realVelocity.
        miscApi.clearFallMethod=Method(movement,"ClearFallVelocity","System.Void",{});
        Ptr util=FindClass(game,"miHoYo.HYG.UI","CsUIUtil");
        miscApi.setPosition=Method(util,"SetEntityPositionByGuid","System.Void",
            {"System.UInt64","System.Single","System.Single","System.Single"});
        uint32_t impl{};
        if((api.methodFlags(gravity,&impl)&0x10)||(api.methodFlags(snap,&impl)&0x10)||
            (api.methodFlags(integral,&impl)&0x10)||(api.methodFlags(air,&impl)&0x10)||
            (api.methodFlags(miscApi.clearFallMethod,&impl)&0x10)||
            !(api.methodFlags(miscApi.setPosition,&impl)&0x10)) throw std::runtime_error("Misc method static/instance mismatch");
        miscApi.clearFall=reinterpret_cast<MiscBindings::ClearFn>(ResolveNativeMethod(miscApi.clearFallMethod));
        ResolveNativeMethod(miscApi.setPosition);
        auto hook=[&](Ptr method,Ptr detour,Ptr* original) {
            Ptr address=ResolveNativeMethod(method);
            auto status=MH_CreateHook(address,detour,original);
            if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
            hooks.push_back(address);
        };
        hook(gravity,reinterpret_cast<Ptr>(MiscGravityHook),reinterpret_cast<Ptr*>(&miscApi.originalGravity));
        hook(integral,reinterpret_cast<Ptr>(MiscGravityIntegralHook),reinterpret_cast<Ptr*>(&miscApi.originalGravityIntegral));
        hook(snap,reinterpret_cast<Ptr>(MiscGroundSnapHook),reinterpret_cast<Ptr*>(&miscApi.originalGroundSnap));
        hook(air,reinterpret_cast<Ptr>(MiscAirMovementHook),reinterpret_cast<Ptr*>(&miscApi.originalAirMovement));
        for(auto address:hooks) if(MH_EnableHook(address)!=MH_OK) throw std::runtime_error("Movement hook enable failed");
        miscReady=true;
        Log("[MISC] v2 gravity integral/snap suppression and fall-velocity reset ready; movement GUID offset=%zu",miscApi.movementGuidOffset);
    } catch(const std::exception& e) {
        for(auto address:hooks) { MH_DisableHook(address); MH_RemoveHook(address); }
        miscReady=false; miscApi.localGuid=0;
        Log("[MISC] Optional feature unavailable: %s",e.what());
    }
}
void UpdateMiscIdentity(const Snapshot& s) {
    miscApi.localGuid=s.playerReady?s.playerGuid:0;
    miscApi.heartbeat=s.playerReady?s.heartbeat:0;
}
bool ApplyFlightStep(const Command& command,const Snapshot& s,Vec3& cursor) {
    if(!flightEnabled||!miscReady||menuVisible||GetForegroundWindow()!=gameWindow.load()||
        s.heartbeat-command.issued>250||(command.scale!=1.f&&command.scale!=-1.f)) return false;
    Vec3 target{};
    if(!FlightTarget(cursor,int(command.scale),target)) return false;
    uint64_t guid=s.playerGuid;
    Ptr args[]={&guid,&target.x,&target.y,&target.z}; Ptr ignored{};
    if(!TryInvokeObject(miscApi.setPosition,nullptr,args,ignored)) return false;
    cursor=target; // Preserve successive presses in this batch even if the game queues the move.
    Log("[MISC] Flight step=%+.0f target=(%.3f,%.3f,%.3f)",command.scale,target.x,target.y,target.z);
    return true;
}
