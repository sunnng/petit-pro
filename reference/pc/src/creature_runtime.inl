// Optional range-collection extension. No raw enum guesses or local destruction.
struct CreatureCollectBindings {
    bool ready{},tagsReady{};
    Ptr catchNet{},catchBeach{},catchable{},tool{},toolMake{},gallery{},attackRequest{};
    std::array<Ptr,9> fields{};
    std::array<uint32_t,9> tags{}; // beach, insect, pliers, net, actions, sea-life fallback, fish, rod
} creatureApi;
void InitCreatureCollect(Ptr game) {
    try {
        const char* entity=OBFS("miHoYo.HYG.Entities.Entity");
        Ptr net=FindClass(game,OBFS(""),OBFS("InsectNet")),creature=FindClass(game,OBFS(""),OBFS("Creature")),
            tool=FindClass(game,OBFS(""),OBFS("Tool")),types=FindClass(game,OBFS("miHoYo.HYG.GameplayTags"),OBFS("EntityTagTags")),
            actions=FindClass(game,OBFS("miHoYo.HYG.GameplayTags"),OBFS("InteractionTags"));
        creatureApi.catchNet=Method(net,OBFS("GasSendCatchByNetReq"),"System.Void",{entity,entity});
        Ptr sea=FindClass(game,OBFS(""),OBFS("SeaHunting"));
        creatureApi.catchBeach=Method(sea,OBFS("SendSeaHuntingSucceededMsg"),"System.Void",{entity,entity});
        EspSignature(creatureApi.catchBeach,true,"System.Void",{entity,entity});
        ResolveNativeMethod(creatureApi.catchBeach);
        creatureApi.catchable=Method(creature,OBFS("IsBioBeachCatchable"),"System.Boolean",{entity});
        creatureApi.tool=Method(tool,OBFS("GetCurrentHodingToolEntity"),entity,{entity});
        creatureApi.toolMake=Method(tool,OBFS("GetCurrentHodingToolMakeGuid"),"System.UInt64",{entity});
        creatureApi.gallery=Method(creature,OBFS("IsInOmniGallery"),"System.Boolean",{});
        EspSignature(creatureApi.catchNet,true,"System.Void",{entity,entity});
        EspSignature(creatureApi.catchable,true,"System.Boolean",{entity});
        EspSignature(creatureApi.tool,true,entity,{entity});
        EspSignature(creatureApi.toolMake,true,"System.UInt64",{entity});
        EspSignature(creatureApi.gallery,true,"System.Boolean",{});
        ResolveNativeMethod(creatureApi.catchNet);
        ResolveNativeMethod(creatureApi.catchable);
        ResolveNativeMethod(creatureApi.tool);
        ResolveNativeMethod(creatureApi.toolMake);
        Ptr extension=FindClass(game,OBFS("miHoYo.HYG.Network"),OBFS("NetHandleExtension"));
        creatureApi.attackRequest=Method(extension,OBFS("Request_PlayAttackReq"),"System.Void",{
            "miHoYo.HYG.Network.NetHandler","System.UInt64","System.UInt64","System.UInt64",
            "miHoYo.HYG.Network.NetHandleExtension.Attack_Type","System.UInt32","System.Boolean","System.Boolean",
            "System.Action<Proto.MapPlayAttackRsp>"});
        EspSignature(creatureApi.attackRequest,true,"System.Void",{
            "miHoYo.HYG.Network.NetHandler","System.UInt64","System.UInt64","System.UInt64",
            "miHoYo.HYG.Network.NetHandleExtension.Attack_Type","System.UInt32","System.Boolean","System.Boolean",
            "System.Action<Proto.MapPlayAttackRsp>"});
        ResolveNativeMethod(creatureApi.attackRequest);
        const char* names[]={OBFS("organism_animal_sealife_ctidalcreaturecategory"),
            OBFS("organism_animal_landcreature_insect"),OBFS("chandheldtool_handheldtool_tool_pliers"),
            OBFS("chandheldtool_handheldtool_tool_insectnet"),OBFS("interaction_avatar_tool_catch_reachpliers"),
            OBFS("interaction_avatar_tool_catch_insectnet"),OBFS("organism_animal_sealife"),
            OBFS("organism_animal_fish"),OBFS("chandheldtool_handheldtool_tool_fishingrod")};
        for(size_t i=0;i<creatureApi.fields.size();++i) creatureApi.fields[i]=CollectTagField(i<4||i>=6?types:actions,names[i]);
        creatureApi.ready=true;
        InitBeachFeedback(game);
        Log("[CREATURE] v28 ready: original SeaHunting + callback; experimental idle-rod fish requests; net route unchanged");
    } catch(const std::exception& e) { creatureApi.ready=false; Log("[CREATURE] Unavailable: %s",e.what()); }
}
bool CreatureEnsureTags() {
    if(!creatureApi.ready) return false;
    if(creatureApi.tagsReady) return true;
    for(size_t i=0;i<creatureApi.fields.size();++i) {
        collectApi.staticGet(creatureApi.fields[i],&creatureApi.tags[i]); bool valid{};
        if(!creatureApi.tags[i]||!TryInvokeValue(collectApi.tagValid,&creatureApi.tags[i],nullptr,valid)||!valid) return false;
    }
    if(creatureApi.tags[0]==creatureApi.tags[1]||creatureApi.tags[2]==creatureApi.tags[3]||creatureApi.tags[4]==creatureApi.tags[5]) return false;
    creatureApi.tagsReady=true; return true;
}
bool CreatureHasType(EspEntity& entity,uint32_t config,uint32_t tag,bool& result) {
    result=false; Ptr args[]={entity.data(),&tag};
    if(!TryInvokeValue(collectApi.hasTag,nullptr,args,result)) return false;
    if(result) return true;
    if(!treeApi.ready||!config) return false;
    Ptr cfg[]={&config,&tag}; return TryInvokeValue(treeApi.configHasTag,nullptr,cfg,result);
}
void BeachDiagnostic(unsigned reason,EspEntity& entity,uint32_t config,bool slot,bool catchable) {
    // Independent budgets per reason: busy targets cannot hide tool/type errors.
    static std::array<ULONGLONG,7> next{};
    static constexpr const char* reasons[]={"catchability-read-failed","not-catchable-now","gallery-or-read-failed",
        "eligible","held-tool-read-failed","wrong-held-tool-type","tool-make-guid-missing"};
    if(reason>=next.size()) return;
    auto now=GetTickCount64(); if(now<next[reason]) return; next[reason]=now+5000;
    Log("[BEACH-DIAG] %s entity=%llu serial=%u config=%u slot=%d catchable=%d; capture calls remain unconfirmed",
        reasons[reason],EspGuid(entity),EspSerial(entity),config,slot,catchable);
}
void InspectRangeCreature(EspEntity& entity,ResourceInfo& resource,unsigned mask,FarPickupSnapshot& stats) {
    auto& f=resource.facts;
    if(!(mask&FarCreatureMask)||!f.valid||!f.active||ResourceExcluded(f)||f.tree||f.flower||f.crop||f.drop||!CreatureEnsureTags()) return;
    // Classify both families even if one switch is off, so a creature never falls
    // through to generic pickup when its own category is disabled.
    bool beachRead=CreatureHasType(entity,resource.config,creatureApi.tags[0],f.beach);
    if(beachRead&&!f.beach) beachRead=CreatureHasType(entity,resource.config,creatureApi.tags[6],f.beach);
    if(!beachRead||!CreatureHasType(entity,resource.config,creatureApi.tags[1],f.insect)||
        !CreatureHasType(entity,resource.config,creatureApi.tags[7],f.fish)) { f.valid=false; return; }
    if(f.fish) f.beach=false; // Fish is its own family; never a pliers beach creature.
    unsigned families=unsigned(f.beach)+unsigned(f.insect)+unsigned(f.fish);
    if(families!=1) { if(families>1) f.valid=false; return; }
    if(f.beach) ++stats.beachSeen;
    bool gallery{};
    if(!TryInvokeValue(creatureApi.gallery,nullptr,nullptr,gallery)||gallery) {
        f.valid=false; if(f.beach) BeachDiagnostic(2,entity,resource.config,false,false); return;
    }
    // Fish have no net/pliers interaction slot. The capture route sends the game's
    // own real-fish request while a rod is held; display-box fish are excluded
    // earlier by the client-created (IsCreatedByServer) filter.
    if(f.fish) { f.creatureCatchable=true; return; }
    unsigned index=f.beach?4:5; bool slot{}; Ptr args[]={entity.data(),&creatureApi.tags[index]};
    bool slotKnown=TryInvokeValue(collectApi.hasSlot,nullptr,args,slot);
    if(slotKnown&&slot) resource.slots|=1u<<(f.beach?6:7);
    if(f.beach) {
        Ptr one[]={entity.data()}; bool known=TryInvokeValue(creatureApi.catchable,nullptr,one,f.creatureCatchable);
        if(!slotKnown||!slot) ++stats.beachNoSlot;
        if(known&&f.creatureCatchable) ++stats.beachReady; else ++stats.beachNotCatchable;
        BeachDiagnostic(!known?0:!f.creatureCatchable?1:3,entity,resource.config,slotKnown&&slot,f.creatureCatchable);
    } else f.creatureCatchable=slotKnown&&slot;
}
bool ReadCreatureTool(EspEntity& player,CollectKind kind,CreatureToolIdentity& identity) {
    identity={};
    if(!CreatureEnsureTags()||!IsCreatureCollection(kind)) return false;
    EspEntity tool{}; bool valid{},matches{}; uint32_t config{}; Ptr args[]={player.data()};
    if(!TryInvokeValue(creatureApi.tool,nullptr,args,tool)||!EspGuid(tool)||
        !TryInvokeValue(validGet,tool.data(),nullptr,valid)||!valid||
        !TryInvokeValue(treeApi.configId,tool.data(),nullptr,config)) {
        if(kind==CollectKind::Beach) BeachDiagnostic(4,tool,config,false,false); return false;
    }
    uint64_t make{};
    unsigned tagIndex=kind==CollectKind::Beach?2:kind==CollectKind::Fish?8:3;
    if(!CreatureHasType(tool,config,creatureApi.tags[tagIndex],matches)||!matches) {
        if(kind==CollectKind::Beach) BeachDiagnostic(5,tool,config,false,false); return false;
    }
    if(!TryInvokeValue(creatureApi.toolMake,nullptr,args,make)||!make) {
        if(kind==CollectKind::Beach) BeachDiagnostic(6,tool,config,false,false); return false;
    }
    if(kind==CollectKind::Fish) {
        EspEntity fisher{}; Ptr rod{}; std::string stage;
        if(!TryLocalFishingRod(fisher,rod)||EspGuid(fisher)!=EspGuid(player)||EspSerial(fisher)!=EspSerial(player)||
            !TryFishingStage(rod,stage)||ParseFishStage(stage.c_str())!=FishStage::Idle) {
            static ULONGLONG next{};
            auto now=GetTickCount64(); if(now>=next) {
                Log("[FISH-RANGE-DIAG] Rod not idle / state unavailable: stage=%s; request skipped",stage.empty()?"unavailable":stage.c_str());
                next=now+5000;
            }
            return false;
        }
    }
    identity={EspGuid(tool),make,EspSerial(tool)}; return true;
}
