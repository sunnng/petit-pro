// Observe the actual Axe callbacks; both use the same generic rejection tip
// for almost every error. Keep the original callbacks and their success events.
struct AxeReplyBinding {
    Ptr closure{},response{}; size_t ownerOffset{},targetOffset{},codeOffset{}; bool ready{};
    void (*original)(Ptr,Ptr,Ptr){};
} axeReplies[2];
void ObserveAxeReply(Ptr closure,Ptr response,bool mine) {
    const auto& binding=axeReplies[mine?1:0];
    if(!binding.ready||!closure||!response||api.objectClass(closure)!=binding.closure||api.objectClass(response)!=binding.response) return;
    EspEntity owner{},target{}; int code{};
    memcpy(owner.data(),static_cast<unsigned char*>(closure)+binding.ownerOffset,owner.size());
    memcpy(target.data(),static_cast<unsigned char*>(closure)+binding.targetOffset,target.size());
    memcpy(&code,static_cast<unsigned char*>(response)+binding.codeOffset,sizeof(code));
    AxeRequestIdentity id{EspGuid(owner),EspGuid(target),EspSerial(owner),EspSerial(target),mine};
    bool matched=rangeAxePipeline.Reply(id,code,GetTickCount64());
    Log("[AXE-REPLY] route=%s target=%llu serial=%u retcode=%d pending-match=%d; original callback retained",
        mine?"mine":"tree",id.target,id.targetSerial,code,matched);
}
void GuardAxeReply(Ptr closure,Ptr response,bool mine) {
    __try { ObserveAxeReply(closure,response,mine); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        Log("[AXE-REPLY] Unreadable response; ignored");
    }
}
void AxeTreeReplyHook(Ptr closure,Ptr response,Ptr method) {
    try { GuardAxeReply(closure,response,false); } catch(...) {}
    axeReplies[0].original(closure,response,method);
}
void AxeMineReplyHook(Ptr closure,Ptr response,Ptr method) {
    try { GuardAxeReply(closure,response,true); } catch(...) {}
    axeReplies[1].original(closure,response,method);
}
void InitAxeFeedback(Ptr game) {
    for(unsigned i=0;i<2;++i) {
        auto& binding=axeReplies[i]; Ptr address{}; bool created=false;
        try {
            Ptr common=FindImage("Assembly-Common.dll");
            const char* callback=i?"<AttackMineToServer>b__0":"<AttackTreeToServer>b__0";
            binding.closure=FindClass(game,"",i?"<>c__DisplayClass6_0":"<>c__DisplayClass5_0",callback);
            binding.response=FindClass(common,"Proto","MapPlayAttackRsp");
            binding.ownerOffset=InstanceField(binding.closure,"owner","miHoYo.HYG.Entities.Entity",entitySize);
            binding.targetOffset=InstanceField(binding.closure,"target","miHoYo.HYG.Entities.Entity",entitySize);
            binding.codeOffset=InstanceField(binding.response,"retcode_","System.Int32",sizeof(int));
            Ptr method=Method(binding.closure,callback,"System.Void",{"Proto.MapPlayAttackRsp"});
            EspSignature(method,false,"System.Void",{"Proto.MapPlayAttackRsp"});
            address=ResolveNativeMethod(method);
            auto status=MH_CreateHook(address,reinterpret_cast<Ptr>(i?AxeMineReplyHook:AxeTreeReplyHook),reinterpret_cast<Ptr*>(&binding.original));
            if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
            created=true; status=MH_EnableHook(address);
            if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
            binding.ready=true;
            Log("[AXE-REPLY] %s observer ready",i?"mine":"tree");
        } catch(const std::exception& ex) {
            if(created) { MH_DisableHook(address); MH_RemoveHook(address); }
            Log("[AXE-REPLY] %s unavailable: %s",i?"mine":"tree",ex.what());
        }
    }
}
// Observe the real pliers response without replacing its success event.
Ptr beachResponseClass{},beachClosureClass{};
size_t beachRetcodeOffset{},beachGuidOffset{},shakeRetcodeOffset{},shakeTargetOffset{};
void (*originalBeachReply)(Ptr,Ptr){};
void ObserveBeachReply(Ptr closure,Ptr response) {
    if(!farPickupEnabled||!closure||!response||api.objectClass(closure)!=beachClosureClass||
        api.objectClass(response)!=beachResponseClass) return;
    int code{}; uint64_t guid{};
    memcpy(&code,static_cast<unsigned char*>(response)+beachRetcodeOffset,4);
    memcpy(&guid,static_cast<unsigned char*>(closure)+beachGuidOffset,8);
    rangeBeachLastReply=code; ++rangeBeachReplyCount;
    Log("[BEACH-REPLY] target=%llu retcode=%d source=game-callback attribution=UNKNOWN; original callback preserved",guid,code);
}
void GuardBeachReply(Ptr closure,Ptr response) {
    __try { ObserveBeachReply(closure,response); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        Log("[BEACH-REPLY] Invalid response; observation skipped");
    }
}
void BeachReplyHook(Ptr closure,Ptr response) {
    GuardBeachReply(closure,response);
    originalBeachReply(closure,response);
}
void InitBeachFeedback(Ptr game) {
    Ptr address{}; bool created=false;
    try {
        Ptr common=FindImage("Assembly-Common.dll"); if(!common) throw std::runtime_error("Beach response assembly missing");
        beachResponseClass=FindClass(common,"Proto","MapPlayAttackRsp");
        beachClosureClass=FindClass(game,"","<>c__DisplayClass0_0","<SendSeaHuntingSucceededMsg>b__0");
        beachRetcodeOffset=InstanceField(beachResponseClass,"retcode_","System.Int32",4);
        beachGuidOffset=InstanceField(beachClosureClass,"creatureGuid","System.UInt64",8);
        Ptr method=Method(beachClosureClass,"<SendSeaHuntingSucceededMsg>b__0","System.Void",{"Proto.MapPlayAttackRsp"});
        EspSignature(method,false,"System.Void",{"Proto.MapPlayAttackRsp"});
        address=ResolveNativeMethod(method);
        auto status=MH_CreateHook(address,reinterpret_cast<Ptr>(BeachReplyHook),reinterpret_cast<Ptr*>(&originalBeachReply));
        if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
        created=true; status=MH_EnableHook(address);
        if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
        Log("[BEACH-REPLY] Dynamic observer=%p; original callbacks retained",address);
    } catch(const std::exception& ex) {
        if(created) { MH_DisableHook(address); MH_RemoveHook(address); }
        Log("[BEACH-REPLY] Observer unavailable: %s",ex.what());
    }
}
// Observe the original shake callback. It shows the same tip for every reply
// except 0 and 169, so UI text alone cannot identify the actual failure.
Ptr shakeResponseClass{};
void (*originalShakeReply)(Ptr,Ptr){};
void ObserveShakeReply(Ptr response) {
    if(!farPickupEnabled||!response||api.objectClass(response)!=shakeResponseClass) return;
    int code{}; uint64_t target{};
    memcpy(&code,static_cast<unsigned char*>(response)+shakeRetcodeOffset,sizeof(code));
    memcpy(&target,static_cast<unsigned char*>(response)+shakeTargetOffset,sizeof(target));
    rangeShakeLastReply=code; ++rangeShakeReplyCount;
    bool matched=rangeShakePipeline.Reply(target,code,GetTickCount64());
    Log("[PICKUP-SHAKE-REPLY] target=%llu retcode=%d pending-match=%d source=game-callback attribution=UNKNOWN; original callback preserved",
        target,code,matched);
}
void GuardObserveShakeReply(Ptr response) {
    __try { ObserveShakeReply(response); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        Log("[PICKUP-SHAKE-REPLY] Invalid response; observation skipped");
    }
}
void ShakeReplyHook(Ptr closure,Ptr response) {
    try { GuardObserveShakeReply(response); } catch(...) {}
    originalShakeReply(closure,response); // Preserve game behavior, including rejection UI.
}
void InitCollectFeedback(Ptr game) {
    Ptr address{}; bool created=false;
    try {
        Ptr common=FindImage("Assembly-Common.dll"); if(!common) throw std::runtime_error("Shake response assembly missing");
        shakeResponseClass=FindClass(common,"Proto","MapPlayAttackRsp");
        shakeRetcodeOffset=InstanceField(shakeResponseClass,"retcode_","System.Int32",4);
        shakeTargetOffset=InstanceField(shakeResponseClass,"objGUID_","System.UInt64",8);
        Ptr closure=FindClass(game,"","<>c","<ShakeTreeCall>b__3_0");
        Ptr method=Method(closure,"<ShakeTreeCall>b__3_0","System.Void",{"Proto.MapPlayAttackRsp"});
        EspSignature(method,false,"System.Void",{"Proto.MapPlayAttackRsp"});
        address=ResolveNativeMethod(method);
        auto status=MH_CreateHook(address,reinterpret_cast<Ptr>(ShakeReplyHook),reinterpret_cast<Ptr*>(&originalShakeReply));
        if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
        created=true; status=MH_EnableHook(address);
        if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status));
        Log("[PICKUP-SHAKE-REPLY] Dynamic observer=%p; original callbacks retained",address);
    } catch(const std::exception& ex) {
        if(created) { MH_DisableHook(address); MH_RemoveHook(address); }
        Log("[PICKUP-SHAKE-REPLY] Observer unavailable: %s",ex.what());
    }
}
