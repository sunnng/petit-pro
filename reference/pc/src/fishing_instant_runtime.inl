// Native addresses resolve from live metadata; the bool helper follows the node call chain.
// Local AutoGetFish output + initialized local FishingDragTask success event.
// No direct RealGetFish invocation, state writes, fabricated responses or duplicate requests.
struct InstantFishBindings {
    using NodeFn=void(*)(Ptr);
    using CatchFn=void(*)(const EspEntity*,const EspEntity*);
    using ReplyFn=void(*)(Ptr,Ptr);
    using OutputFn=void(*)(Ptr,Ptr,bool);
    using TickFn=bool(*)(Ptr);
    NodeFn originalNode{}; CatchFn originalCatch{}; ReplyFn originalReply{}; OutputFn setOutput{};
    Ptr nodeClass{}, owner{}, replyClass{}, responseClass{};
    size_t outputOffset{}, fisherOffset{}, fishOffset{}, retcodeOffset{};
    TickFn originalDragTick{}; NodeFn originalDragActivate{};
    Ptr dragClass{}, taskOwner{}, taskActive{}, dragSuccess{};
    Ptr setReelRtpc{};
    bool audioFaulted{};
    size_t dragRemoteOffset{}, dragInitializedOffset{}, dragFishOffset{}, dragRodOffset{};
    std::string error;
} instantFish;
InstantDragClaims instantDragClaims;
InstantReelCleanup instantReelCleanup;
ULONGLONG instantNodeLog{};
ULONGLONG instantDragLog{};
void ResetInstantReelAudio(const char* phase) {
    if(!instantFish.setReelRtpc||instantFish.audioFaulted) return;
    // Exact idle-input branch of FishingDragTask.OnTick at RVA 0CC876AE:
    // input RTPC only, value=0, playingID=0, GameObject=null (game's scope).
    uint32_t id=0x40507D13, playingId=0; float value=0;
    Ptr args[]={&id,&value,&playingId,nullptr};
    Ptr ignored{};
    if(!TryInvokeObject(instantFish.setReelRtpc,nullptr,args,ignored)) {
        instantFish.audioFaulted=true; Log("[FISH-AUDIO] Managed reset failure; cleanup disabled"); return;
    }
    Log("[FISH-AUDIO] Reel input RTPC=40507D13 reset to 0 (%s); audible result unverified",phase);
}
void GuardResetInstantReelAudio(const char* phase) {
    __try { ResetInstantReelAudio(phase); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        instantFish.audioFaulted=true; Log("[FISH-AUDIO] Reset fault; audio cleanup disabled");
    }
}
void TryResetInstantReelAudio(const char* phase) {
    try { GuardResetInstantReelAudio(phase); }
    catch(const std::exception& e) {
        instantFish.audioFaulted=true; Log("[FISH-AUDIO] Reset failed: %s; audio cleanup disabled",e.what());
    }
}
bool InstantFishForeground() {
    HWND w=gameWindow.load(),f=GetForegroundWindow();
    return w&&f&&GetAncestor(w,GA_ROOT)==GetAncestor(f,GA_ROOT);
}
bool InstantFishContext(Ptr node) {
    HWND w=gameWindow.load();
    bool main=w&&GetWindowThreadProcessId(w,nullptr)==GetCurrentThreadId();
    if(!autoReelEnabled||!fishingInstantMode||!fishingInstantReady||menuVisible||!main||!InstantFishForeground()) return false;
    if(!node||api.objectClass(node)!=instantFish.nodeClass) return false;
    EspEntity owner{},player{}; Ptr rod{}; bool valid{};
    if(!TryLocalFishingRod(player,rod)||!TryInvokeValue(instantFish.owner,node,nullptr,owner)||
        !TryInvokeValue(validGet,owner.data(),nullptr,valid)) return false;
    std::string stage;
    if(!TryFishingStage(rod,stage)||!InstantFishingBiteStage(ParseFishStage(stage.c_str()))) return false;
    return InstantFishingEligible(autoReelEnabled,fishingInstantMode,fishingInstantReady,InstantFishForeground(),menuVisible,
        main,EspGuid(player),EspSerial(player),EspGuid(owner),EspSerial(owner),valid);
}
bool GuardInstantFishContext(Ptr node) {
    __try { return InstantFishContext(node); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        fishingInstantReady=false; Log("[FISH-INSTANT] Context read fault; instant mode disabled"); return false;
    }
}
void InstantFishOutput(Ptr node) {
    // Recheck UI/focus after the original node (which may execute a hotfix).
    if(!autoReelEnabled||!fishingInstantMode||!fishingInstantReady||menuVisible||!InstantFishForeground()) return;
    Ptr port{}; memcpy(&port,static_cast<unsigned char*>(node)+instantFish.outputOffset,sizeof(port));
    if(!port) return;
    instantFish.setOutput(node,port,true);
    ++fishingAutoEvaluations;
    auto now=GetTickCount64();
    if(now>=instantNodeLog) { Log("[FISH-INSTANT] Local AutoGetFish graph output=true; evaluations=%u",fishingAutoEvaluations.load()); instantNodeLog=now+5000; }
}
void GuardInstantFishOutput(Ptr node) {
    __try { InstantFishOutput(node); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        fishingInstantReady=false; Log("[FISH-INSTANT] Output fault; instant mode disabled");
    }
}
void InstantNodeHook(Ptr node) {
    bool eligible=false;
    try { eligible=GuardInstantFishContext(node); }
    catch(const std::exception& e) { fishingInstantReady=false; Log("[FISH-INSTANT] Context: %s",e.what()); }
    EvaluateInstantFishingNode(eligible,[&] { instantFish.originalNode(node); },[&](bool) {
        try { GuardInstantFishOutput(node); }
        catch(const std::exception& e) { fishingInstantReady=false; Log("[FISH-INSTANT] Output: %s",e.what()); }
    },[&] {
        // The original/hotfix can finish fishing or switch interactions synchronously.
        try { return GuardInstantFishContext(node); }
        catch(const std::exception& e) { fishingInstantReady=false; Log("[FISH-INSTANT] Revalidation: %s",e.what()); return false; }
    });
}
bool InstantDragContext(Ptr task,InstantDragKey& key) {
    HWND window=gameWindow.load();
    bool main=window&&GetWindowThreadProcessId(window,nullptr)==GetCurrentThreadId();
    if(!autoReelEnabled||!fishingInstantMode||!fishingInstantReady||menuVisible||!main||!InstantFishForeground()) return false;
    if(!task||api.objectClass(task)!=instantFish.dragClass) return false;
    EspEntity owner{},player{}; Ptr localRod{}; bool valid{};
    if(!TryLocalFishingRod(player,localRod)||!TryInvokeValue(instantFish.taskOwner,task,nullptr,owner)||
        !TryInvokeValue(validGet,owner.data(),nullptr,valid)) return false;
    bool local=InstantFishingEligible(autoReelEnabled,fishingInstantMode,fishingInstantReady,InstantFishForeground(),menuVisible,
        main,EspGuid(player),EspSerial(player),EspGuid(owner),EspSerial(owner),valid);
    if(!local) return false;
    auto bytes=static_cast<unsigned char*>(task);
    bool remote{}, taskInitialized{}; Ptr taskRod{}; EspEntity fish{};
    memcpy(&remote,bytes+instantFish.dragRemoteOffset,1);
    memcpy(&taskInitialized,bytes+instantFish.dragInitializedOffset,1);
    memcpy(fish.data(),bytes+instantFish.dragFishOffset,16);
    memcpy(&taskRod,bytes+instantFish.dragRodOffset,sizeof(taskRod));
    bool active{}; if(!TryInvokeValue(instantFish.taskActive,task,nullptr,active)) return false;
    if(GetTickCount64()>=instantDragLog) {
        Log("[FISH-INSTANT] Local drag tick observed: remote=%d active=%d initialized=%d fish=%llu",
            remote,active,taskInitialized,EspGuid(fish));
        instantDragLog=GetTickCount64()+5000;
    }
    if(remote||!active||!taskInitialized||!taskRod||api.objectClass(taskRod)!=fishApi.rodClass) return false;
    if(localRod!=taskRod) return false;
    bool fishValid{};
    if(!EspGuid(fish)||!TryInvokeValue(validGet,fish.data(),nullptr,fishValid)) return false;
    std::string stageName; if(!TryFishingStage(taskRod,stageName)) return false;
    auto stage=ParseFishStage(stageName.c_str());
    if(!InstantDragEligible(local,remote,active,taskInitialized,fishValid,stage==FishStage::Eat||stage==FishStage::Struggle)) return false;
    key={reinterpret_cast<uintptr_t>(task),EspGuid(player),EspGuid(fish),EspSerial(player),EspSerial(fish)};
    return true;
}
bool CompleteInstantDrag(Ptr task,bool& handled) {
    InstantDragKey key{};
    if(!InstantDragContext(task,key)) return false;
    // Once entered, never run the original tick after a partial success/fault:
    // the success broadcast can synchronously run graph cleanup and settlement.
    handled=true;
    return EvaluateInstantFishingDrag(true,instantDragClaims,key,[] { return false; },[&] {
        Ptr rod{}; memcpy(&rod,static_cast<unsigned char*>(task)+instantFish.dragRodOffset,sizeof(rod));
        instantReelCleanup.Arm(key.player,key.playerSerial,reinterpret_cast<uintptr_t>(rod),GetTickCount64());
        TryResetInstantReelAudio("before instant success");
        Ptr args[]={nullptr}; // SuccessReturnFalse accepts a nullable diagnostic string.
        bool keepTicking{};
        if(!TryInvokeValue(instantFish.dragSuccess,task,args,keepTicking)) {
            fishingInstantReady=false; Log("[FISH-INSTANT] Success callback failed; no replay, instant mode disabled"); return false;
        }
        ++fishingDragCompletions;
        Log("[FISH-INSTANT] Repeated-reeling success event: player=%llu fish=%llu; tasks=%u; waiting for settlement",
            key.player,key.fish,fishingDragCompletions.load());
        return keepTicking;
    });
}
bool GuardCompleteInstantDrag(Ptr task,bool& handled) {
    __try { return CompleteInstantDrag(task,handled); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        fishingInstantReady=false;
        Log("[FISH-INSTANT] Drag context/success fault; instant mode disabled"); return false;
    }
}
bool InstantDragTickHook(Ptr task) {
    bool handled=false, result=false;
    try { result=GuardCompleteInstantDrag(task,handled); }
    catch(const std::exception& e) {
        fishingInstantReady=false; Log("[FISH-INSTANT] Drag task: %s",e.what());
    }
    return handled?result:instantFish.originalDragTick(task);
}
void InstantDragActivateHook(Ptr task) {
    HWND window=gameWindow.load();
    if(window&&GetWindowThreadProcessId(window,nullptr)==GetCurrentThreadId())
        instantDragClaims.Activate(reinterpret_cast<uintptr_t>(task));
    instantFish.originalDragActivate(task);
}
void ObserveFishCatch(const EspEntity* fisher,const EspEntity* fish) {
    if(!fisher||!fish) return;
    auto local=state.Read();
    if(!local.playerReady||EspGuid(*fisher)!=local.playerGuid||EspSerial(*fisher)!=local.playerSerial) return;
    ++fishingCatchRequests;
    Log("[FISH-INSTANT] RealGetFish entered: player=%llu fish=%llu; awaiting game/server result",EspGuid(*fisher),EspGuid(*fish));
}
void GuardObserveFishCatch(const EspEntity* fisher,const EspEntity* fish) {
    __try { ObserveFishCatch(fisher,fish); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { Log("[FISH-INSTANT] Catch observer skipped invalid data"); }
}
void InstantCatchHook(const EspEntity* fisher,const EspEntity* fish) {
    try { GuardObserveFishCatch(fisher,fish); } catch(...) {} // Observation must not prevent game dispatch.
    instantFish.originalCatch(fisher,fish);
}
void ObserveFishReply(Ptr closure,Ptr response) {
    if(!closure||!response||api.objectClass(closure)!=instantFish.replyClass||api.objectClass(response)!=instantFish.responseClass) return;
    EspEntity fisher{},fish{}; int retcode{};
    memcpy(fisher.data(),static_cast<unsigned char*>(closure)+instantFish.fisherOffset,16);
    memcpy(fish.data(),static_cast<unsigned char*>(closure)+instantFish.fishOffset,16);
    memcpy(&retcode,static_cast<unsigned char*>(response)+instantFish.retcodeOffset,4);
    auto local=state.Read();
    if(!local.playerReady||EspGuid(fisher)!=local.playerGuid||EspSerial(fisher)!=local.playerSerial) return;
    fishingLastRetcode=retcode;
    if(retcode==0) ++fishingServerOk; else ++fishingServerRejected;
    Log("[FISH-INSTANT] Game catch response: fish=%llu retcode=%d (%s)",EspGuid(fish),retcode,retcode==0?"accepted":"rejected");
}
void GuardObserveFishReply(Ptr closure,Ptr response) {
    __try { ObserveFishReply(closure,response); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { Log("[FISH-INSTANT] Reply observer skipped invalid data"); }
}
void InstantReplyHook(Ptr closure,Ptr response) {
    try { GuardObserveFishReply(closure,response); } catch(...) {} // Preserve the game's result handler even if logging fails.
    instantFish.originalReply(closure,response); // Preserve success AND rejection handlers.
}
void InitInstantFishing(Ptr game) {
    std::vector<Ptr> hooks;
    try {
        constexpr const char* entity="miHoYo.HYG.Entities.Entity";
        instantFish.nodeClass=FindClass(game,"miHoYo.HYG.Entities","FishingPrivateUtilAutoGetFishPureNode");
        Ptr nodeBase=FindClass(game,"miHoYo.HYG.Scripting","Node"),util=FindClass(game,"",OBFS("EDCFF9A3AC2EA124"));
        instantFish.replyClass=FindClass(game,"","F3A1FC3D850A1EDA");
        Ptr common=FindImage("Assembly-Common.dll"); if(!common) throw std::runtime_error("Instant fishing response assembly missing");
        instantFish.responseClass=FindClass(common,"Proto","MapPlayAttackRsp");
        instantFish.owner=Property(nodeBase,"OwnerEntity"); EspSignature(instantFish.owner,false,entity,{});
        auto method=[&](Ptr cls,const char* name,bool stat,const char* result,std::initializer_list<const char*> args) {
            Ptr m=Method(cls,name,result,args); EspSignature(m,stat,result,args); return m;
        };
        Ptr node=ResolveNativeMethod(method(instantFish.nodeClass,"OnEvaluated",false,"System.Void",{}));
        ResolveNativeMethod(method(util,"E2E0DC26AA5D84E7",true,"System.Boolean",{}));
        Ptr get=ResolveNativeMethod(method(util,"F7D45C9A874E7EF3",true,"System.Void",{entity,entity}));
        Ptr reply=ResolveNativeMethod(method(instantFish.replyClass,"A895CE0F4B03E859",false,"System.Void",{"Proto.MapPlayAttackRsp"}));
        auto field=[](Ptr cls,const char* name,const char* type,size_t width) {
            return InstanceField(cls,name,type,width);
        };
        instantFish.outputOffset=field(instantFish.nodeClass,"autoGenResult","miHoYo.HYG.Scripting.OutDataPort<System.Boolean>",8);
        instantFish.fisherOffset=field(instantFish.replyClass,"F48919B7B5C7AE62",entity,16);
        instantFish.fishOffset=field(instantFish.replyClass,"A249A05F15788902",entity,16);
        instantFish.retcodeOffset=field(instantFish.responseClass,"retcode_","System.Int32",4);
        Ptr output=table.boolOutput();
        if(!Executable(output)) throw std::runtime_error("Fixed bool output RVA is unavailable");
        instantFish.setOutput=reinterpret_cast<InstantFishBindings::OutputFn>(output);
        Log("[RESOLVE] Bool output=%p from fixed offline profile",output);
        instantFish.dragClass=FindClass(game,"miHoYo.HYG.Entities","FishingDragTask");
        Ptr taskBase=FindClass(game,"miHoYo.HYG.GameplayTasks","GameplayTask");
        Ptr replicatedTask=FindClass(game,"","EC1BAA223ADBAB47");
        instantFish.taskOwner=Property(taskBase,"OwnerEntity"); EspSignature(instantFish.taskOwner,false,entity,{});
        instantFish.taskActive=Property(taskBase,"IsActive"); EspSignature(instantFish.taskActive,false,"System.Boolean",{});
        instantFish.dragSuccess=method(instantFish.dragClass,"SuccessReturnFalse",false,"System.Boolean",{"System.String"});
        ResolveNativeMethod(instantFish.dragSuccess);
        Ptr dragTick=ResolveNativeMethod(method(instantFish.dragClass,"OnTick",false,"System.Boolean",{}));
        Ptr dragActivate=ResolveNativeMethod(method(instantFish.dragClass,"AuthorityOnActivate",false,"System.Void",{}));
        ResolveNativeMethod(method(instantFish.dragClass,"AuthorityOnTick",false,"System.Void",{}));
        Ptr dragNode=FindClass(game,"miHoYo.HYG.Entities","FishingDragTaskNode");
        ResolveNativeMethod(method(dragNode,"TaskEventHandler_OnSuccess",false,"System.Void",{}));
        instantFish.dragRemoteOffset=field(replicatedTask,"E7FE496FC0CBE81D","System.Boolean",1);
        instantFish.dragInitializedOffset=field(instantFish.dragClass,"_activeSuccess","System.Boolean",1);
        instantFish.dragFishOffset=field(instantFish.dragClass,"fish",entity,16);
        instantFish.dragRodOffset=field(instantFish.dragClass,"_fishingRod","miHoYo.HYG.Entities.FishingRod",8);
        // Audio cleanup is optional: a mismatch must not break working catches.
        try {
            Ptr audio=FindClass(game,"miHoYo.HYG.LuaBridge","CsAudioManagerUtil");
            Ptr reset=method(audio,"SetRTPC",true,"System.Void",{"System.UInt32","System.Single","System.UInt32","UnityEngine.GameObject"});
            ResolveNativeMethod(reset);
            instantFish.setReelRtpc=reset;
            Log("[FISH-AUDIO] RTPC=40507D13; CsAudioManagerUtil.SetRTPC resolved by metadata");
        } catch(const std::exception& e) { Log("[FISH-AUDIO] Cleanup unavailable: %s",e.what()); }
        auto hook=[&](Ptr address,Ptr detour,Ptr* original) {
            auto status=MH_CreateHook(address,detour,original);
            if(status!=MH_OK) throw std::runtime_error(std::string("Instant hook create: ")+MH_StatusToString(status)); hooks.push_back(address);
        };
        hook(node,reinterpret_cast<Ptr>(InstantNodeHook),reinterpret_cast<Ptr*>(&instantFish.originalNode));
        hook(get,reinterpret_cast<Ptr>(InstantCatchHook),reinterpret_cast<Ptr*>(&instantFish.originalCatch));
        hook(reply,reinterpret_cast<Ptr>(InstantReplyHook),reinterpret_cast<Ptr*>(&instantFish.originalReply));
        hook(dragTick,reinterpret_cast<Ptr>(InstantDragTickHook),reinterpret_cast<Ptr*>(&instantFish.originalDragTick));
        hook(dragActivate,reinterpret_cast<Ptr>(InstantDragActivateHook),reinterpret_cast<Ptr*>(&instantFish.originalDragActivate));
        for(Ptr address:hooks) { auto status=MH_EnableHook(address); if(status!=MH_OK) throw std::runtime_error(std::string("Instant hook enable: ")+MH_StatusToString(status)); }
        fishingInstantReady=true;
        Log("[FISH-INSTANT] Dynamic metadata hooks and bool-output call-chain ready; local initialized tasks only");
    } catch(const std::exception& e) {
        fishingInstantReady=false;
        for(Ptr address:hooks) { MH_DisableHook(address); MH_RemoveHook(address); }
        instantFish.error=e.what(); Log("[FISH-INSTANT] Unavailable: %s",e.what());
    }
}
