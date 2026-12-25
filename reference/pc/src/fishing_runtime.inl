struct FishingBindings {
    bool ready{}, faulted{};
    Ptr tryRod{}, rodClass{}, state{}, enumToString{}, stringClass{};
    size_t lengthOffset{}, charsOffset{};
    std::string error;
} fishApi;
FishingController fishController;
ULONGLONG fishRetryAt{};
std::string fishLastStage;
bool TryFishingStage(Ptr rod,std::string& name);
bool TryLocalFishingRod(EspEntity& player,Ptr& rod) {
    rod=nullptr; bool valid{},found{},option=false;
    if(!fishApi.ready||fishApi.faulted||!TryInvokeValue(playerGet,nullptr,nullptr,player)||!EspGuid(player)||
        !TryInvokeValue(validGet,player.data(),nullptr,valid)||!valid) return false;
    Ptr args[]={player.data(),&rod,&option};
    if(!TryInvokeValue(fishApi.tryRod,nullptr,args,found)||!found||!rod||api.objectClass(rod)!=fishApi.rodClass) {
        rod=nullptr; return false;
    }
    return true;
}
#include "fishing_instant_runtime.inl"
void InitFishing(Ptr game) {
    try {
        // Dump: the uniquely typed Entity -> out FishingRod query, bool option false.
        Ptr util=FindClass(game,"",OBFS("EDCFF9A3AC2EA124"));
        fishApi.rodClass=FindClass(game,"miHoYo.HYG.Entities","FishingRod");
        fishApi.tryRod=Method(util,OBFS("E3799273031C388E"),"System.Boolean",
            {"miHoYo.HYG.Entities.Entity","miHoYo.HYG.Entities.FishingRod&","System.Boolean"});
        fishApi.state=Property(fishApi.rodClass,"State");
        EspSignature(fishApi.tryRod,true,"System.Boolean",{"miHoYo.HYG.Entities.Entity","miHoYo.HYG.Entities.FishingRod&","System.Boolean"});
        EspSignature(fishApi.state,false,"miHoYo.HYG.Entities.FishingState",{});
        Ptr mscorlib=FindImage("mscorlib.dll"); if(!mscorlib) throw std::runtime_error("Fishing: mscorlib missing");
        Ptr enumClass=FindClass(mscorlib,"System","Enum");
        fishApi.enumToString=Method(enumClass,"ToString","System.String",{});
        EspSignature(fishApi.enumToString,false,"System.String",{});
        fishApi.stringClass=FindClass(mscorlib,"System","String");
        Ptr iterator{};
        while(Ptr f=api.fields(fishApi.stringClass,&iterator)) {
            if(!strcmp(api.fieldName(f),"_stringLength")) fishApi.lengthOffset=api.fieldOffset(f);
            if(!strcmp(api.fieldName(f),"_firstChar")) fishApi.charsOffset=api.fieldOffset(f);
        }
        if(fishApi.lengthOffset!=0x10||fishApi.charsOffset!=0x14) throw std::runtime_error("Fishing: string layout mismatch");
        fishApi.ready=true;
        Log("[FISH] v22 non-throwing local rod/state reads; instant node requires Eat/Struggle before and after original evaluation");
        InitInstantFishing(game);
    } catch(const std::exception& e) {
        fishApi.error=e.what(); Log("[FISH] Unavailable: %s",e.what());
    }
    auto s=fishing.Read(); s.available=fishApi.ready; s.error=fishApi.error; fishing.Write(s);
}
bool TryFishingStage(Ptr rod,std::string& name) {
    name.clear(); Ptr boxed{},text{};
    if(!rod||api.objectClass(rod)!=fishApi.rodClass||
        !TryInvokeObject(fishApi.state,rod,nullptr,boxed)||!boxed||
        // Enum.ToString is declared on reference-type System.Enum: pass boxed.
        !TryInvokeObject(fishApi.enumToString,boxed,nullptr,text)||!text||api.objectClass(text)!=fishApi.stringClass) return false;
    int length{}; memcpy(&length,static_cast<unsigned char*>(text)+fishApi.lengthOffset,4);
    if(length<=0||length>32) return false;
    wchar_t chars[32]{}; memcpy(chars,static_cast<unsigned char*>(text)+fishApi.charsOffset,length*2);
    for(int i=0;i<length;++i) name+=chars[i]>0&&chars[i]<128?static_cast<char>(chars[i]):'?';
    return true;
}
void FishingTick() {
    auto s=fishing.Read(); s.wantHold=false; s.observed=GetTickCount64();
    s.available=fishApi.ready&&!fishApi.faulted;
    bool audioPending=instantReelCleanup.Pending(s.observed);
    if((!autoReelEnabled&&!audioPending)||!s.available) {
        if(!s.available) instantReelCleanup.Clear();
        fishController.Step(FishStage::Unknown,s.observed,0,0,0,false,0);
        s.status=autoReelEnabled?"Fishing runtime unavailable":"Auto reel disabled";
        fishing.Write(s); return;
    }
    if(s.observed<fishRetryAt) { fishing.Write(s); return; }
    try {
        alignas(16) std::array<unsigned char,16> entity{};
        uint64_t guid{}; uint32_t serial{};
        Ptr rod{};
        TryLocalFishingRod(entity,rod);
        guid=EspGuid(entity); serial=EspSerial(entity);
        if(!rod) {
            if(instantReelCleanup.Step(s.observed,guid,serial,0,FishStage::Unknown))
                TryResetInstantReelAudio("local rod released");
            fishController.Step(FishStage::Unknown,s.observed,0,0,0,false,0);
            s.stage="No rod"; s.status="Waiting for local fishing rod"; s.error.clear(); fishing.Write(s); return;
        }
        if(!TryFishingStage(rod,s.stage)) {
            fishController.Step(FishStage::Unknown,s.observed,0,0,0,false,0);
            instantReelCleanup.Clear(); s.stage="Unknown"; s.status="Fishing state unavailable; suspended";
            fishing.Write(s); return;
        }
        FishStage stage=ParseFishStage(s.stage.c_str());
        if(instantReelCleanup.Step(s.observed,guid,serial,reinterpret_cast<uintptr_t>(rod),stage))
            TryResetInstantReelAudio("local fishing finished");
        if(!autoReelEnabled) {
            fishController.Step(FishStage::Unknown,s.observed,0,0,0,false,0);
            s.status="Auto reel disabled"; fishing.Write(s); return;
        }
        HWND window=gameWindow.load(), foreground=GetForegroundWindow();
        bool focused=window&&foreground&&GetAncestor(window,GA_ROOT)==GetAncestor(foreground,GA_ROOT);
        bool allowed=focused&&!menuVisible&&autoReelEnabled;
        s.wantHold=fishController.Step(stage,s.observed,guid,serial,reinterpret_cast<uintptr_t>(rod),allowed&&!fishingInstantMode,fishingDelayMs.load());
        s.generation=fishController.Generation();
        s.status=!focused?"Paused: game is not foreground":menuVisible?"Paused: hide GM menu with Insert":fishingInstantMode?
            (fishingInstantReady?"Instant mode: auto-catch + repeated reeling enabled":"Instant mode unavailable; see [FISH-INSTANT] log"):
            fishController.TimedOut()?"Hold timeout; waiting for next cast":s.wantHold?"Holding left mouse through Eat / Struggle":
            stage==FishStage::Unknown?"Unknown state; auto reel suspended":"Watching for Eat (bite); cast manually";
        s.error.clear();
        if(fishingInstantMode&&!fishingInstantReady) s.error=instantFish.error;
        if(s.stage!=fishLastStage) { Log("[FISH] State=%s, hold requested=%d",s.stage.c_str(),s.wantHold); fishLastStage=s.stage; }
    } catch(const std::exception& e) {
        s.wantHold=false; fishRetryAt=s.observed+1500;
        fishController.Step(FishStage::Unknown,s.observed,0,0,0,false,0);
        if(s.error!=e.what()) Log("[FISH] %s",e.what());
        s.error=e.what(); s.status="Fishing read failed; released / retrying";
    }
    fishing.Write(s);
}
unsigned GuardedFishingTick() {
    __try { FishingTick(); return 0; }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
void UpdateFishing() {
    unsigned fault=GuardedFishingTick();
    if(fault) {
        fishApi.faulted=true; autoReelEnabled=false;
        fishingInstantReady=false;
        auto s=fishing.Read(); s.wantHold=false; s.available=false; s.error="Native fishing fault; assistance disabled for this session.";
        fishing.Write(s); Log("[FISH] Native fault 0x%08X; auto reel disabled",fault);
    }
}
