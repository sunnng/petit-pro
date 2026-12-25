// All calls run on the Unity window thread. Resource presses and the game's
// tree-shake helper own their normal requests; no fabricated packets or rewards.
struct CollectBindings {
    bool ready{}, faulted{}, tagsReady{};
    Ptr manager{}, all{}, listClass{}, listCount{}, listItem{}, active{}, realPosition{};
    Ptr isPlayer{}, isNpc{}, isDrop{}, blacklist{}, hasTag{}, current{}, tagValid{};
    Ptr buttonPress{}, buttonPhase{}; int phaseDown{},phaseUp{};
    Ptr pickupRequest{}, netInstance{}, netPreCheck{};
    Ptr attackTree{}, attackMine{};
    Ptr axePosition{}, axeCanStand{}, axeSearchSlots{}, axeSlotListClass{}, axeSlotCount{}, axeSlotItem{};
    Ptr axeSetRotation{}, axeForward{}, axeRadius{};
    Ptr flowerInfo{}, flowerHarvested{}, flowerClass{}, flowerRequest{}, harvestCall{};
    Ptr hasSlot{}, interactionPosition{}, bestSlot{}, canInteract{}, harvesting{}, switching{}, editing{};
    Ptr createdByServer{};
    void (*staticGet)(Ptr,Ptr){};
    int (*fieldFlags)(Ptr){}; Ptr (*fieldType)(Ptr){};
    std::array<Ptr,8> actionFields{}; std::array<uint32_t,8> actions{};
    std::array<Ptr,19> typeFields{}; std::array<uint32_t,19> types{};
    std::string error;
} collectApi;
#include "collect_feedback.inl"
// Keep this order paired with CollectClassify's semantic checks below.
const char* collectTypeNames[]={OBFS("furniture"),OBFS("specialitem"),
    OBFS("organism_plant_lowplant_flower"),OBFS("organism_plant_lowplant_flowerplant"),
    OBFS("organism_plant_crop"),OBFS("organism_plant_crop_growingcrop"),OBFS("organism_plant_crop_dyingcrop"),
    OBFS("sourcematerial"),OBFS("ingredients"),OBFS("organism_plant_lowplant_mushroom"),
    OBFS("organism_plant_lowplant_wildvegetable"),OBFS("sourcematerial_twig"),OBFS("organism_plant_lowplant_grass"),
    OBFS("organism_animal_landcreature_insect"),OBFS("organism_animal_fish"),OBFS("organism_animal_sealife_ctidalcreaturecategory"),
    OBFS("sourcematerial_fruit"),OBFS("ingredients_ingredients_vegetarian_ingredients_fruit"),OBFS("food_food_variety_food_variety_fruit")};
const char* collectActionNames[]={OBFS("interaction_avatar_tool_pickflower"),
    OBFS("interaction_avatar_tool_harvest"),OBFS("interaction_avatar_tool_harvest_king"),
    OBFS("interaction_avatar_tool_pick_dew"),OBFS("interaction_avatar_tool_pick"),OBFS("interaction_avatar_tool_shake"),
        OBFS("interaction_avatar_tool_cut"),
        OBFS("interaction_avatar_tool_mine")};
struct CollectCandidate { EspEntity entity{}; uint32_t tag{}; CollectKind kind{CollectKind::None}; float distance{}; ULONGLONG seen{}; int fruitCount{-1}; bool drop{}; Vec3 position{}; };
std::vector<EspEntity> collectEntities;
std::unordered_map<uint64_t,CollectCandidate> collectCandidates;
CollectCooldown collectCooldown;
size_t collectCursor{};
uintptr_t collectScene{};
uint64_t collectPlayer{}; uint32_t collectSerial{};
ULONGLONG collectRefresh{}, collectNext{}, collectNextLog{};
ULONGLONG collectFaultRetryAt{}, collectFaultWindowStart{};
unsigned collectFaultCount{};
bool collectPersistentFault{};

Ptr CollectTagField(Ptr cls,const char* name) {
    Ptr it{};
    while(Ptr field=api.fields(cls,&it)) if(!strcmp(api.fieldName(field),name)) {
        if(!(collectApi.fieldFlags(field)&0x10)||strcmp(api.typeName(collectApi.fieldType(field)),"miHoYo.HYG.GameplayTags.GameplayTag"))
            throw std::runtime_error("Collect tag field type/static mismatch");
        return field;
    }
    throw std::runtime_error(std::string("Collect tag missing: ")+name);
}
void InitCreatureCollect(Ptr game);
void InitCollectionAssist(Ptr game);
void InitCollect(Ptr game) {
    try {
        constexpr const char* e="miHoYo.HYG.Entities.Entity", *t="miHoYo.HYG.GameplayTags.GameplayTag";
        Ptr interaction=FindClass(game,"","Interaction"), query=FindClass(game,"miHoYo.HYG.Entities","EntityQueryExtension");
        Ptr entity=FindClass(game,"miHoYo.HYG.Entities","Entity"), tags=FindClass(game,"miHoYo.HYG.GameplayTags","GameplayTag");
        Ptr entities=FindClass(game,"","Entities"), manager=FindClass(game,"miHoYo.HYG.Entities","EntityManager");
        Ptr farming=FindClass(game,"miHoYo.HYG","QuickFarmingModule"), utilities=FindClass(game,"miHoYo.HYG.Entities","GameplayUtilities");
        uint32_t align{};
        if(api.valueSize(tags,&align)!=4) throw std::runtime_error("Collect GameplayTag layout mismatch");
        Bind(collectApi.staticGet,"il2cpp_field_static_get_value");
        Bind(collectApi.fieldFlags,"il2cpp_field_get_flags"); Bind(collectApi.fieldType,"il2cpp_field_get_type");
        auto method=[&](Ptr c,const char* name,const char* result,std::initializer_list<const char*> args,bool stat=true) {
            Ptr m=Method(c,name,result,args); EspSignature(m,stat,result,args); return m;
        };
        auto prop=[&](Ptr c,const char* name,const char* result) { Ptr m=Property(c,name); EspSignature(m,false,result,{}); return m; };
        collectApi.manager=method(entities,"GetCurrentSceneEntityManager","miHoYo.HYG.Entities.EntityManager",{});
        collectApi.all=method(manager,"DontUseThis_GetAllEntity","System.Collections.Generic.List<miHoYo.HYG.Entities.Entity>",{},false);
        collectApi.active=prop(entity,"IsActive","System.Boolean");
        // Client-created entities (vivarium/display/rack models) are visual
        // decorations, never world collectables. Optional binding: never disable
        // collection if this build lacks the property.
        try { Ptr created=Property(entity,"IsCreatedByServer"); if(created) collectApi.createdByServer=created; }
        catch(const std::exception&) { collectApi.createdByServer=nullptr; }
        collectApi.realPosition=method(query,"GetRealPosition","UnityEngine.Vector3",{e});
        collectApi.isPlayer=method(query,"IsPlayer","System.Boolean",{e,"System.Boolean"});
        collectApi.isNpc=method(query,"IsNpc","System.Boolean",{e});
        collectApi.isDrop=method(query,"IsDropItem","System.Boolean",{e});
        collectApi.hasTag=method(query,"HasTag","System.Boolean",{e,t});
        collectApi.blacklist=method(farming,"IsPickupBlacklisted","System.Boolean",{e});
        collectApi.harvesting=method(farming,"IsHarvesting","System.Boolean",{});
        collectApi.switching=method(farming,"IsToolSwitching","System.Boolean",{});
        collectApi.editing=method(utilities,"IsInFurnitureEditMode","System.Boolean",{});

        collectApi.current=method(interaction,"GetCurrentInteractTag",t,{e});
        collectApi.tagValid=prop(tags,"IsValid","System.Boolean");
        collectApi.buttonPhase=method(interaction,OBFS("SimulateButtonPhase"),"System.Void",{e,t,"miHoYo.HYG.Entities.InteractionButtonPhase"});
        collectApi.buttonPress=method(interaction,OBFS("SimulateButtonPress"),"System.Void",{e,e,t,"System.Action<System.Boolean,System.Int32>","System.Boolean"});
        Ptr phase=FindClass(game,"miHoYo.HYG.Entities","InteractionButtonPhase"), phaseIt{}; bool downFound=false, upFound=false;
        while(Ptr f=api.fields(phase,&phaseIt)) {
            const char* name=api.fieldName(f); bool down=!strcmp(name,"Down"),up=!strcmp(name,"ShortUp");
            if(!down&&!up) continue;
            if(!(collectApi.fieldFlags(f)&0x40)||strcmp(api.typeName(collectApi.fieldType(f)),"miHoYo.HYG.Entities.InteractionButtonPhase"))
                throw std::runtime_error("Interaction phase literal mismatch");
            int value{}; collectApi.staticGet(f,&value);
            if(down) { collectApi.phaseDown=value; downFound=true; } else { collectApi.phaseUp=value; upFound=true; }
        }
        if(!downFound||!upFound||collectApi.phaseDown==collectApi.phaseUp) throw std::runtime_error("Interaction button phases unavailable");
        collectApi.hasSlot=method(interaction,"HasSlot","System.Boolean",{e,t});
        collectApi.interactionPosition=method(query,"GetPosition","UnityEngine.Vector3",{e});
        collectApi.bestSlot=method(interaction,"GetBestSlotByTag","System.Int32",{e,e,t});
        collectApi.canInteract=method(interaction,"CanInteractFrom","System.Boolean",{e,"UnityEngine.Vector3",e,t});
        try {
            Ptr net=FindClass(game,"miHoYo.HYG.Network","NetHandler"), extension=FindClass(game,"miHoYo.HYG.Network","NetHandleExtension");
            collectApi.netInstance=Property(net,"instance");
            EspSignature(collectApi.netInstance,true,"miHoYo.HYG.Network.NetHandler",{});
            collectApi.netPreCheck=method(net,"PreCheck","System.Boolean",{},false);
            Ptr request=method(extension,OBFS("Request_PickUpEntityReq"),"System.Void",{
                "miHoYo.HYG.Network.NetHandler","System.UInt64","System.Boolean","System.UInt64","System.Action<Proto.PickUpEntityRsp>"});
            ResolveNativeMethod(request);
            ResolveNativeMethod(collectApi.netPreCheck);
            collectApi.pickupRequest=request;
            auto pickupStatus=farPickup.Read(); pickupStatus.available=true; farPickup.Write(pickupStatus);
            Log("[PICKUP] dynamic full pickup request; explicit local picker GUID, isNpc=false, target GUID; no UI reach gate");
        } catch(const std::exception& ex) { Log("[PICKUP] One-shot unavailable: %s",ex.what()); }
        try {
            Ptr common=FindImage("Assembly-Common.dll"); if(!common) throw std::runtime_error("Flower state assembly missing");
            Ptr ui=FindClass(game,"miHoYo.HYG.UI","CsUIUtil"), task=FindClass(game,"",OBFS("A2E45086A31F6E82"));
            Ptr extension=FindClass(game,"miHoYo.HYG.Network","NetHandleExtension");
            collectApi.flowerClass=FindClass(common,"Proto","FlowerEntityInfo");
            collectApi.flowerInfo=method(ui,OBFS("GetFlowerInfoByGuid"),"Proto.FlowerEntityInfo",{"System.UInt64"});
            collectApi.flowerHarvested=prop(collectApi.flowerClass,"IsHarvested","System.Boolean");
            Ptr send=method(task,OBFS("F9D018765431BD15"),"System.Void",{},false);
            Ptr request=method(extension,OBFS("Request_PlayAttackReq"),"System.Void",{
                "miHoYo.HYG.Network.NetHandler","System.UInt64","System.UInt64","System.UInt64",
                "miHoYo.HYG.Network.NetHandleExtension.Attack_Type","System.UInt32","System.Boolean","System.Boolean",
                "System.Action<Proto.MapPlayAttackRsp>"});
            ResolveNativeMethod(collectApi.flowerInfo);
            ResolveNativeMethod(send);
            ResolveNativeMethod(request);
            collectApi.flowerRequest=request; // Publish only after all optional bindings validate.
            Log("[PICKUP-FLOWER] v17 verified sub-entity operation 12; requires flower identity and known unharvested FlowerEntityInfo; game effect UNVERIFIED");
        } catch(const std::exception& ex) { Log("[PICKUP-FLOWER] Disabled: %s",ex.what()); }
        // NOTE: Farming.CallHarvestToTarget is deliberately NOT called. It allocates
        // a managed callback closure for the harvest response; invoking it with a
        // null Action while the response arrives asynchronously can fault the game.
        // Crops stay on the game's own interaction (button) route.

        try {
            Ptr axe=FindClass(game,"","Axe");
            Ptr tree=method(axe,OBFS("AttackTreeToServer"),"System.Void",{e,e});
            Ptr mine=method(axe,OBFS("AttackMineToServer"),"System.Void",{e,e});
            ResolveNativeMethod(tree); ResolveNativeMethod(mine);
            collectApi.axePosition=method(interaction,"GetBestInteractionPosition","UnityEngine.Vector3",{e,e,t,"System.Int32"});
            collectApi.axeRadius=method(interaction,"GetBestInteractionRadius","System.Single",{e,e,t,"System.Int32"});
            collectApi.axeCanStand=method(interaction,"CanInteractAtPositionAutoForward","System.Boolean",{e,"UnityEngine.Vector3",e,t,"System.Int32"});
            Ptr info=FindClass(game,"miHoYo.HYG.Entities","InteractInfo");
            if(api.valueSize(info,&align)!=sizeof(AxeInteractionSlot)||
               InstanceField(info,"SlotId","System.Int32",4)!=2*sizeof(Ptr)||
               InstanceField(info,"Score","System.Single",4)!=2*sizeof(Ptr)+4)
                throw std::runtime_error("Axe InteractInfo layout mismatch");
            collectApi.axeSearchSlots=method(interaction,"SearchSlotsByTag",
                "System.Collections.Generic.List<miHoYo.HYG.Entities.InteractInfo>",{e,e,t,"System.Boolean"});
            Ptr util=FindClass(game,"miHoYo.HYG.UI","CsUIUtil");
            collectApi.axeSetRotation=method(util,"SetEntityRotationByGuid","System.Void",
                {"System.UInt64","System.Single","System.Single","System.Single","System.Single"});
            collectApi.axeForward=method(query,"TryGetForward","System.Boolean",{e,"UnityEngine.Vector3&"});
            collectApi.attackTree=tree; collectApi.attackMine=mine;
            InitAxeFeedback(game);
            Log("[AXE] v4: anchor-offset stand search, teleport and verified facing enabled; original request callbacks retained");
        } catch(const std::exception& ex) { Log("[AXE] Unavailable: %s",ex.what()); }
        Ptr actions=FindClass(game,"miHoYo.HYG.GameplayTags","InteractionTags"), types=FindClass(game,"miHoYo.HYG.GameplayTags","EntityTagTags");
        for(size_t i=0;i<collectApi.actions.size();++i) collectApi.actionFields[i]=CollectTagField(actions,collectActionNames[i]);
        for(size_t i=0;i<collectApi.types.size();++i) collectApi.typeFields[i]=CollectTagField(types,collectTypeNames[i]);
        collectApi.ready=true;
        InitCreatureCollect(game);
        InitCollectionAssist(game);
        InitCollectFeedback(game);
        Log("[COLLECT] v29: typed loose fruit exception; response-driven shake pipeline; target changes remain unattributed");
    } catch(const std::exception& ex) { collectApi.error=ex.what(); Log("[COLLECT] Unavailable: %s",ex.what()); }
    auto s=collection.Read(); s.available=collectApi.ready; s.error=collectApi.error; collection.Write(s);
    auto pickupStatus=farPickup.Read(); pickupStatus.available=collectApi.ready&&collectApi.pickupRequest; farPickup.Write(pickupStatus);
}
bool CollectReadTags() {
    if(collectApi.tagsReady) return true;
    auto read=[&](Ptr field,uint32_t& value) {
        collectApi.staticGet(field,&value); bool valid{};
        return value&&TryInvokeValue(collectApi.tagValid,&value,nullptr,valid)&&valid;
    };
    for(size_t i=0;i<collectApi.actions.size();++i) if(!read(collectApi.actionFields[i],collectApi.actions[i])) return false;
    for(size_t i=0;i<collectApi.types.size();++i) if(!read(collectApi.typeFields[i],collectApi.types[i])) return false;
    for(size_t i=0;i<collectApi.actions.size();++i) for(size_t j=0;j<i;++j)
        if(collectApi.actions[i]==collectApi.actions[j]) return false;
    collectApi.tagsReady=true;
    Log("[COLLECT] Tag IDs validated: flower=%u harvest=%u king=%u dew=%u pick=%u shake=%u",
        collectApi.actions[0],collectApi.actions[1],collectApi.actions[2],collectApi.actions[3],collectApi.actions[4],collectApi.actions[5]);
    return true;
}
struct PendingCollect { bool active{}; EspEntity target{}; CollectKind kind{}; uint32_t config{}; int fruit{-1}; ULONGLONG issued{}; uint64_t inputEpoch{}; } pendingCollect;
CollectPressSequence collectPress;
EspEntity collectPressTarget{}; uint32_t collectPressTag{};
void ClearCollect() {
    // Release the pending button first: dropping our state without telling the game
    // leaves its interaction open, which blocks every later collection attempt.
    if(collectPress.Active()) {
        Ptr ignored{};
        Ptr upArgs[]={collectPressTarget.data(),&collectPressTag,&collectApi.phaseUp};
        bool released=TryInvokeObject(collectApi.buttonPhase,nullptr,upArgs,ignored);
        Log("[COLLECT] ClearCollect releasing pending press (released=%d)",released?1:0);
    }
    collectPress.Clear(); pendingCollect={}; collectEntities.clear(); collectCandidates.clear(); collectCooldown.Clear(); collectCursor=0; collectRefresh=0;
}
// A scene transition can transiently fault a managed read (stale entity, reused
// boxed object, etc.). Pause briefly and retry instead of permanently disabling.
void RecordCollectFault(ULONGLONG now) {
    if(!collectFaultCount||now-collectFaultWindowStart>30000) { collectFaultWindowStart=now; collectFaultCount=0; }
    ++collectFaultCount;
    collectApi.faulted=true;
    collectFaultRetryAt=now+2000;
}
void CollectPersistentDisable(const char* message) {
    autoCollectTools=false; autoEatFood=false;
    farPickupEnabled=false; farPickupActive=false;
    auto pickupStatus=farPickup.Read(); pickupStatus.available=false; pickupStatus.status=message; farPickup.Write(pickupStatus);
    auto settings=collection.Settings(); settings.enabled=false; collection.Configure(settings);
    auto s=collection.Read(); s.available=false; s.error=message; collection.Write(s);
    collectApi.faulted=true;
}
bool TryCollectEntityValid(EspEntity& entity,bool& valid) {
    valid=false; if(!EspGuid(entity)) return true;
    if(!TryInvokeValue(validGet,entity.data(),nullptr,valid)) return false;
    if(!valid) return true;
    return TryInvokeValue(collectApi.active,entity.data(),nullptr,valid);
}
bool CollectEntityValid(EspEntity& entity) {
    bool valid{}; return TryCollectEntityValid(entity,valid)&&valid;
}
Vec3 CollectPosition(EspEntity& entity) {
    Ptr args[]={entity.data()};
    return ReadPositionOrInvalid([&](Vec3& value) { return TryInvokeValue(collectApi.realPosition,nullptr,args,value); });
}
bool CollectBusy(EspEntity& player) {
    Ptr args[]={player.data()}; uint32_t tag{}; bool busy{};
    static uint32_t lastTag{}; static ULONGLONG tagSince{}; static ULONGLONG nextLog{};
    auto note=[&](const char* why) {
        ULONGLONG now=GetTickCount64();
        if(now<nextLog) return;
        nextLog=now+3000;
        Log("[COLLECT] busy source: %s (tag=%u)",why,tag);
    };
    // Unknown busy state blocks dispatch; it is never treated as idle.
    if(!TryInvokeValue(collectApi.current,nullptr,args,tag)) { note("GetCurrentInteractTag read failed"); return true; }
    if(!TryInvokeValue(collectApi.tagValid,&tag,nullptr,busy)) { note("tagValid read failed"); return true; }
    if(busy) {
        const ULONGLONG now=GetTickCount64();
        if(tag!=lastTag) { lastTag=tag; tagSince=now; }
        // A scene transition can leave this tag stuck for minutes, which blocked the
        // whole pipeline (including the auto tool switch) until a manual pickup.
        // Treat an unchanged tag as stale and resume; a fresh tag still blocks.
        if(tag&&now-tagSince>5000) { note("stale interact tag ignored"); return false; }
        note("current interact tag is valid");
        return true;
    }
    lastTag=0; tagSince=0;
    for(Ptr method:{collectApi.harvesting,collectApi.switching,collectApi.editing}) {
        if(!TryInvokeValue(method,nullptr,nullptr,busy)) { note("busy helper read failed"); return true; }
        if(busy) { note(method==collectApi.harvesting?"IsHarvesting":method==collectApi.switching?"IsToolSwitching":"IsInFurnitureEditMode"); return true; }
    }
    return false;
}
struct ResourceInfo { CollectFacts facts; uint32_t config{}; unsigned slots{}; };
ResourceInfo CollectInspect(EspEntity& target) {
    ResourceInfo r; auto& f=r.facts;
    f.valid=f.active=CollectEntityValid(target); if(!f.valid) return r;
    // Client-created model (display box / rack / preview) is a decoration, not a
    // world resource. Soft check: an unreadable flag never excludes a real target.
    { bool created{}; if(collectApi.createdByServer&&TryInvokeValue(collectApi.createdByServer,target.data(),nullptr,created)&&!created) { f.clientOnly=true; return r; } }
    if(!CollectReadTags()||!TreeEnsureTags()||!TryInvokeValue(treeApi.configId,target.data(),nullptr,r.config)) return {};
    // Every classification read participates in validity. A failed blacklist or
    // live-state query must not turn into permission to collect this entity.
    auto read=[&](Ptr method,Ptr object,Ptr* args) {
        bool value{}; if(!TryInvokeValue(method,object,args,value)) f.valid=false; return value;
    };
    Ptr one[]={target.data()}; bool option=false; Ptr pa[]={target.data(),&option};
    f.player=read(collectApi.isPlayer,nullptr,pa); f.npc=read(collectApi.isNpc,nullptr,one);
    if(f.player||f.npc) return r;
    auto hasTag=[&](uint32_t tag) {
        bool match{}; if(!TryEntityHasType(target,r.config,tag,match)) f.valid=false; return match;
    };
    auto has=[&](size_t i){return hasTag(collectApi.types[i]);};
    f.farmingBlacklist=f.blacklisted=read(collectApi.blacklist,nullptr,one);
    f.furniture=has(0); f.specialItem=has(1);
    f.drop=read(collectApi.isDrop,nullptr,one);
    f.tree=hasTag(treeApi.treeTag);
    // Remaining chops decide whether a tree is still worth an axe hit (3 fresh, 0 done).
    if(f.tree) f.dropCount=TreeDropCount(target);
    f.fruit=has(16)||has(17)||has(18);
    for(unsigned i=0;i<collectApi.actions.size();++i) {
        if(!CollectInspectAction(f.tree,i)) continue;
        Ptr args[]={target.data(),&collectApi.actions[i]};
        if(read(collectApi.hasSlot,nullptr,args)) r.slots|=CollectSlotBit(i);
    }
    f.canMine=(r.slots&CollectMineSlot)!=0;
    if(f.canMine||f.tree) {
        static ULONGLONG nextTreeLog{};
        ULONGLONG at=GetTickCount64();
        if(at>=nextTreeLog) {
            nextTreeLog=at+3000;
            Log("[COLLECT] node config=%u tree=%d chops=%d mine=%d slots=0x%X",r.config,f.tree?1:0,f.dropCount,f.canMine?1:0,r.slots);
        }
    }
    f.flower=has(2)||has(3)||(r.slots&1);
    f.crop=CollectCropIdentity(has(4),f.flower,r.slots);
    f.blacklisted=f.farmingBlacklist&&!FruitPickupOverride(f,r.slots)&&!f.canMine&&!(f.tree&&(r.slots&CollectCutSlot));
    if(f.furniture||f.specialItem||(f.blacklisted&&!f.fruit&&!f.canMine)) return r;
    // Growth is a current entity state, not a permanent config type.
    auto live=[&](size_t i){Ptr args[]={target.data(),&collectApi.types[i]};return read(collectApi.hasTag,nullptr,args);};
    f.immatureCrop=f.crop&&(live(5)||live(6));
    f.naturalMaterial=f.fruit||has(7)||has(8)||has(9)||has(10)||has(11)||has(12);
    if(f.tree) { f.fruitCount=TreeFruitCount(target); f.shakeAllowed=TreeHasFruit(true,f.fruitCount)&&TreeCanShake(); }
    return r;
}
bool ResourceExcluded(const CollectFacts& f) { return f.player||f.npc||f.blacklisted||f.furniture||f.specialItem||f.clientOnly; }
#include "watering_runtime.inl"
#include "creature_runtime.inl"
struct ResourceCache { uint32_t serial{}; ULONGLONG at{}; std::string label; bool resource{}; EspResourceTraits traits; };
std::unordered_map<uint64_t,ResourceCache> resourceCache;
const char* CollectEspCreatureLabel(EspEntity& entity,uint32_t config) {
    constexpr const char* names[]={"Insect","Fish","Beach creature"};
    // Match the auto-collect catchability gate exactly so the ESP never advertises
    // a creature the collection loop would reject (or that has no usable route).
    if(!creatureApi.ready||!CreatureEnsureTags()) return nullptr;
    bool beach{},insect{},fish{};
    bool beachRead=CreatureHasType(entity,config,creatureApi.tags[0],beach);
    if(beachRead&&!beach) beachRead=CreatureHasType(entity,config,creatureApi.tags[6],beach);
    if(!beachRead||!CreatureHasType(entity,config,creatureApi.tags[1],insect)||
        !CreatureHasType(entity,config,creatureApi.tags[7],fish)) return nullptr;
    if(fish) beach=false; // Fish is its own family; never a pliers beach creature.
    if(unsigned(beach)+unsigned(insect)+unsigned(fish)!=1) return nullptr;
    if(fish) return names[1];
    if(beach) {
        Ptr one[]={entity.data()}; bool catchable{};
        if(!TryInvokeValue(creatureApi.catchable,nullptr,one,catchable)||!catchable) return nullptr;
        return names[2];
    }
    // Insect: require the catch-net interaction slot, mirroring the capture route.
    bool slot{}; Ptr args[]={entity.data(),&creatureApi.tags[5]};
    if(!TryInvokeValue(collectApi.hasSlot,nullptr,args,slot)||!slot) return nullptr;
    return names[0];
}
bool CollectEspResource(EspEntity& entity,std::string& label,EspResourceTraits& traits) {
    traits={};
    if(!collectApi.ready||collectApi.faulted) return false;
    auto now=GetTickCount64(); auto guid=EspGuid(entity); auto serial=EspSerial(entity);
    auto it=resourceCache.find(guid);
    if(it!=resourceCache.end()&&it->second.serial==serial&&now-it->second.at<1000) { label=it->second.label; traits=it->second.traits; return it->second.resource; }
    auto r=CollectInspect(entity); auto& f=r.facts;
    label.clear();
    if(WaterFlowerIdentity(f)&&ReadFlowerWater(entity).NeedsWater()) {
        traits={true,false,true}; label="Unwatered bud";
    } else if(f.valid&&f.active&&!ResourceExcluded(f)&&!f.tree) {
        traits={f.flower,f.crop};
        if(f.flower) label="Flower";
        else if(f.canMine) label="Ore";
        else if(f.crop) label=f.immatureCrop?"Crop (growing)":"Crop";
        else if(const char* creature=CollectEspCreatureLabel(entity,r.config)) label=creature;
        else if(r.slots&(1u<<3)) label="Dew";
        else if(f.naturalMaterial) label="Material";
        else if(f.drop) label="Drop";
    }
    if(resourceCache.size()>8192) resourceCache.clear();
    resourceCache[guid]={serial,now,label,!label.empty(),traits}; return !label.empty();
}
void RefreshEspResourceVisibility(EspEntity& entity,EspResourceVisibility& visibility,ULONGLONG now) {
    visibility.checked=now;
    if(!collectApi.ready||collectApi.faulted) return;
    if(visibility.traits.waterBud) { visibility.water=ReadFlowerWater(entity); return; }
    if(visibility.traits.flower&&collectApi.flowerInfo&&collectApi.flowerHarvested&&collectApi.flowerClass) {
        uint64_t guid=EspGuid(entity); Ptr args[]={&guid},info{}; bool harvested{};
        bool known=TryInvokeObject(collectApi.flowerInfo,nullptr,args,info)&&info&&
            api.objectClass(info)==collectApi.flowerClass&&TryInvokeValue(collectApi.flowerHarvested,info,nullptr,harvested);
        visibility.Flower(known,harvested);
    }
    if(visibility.traits.crop&&collectApi.tagsReady) {
        // Current live growing tag, not the permanent crop config tag or name.
        Ptr args[]={entity.data(),&collectApi.types[5]}; bool growing{};
        bool known=TryInvokeValue(collectApi.hasTag,nullptr,args,growing);
        visibility.Crop(known,growing);
    }
}
void CollectFiltered(CollectSnapshot& s,CollectSkip reason,EspEntity& target,uint32_t config=0,unsigned slots=0) {
    ++s.skipped[unsigned(reason)];
    char line[192]{}; sprintf_s(line,"%s | guid=%llu config=%u slots=0x%X",CollectSkipName(reason),EspGuid(target),config,slots);
    s.lastFilter=line;
}
bool CollectClassify(EspEntity&,EspEntity& target,const CollectSettings& settings,CollectCandidate& out,CollectSnapshot& s) {
    auto r=CollectInspect(target); auto& f=r.facts;
    auto reject=[&](CollectSkip why){CollectFiltered(s,why,target,r.config,r.slots);return false;};
    if(!f.valid||!f.active) return reject(CollectSkip::Invalid);
    if(SkipAutoDropPickup(EspGuid(target))) return reject(CollectSkip::Excluded);
    if(ResourceExcluded(f)) return reject(CollectSkip::Excluded);
    if(f.tree&&(!TreeHasFruit(true,f.fruitCount)||!f.shakeAllowed)) return reject(CollectSkip::EmptyTree);
    int selected=CollectSelect(f,r.slots,settings.mask);
    if(selected<0) {
        if(CollectSelect(f,r.slots,CollectAll)>=0) return reject(CollectSkip::Disabled);
        return reject(!f.tree&&!f.flower&&!f.crop&&!f.naturalMaterial&&!f.drop&&!(r.slots&8)?CollectSkip::NoResource:
            !r.slots?CollectSkip::NoAction:CollectSkip::NoResource);
    }
    out.entity=target; out.tag=collectApi.actions[selected]; out.kind=CollectActionAt(selected); out.fruitCount=f.fruitCount; return true;
}
void RefreshCollect(Ptr manager,ULONGLONG now,CollectSnapshot& s) {
    Ptr list{}; collectEntities.clear(); collectCursor=0; collectRefresh=now+1500; s.sceneCount=0;
    if(!TryInvokeObject(collectApi.all,manager,nullptr,list)) return;
    if(list) {
        Ptr cls=api.objectClass(list);
        if(cls!=collectApi.listClass) {
            collectApi.listCount=Property(cls,"Count"); collectApi.listItem=Property(cls,"Item");
            EspSignature(collectApi.listCount,false,"System.Int32",{});
            EspSignature(collectApi.listItem,false,"miHoYo.HYG.Entities.Entity",{"System.Int32"}); collectApi.listClass=cls;
        }
        int count{};
        if(!TryInvokeValue(collectApi.listCount,list,nullptr,count)||count<0||count>1000000) return;
        s.sceneCount=unsigned(count); count=std::min(count,8192); collectEntities.reserve(count);
        for(int i=0;i<count;++i) {
            Ptr args[]={&i}; EspEntity entity{};
            if(!TryInvokeValue(collectApi.listItem,list,args,entity)) break; // The list may shrink during world changes.
            collectEntities.push_back(entity);
        }
    } else s.sceneCount=0;
    collectRefresh=now+1500;
}
bool CollectForeground() {
    // Auto-collection is allowed to keep running while the game window is not
    // foreground. Collection actions are in-process managed calls (no OS input),
    // so focus is not required for safety.
    return true;
}
#include "collection_assist_runtime.inl"
bool CollectObservePending(ULONGLONG now,CollectSnapshot& s) {
    if(!pendingCollect.active) return false;
    auto& p=pendingCollect; bool active=true,ok=false; uint32_t config{}; int fruit=-1;
    try {
        ok=TryCollectEntityValid(p.target,active);
        if(ok&&active) {
            ok=TryInvokeValue(treeApi.configId,p.target.data(),nullptr,config);
            if(p.kind==CollectKind::Tree) fruit=TreeFruitCount(p.target);
        }
    } catch(const std::exception&) {}
    bool manual=collectionManualInputEpoch.load()!=p.inputEpoch;
    auto outcome=ObserveCollection(true,ok,active,p.config,config,p.kind==CollectKind::Tree,p.fruit,fruit,now-p.issued,manual);
    if(outcome==CollectObservation::Pending) { s.status="Action called; observing target (cause / inventory not confirmed)"; return true; }
    if(outcome==CollectObservation::Interrupted) { ++s.interrupted; s.status="User input observed; result excluded from automatic attribution"; }
    else if(outcome==CollectObservation::WorldChanged) { ++s.observedChanges; s.status="Target changed; cause UNKNOWN (manual / remote / automatic possible)"; }
    else { ++s.unconfirmed; s.status="No confirmed change after 5s; target backed off"; }
    Log("[COLLECT-RESULT] guid=%llu outcome=%s active=%d config=%u->%u fruit=%d->%d; cause=UNKNOWN inventory=UNVERIFIED",
        EspGuid(p.target),outcome==CollectObservation::Interrupted?"USER INPUT - NOT ATTRIBUTED":
        outcome==CollectObservation::WorldChanged?"TARGET CHANGED - NOT AUTO SUCCESS":"UNCONFIRMED",active,p.config,config,p.fruit,fruit);
    collectCooldown.Attempt(EspGuid(p.target),EspSerial(p.target),now,750,true);
    p={}; return true;
}
void CollectTick() {
    auto settings=collection.Settings(); auto s=collection.Read();
    s.available=collectApi.ready&&!collectApi.faulted;
    ULONGLONG now=GetTickCount64();
    // Finish an issued click and observe its result even while the menu is open
    // or assistance was switched off. Never release into a replacement world/player.
    bool awaiting=false;
    if(s.available&&(collectPress.Active()||pendingCollect.active)) {
        try {
            Ptr manager{}; EspEntity player{};
            if(!TryInvokeObject(collectApi.manager,nullptr,nullptr,manager)||!TryInvokeValue(playerGet,nullptr,nullptr,player)||
               reinterpret_cast<uintptr_t>(manager)!=collectScene||EspGuid(player)!=collectPlayer||
               EspSerial(player)!=collectSerial||!CollectEntityValid(player)) ClearCollect();
            else {
                bool force=!settings.enabled||!settings.mask||menuVisible||!CollectForeground()||autoReelEnabled||AutoDropRelocating()||AutoCookBusy();
                collectPress.Finish(now,force,[] {
                    Ptr upArgs[]={collectPressTarget.data(),&collectPressTag,&collectApi.phaseUp};
                    // A pickup can consume the target before the next heartbeat.
                    Ptr ignored{};
                    if(!TryInvokeObject(collectApi.buttonPhase,nullptr,upArgs,ignored))
                        Log("[COLLECT] Release target unavailable; sequence cleared without replay");
                });
                awaiting=CollectObservePending(now,s);
            }
        } catch(const std::exception& ex) {
            collectPress.Clear(); pendingCollect={};
            s.error=ex.what(); s.status="Collection release/observation failed; assistance disabled";
            settings.enabled=false; collection.Configure(settings);
            Log("[COLLECT] Release/observation failed: %s",ex.what()); collection.Write(s); return;
        }
    }
    if(AutoCookBusy()) { s.status="Paused for auto cooking"; collection.Write(s); return; }
    if(AutoDropRelocating()) {
        s.status="Paused for auto-drop relocation"; collection.Write(s); return;
    }
    if(farPickupEnabled||farPickupActive) {
        collectCandidates.clear(); s.candidates=0;
        if(!awaiting&&!collectPress.Active()) s.status="Paused for automatic range collection";
        collection.Write(s); return;
    }
    if(!settings.enabled||!settings.mask||!s.available) {
        ClearCollect(); s.candidates=0; s.target.clear(); s.status=!s.available?"Auto collect unavailable":"Auto collect disabled"; collection.Write(s); return;
    }
    if(menuVisible||!CollectForeground()||autoReelEnabled||(GetAsyncKeyState(VK_LBUTTON)&0x8000)) {
        // Discard undispatched candidates on pause. An issued press was serviced above.
        collectCandidates.clear(); s.candidates=0;
        s.status=menuVisible?"Paused: hide GM menu (Insert)":!CollectForeground()?"Paused: game is not foreground":
            autoReelEnabled?"Paused: turn off fishing assist first":"Paused: manual left mouse input";
        collection.Write(s); return;
    }
    if(awaiting||collectPress.Active()) { collection.Write(s); return; }
    if(assistPaused) { s.status="Waiting for stamina / food action"; collection.Write(s); return; }
    if(now<collectNext) return;
    collectNext=now+50;
    try {
        if(!CollectReadTags()) { s.status="Waiting for collection tags"; collection.Write(s); return; }
        EspEntity player{}; Ptr manager{};
        if(!TryInvokeValue(playerGet,nullptr,nullptr,player)||!TryInvokeObject(collectApi.manager,nullptr,nullptr,manager)||
           !manager||!CollectEntityValid(player)) { ClearCollect(); s.candidates=0; s.status="Waiting for playable world"; collection.Write(s); return; }
        if(collectScene!=reinterpret_cast<uintptr_t>(manager)||collectPlayer!=EspGuid(player)||collectSerial!=EspSerial(player)) {
            ClearCollect(); collectScene=reinterpret_cast<uintptr_t>(manager); collectPlayer=EspGuid(player); collectSerial=EspSerial(player);
        }
        if(CollectBusy(player)) { collectCandidates.clear(); s.candidates=0; s.status="Waiting for current interaction / tool / edit mode"; collection.Write(s); return; }
        Vec3 origin=CollectPosition(player);
        if(!ValidPosition(origin)) { s.status="Waiting for valid player position"; collection.Write(s); return; }
        // Finish a discovery cycle before refreshing so large scenes cannot starve their tail.
        if(collectEntities.empty()||(now>=collectRefresh&&collectCursor==0)) RefreshCollect(manager,now,s);
        size_t batch=std::min<size_t>(64,collectEntities.size());
        LARGE_INTEGER scanStart{},scanFrequency{}; QueryPerformanceCounter(&scanStart); QueryPerformanceFrequency(&scanFrequency);
        for(size_t n=0;n<batch;++n) {
            LARGE_INTEGER elapsed{}; QueryPerformanceCounter(&elapsed);
            if(n&&double(elapsed.QuadPart-scanStart.QuadPart)/double(scanFrequency.QuadPart)>.003) break;
            EspEntity target=collectEntities[collectCursor++];
            if(collectCursor>=collectEntities.size()) collectCursor=0;
            ++s.examined; uint64_t guid=EspGuid(target); collectCandidates.erase(guid);
            if(!guid||guid==collectPlayer||!collectCooldown.Ready(guid,EspSerial(target),now)||!CollectEntityValid(target)) { if(!collectCursor) break; continue; }
            Vec3 pos=CollectPosition(target); float distance=EspDistance(pos,origin);
            if(ValidPosition(pos)&&CollectInRange(distance,settings.radius)) {
                ++s.inRange; CollectCandidate candidate;
                try { if(CollectClassify(player,target,settings,candidate,s)) {
                    candidate.distance=distance; candidate.seen=now; collectCandidates[guid]=candidate;
                } } catch(const std::exception& ex) { CollectFiltered(s,CollectSkip::ReadError,target); s.lastFilter+=std::string(" ")+ex.what(); }
            }
            if(!collectCursor) break;
        }
        std::vector<CollectCandidate> candidates;
        for(auto it=collectCandidates.begin();it!=collectCandidates.end();) {
            if(now-it->second.seen>7000) it=collectCandidates.erase(it);
            else { if(collectCooldown.Ready(it->first,EspSerial(it->second.entity),now)) candidates.push_back(it->second); ++it; }
        }
        s.candidates=unsigned(candidates.size()); s.status="Scanning for whitelisted resources";
        std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.distance<b.distance;});
        // Bound expensive interaction checks per heartbeat. Failed checks defer
        // only that target, allowing the next nearest candidates on later ticks.
        if(candidates.size()>8) candidates.resize(8);
        for(auto candidate:candidates) {
            // Re-query identity, position, action, blacklist and resource type at execution time.
            EspEntity currentPlayer{};
            if(!TryInvokeValue(playerGet,nullptr,nullptr,currentPlayer)||EspGuid(currentPlayer)!=collectPlayer||EspSerial(currentPlayer)!=collectSerial||!CollectEntityValid(currentPlayer)||CollectBusy(currentPlayer)) break;
            if(!CollectClassify(currentPlayer,candidate.entity,settings,candidate,s)) { collectCandidates.erase(EspGuid(candidate.entity)); continue; }
            origin=CollectPosition(currentPlayer); Vec3 pos=CollectPosition(candidate.entity); candidate.distance=EspDistance(pos,origin);
            auto defer=[&] { collectCooldown.Defer(EspGuid(candidate.entity),EspSerial(candidate.entity),now); };
            if(!ValidPosition(origin)||!ValidPosition(pos)||!CollectInRange(candidate.distance,settings.radius)) { CollectFiltered(s,CollectSkip::Range,candidate.entity); defer(); continue; }
            Ptr playerArgs[]={currentPlayer.data()}; Vec3 interactionOrigin{};
            if(!TryInvokeValue(collectApi.interactionPosition,nullptr,playerArgs,interactionOrigin)) { defer(); continue; }
            Ptr check[]={currentPlayer.data(),&interactionOrigin,candidate.entity.data(),&candidate.tag};
            bool reachable{};
            if(!ValidPosition(interactionOrigin)||!TryInvokeValue(collectApi.canInteract,nullptr,check,reachable)||!reachable) { CollectFiltered(s,CollectSkip::Reach,candidate.entity,EntityConfigId(candidate.entity)); defer(); continue; }
            Ptr slotArgs[]={currentPlayer.data(),candidate.entity.data(),&candidate.tag};
            int slot{}; if(!TryInvokeValue(collectApi.bestSlot,nullptr,slotArgs,slot)||slot<0) { CollectFiltered(s,CollectSkip::Slot,candidate.entity,EntityConfigId(candidate.entity)); defer(); continue; }
            // A UI toggle/focus change may occur during scanning; honor it before any action.
            auto latest=collection.Settings();
            if(!latest.enabled||!(latest.mask&(1u<<unsigned(candidate.kind)))||!CollectInRange(candidate.distance,latest.radius)||
                menuVisible||!CollectForeground()||autoReelEnabled||(GetAsyncKeyState(VK_LBUTTON)&0x8000)) break;
            uint64_t guid=EspGuid(candidate.entity); uint32_t serial=EspSerial(candidate.entity);
            std::string targetName=CollectName(candidate.kind);
            // A successful pickup may immediately destroy the entity. Read its
            // display name before the full press, never query it after consumption.
            if(espApi.displayName&&espApi.stringClass) {
                Ptr nameArgs[]={candidate.entity.data()},text{};
                if(TryInvokeObject(espApi.displayName,nullptr,nameArgs,text)) { auto name=EspString(text); if(!name.empty()) targetName=name; }
            }
            // Fruit may have been removed by another interaction since discovery. Re-read before acting.
            if(candidate.kind==CollectKind::Tree) {
                candidate.fruitCount=TreeFruitCount(candidate.entity);
                if(!TreeHasFruit(true,candidate.fruitCount)||!TreeCanShake()) { collectCandidates.erase(guid); continue; }
            }
            // Reserve the cooldown before invoking: even a thrown exception cannot spam retries.
            collectCooldown.Attempt(guid,serial,now,latest.intervalMs,false); ++s.attempted;
            uint32_t config{}; if(!TryInvokeValue(treeApi.configId,candidate.entity.data(),nullptr,config)) { defer(); continue; }
            bool option=false;
            Ptr pressArgs[]={currentPlayer.data(),candidate.entity.data(),&candidate.tag,nullptr,&option};
            uint64_t inputEpoch=collectionManualInputEpoch.load();
            bool called{}; Ptr ignored{};
            DispatchCollection(candidate.kind,[&] {
                collectPressTarget=candidate.entity; collectPressTag=candidate.tag; collectPress.Begin(now);
                called=TryInvokeObject(collectApi.buttonPress,nullptr,pressArgs,ignored);
            },[&] {
                Ptr shakeArgs[]={currentPlayer.data(),candidate.entity.data()};
                called=TryInvokeObject(treeApi.shakeCall,nullptr,shakeArgs,ignored);
                if(called) ++s.shakeCalls;
            });
            if(!called) {
                ++s.rejected; collectCandidates.erase(guid);
                s.status="Action failed; reserved cooldown retained and release scheduled";
                break;
            }
            ++s.dispatched; // Entry called; neither request acceptance nor success is asserted.
            collectCooldown.Attempt(guid,serial,now,latest.intervalMs,true);
            pendingCollect={true,candidate.entity,candidate.kind,config,candidate.fruitCount,now,inputEpoch};
            s.target=targetName; s.targetDistance=candidate.distance;
            s.status="Game action called; result unconfirmed";
            collectCandidates.erase(guid);
            Log("[COLLECT] %s %s guid=%llu serial=%u tag=%u slot=%d distance=%.2f fruit=%d; result UNCONFIRMED",
                candidate.kind==CollectKind::Tree?"SHAKE_CALL":"PRESS",CollectName(candidate.kind),guid,serial,candidate.tag,slot,candidate.distance,candidate.fruitCount);
            break; // At most one button click, then observe before another interaction.
        }
        s.error.clear();
        if(now>=collectNextLog) { Log("[COLLECT] scene=%u candidates=%u radius=%.1f attempts=%u dispatched=%u rejected=%u",s.sceneCount,s.candidates,settings.radius,s.attempted,s.dispatched,s.rejected); Log("[COLLECT-DIAG] scanned=%u inRange=%u noAction=%u type=%u excluded=%u reach=%u slot=%u last=%s",s.examined,s.inRange,s.skipped[4],s.skipped[2],s.skipped[1],s.skipped[6],s.skipped[7],s.lastFilter.c_str()); collectNextLog=now+10000; }
    } catch(const std::exception& ex) {
        collectCandidates.clear(); s.candidates=0; collectNext=now+2000;
        s.status="Collection query failed; paused before retry";
        if(s.error!=ex.what()) Log("[COLLECT] %s",ex.what()); s.error=ex.what();
    }
    collection.Write(s);
}
#include "pickup_runtime.inl"
unsigned GuardedCollectTick() {
    __try {
        if(!collectApi.faulted) {
            if(AutoDropRelocating()||AutoCookBusy()) CollectTick(); // Service an outstanding release, but never move or collect.
            else { UpdateCollectionAssist(); CollectTick(); FarPickupTick(); }
        }
        return 0;
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
void UpdateCollect() {
    if(collectPersistentFault) {
        // Re-enabling collection from the menu must clear a latent session disable.
        if(!farPickupEnabled&&!collection.Settings().enabled) return;
        collectPersistentFault=false; collectFaultCount=0; collectApi.faulted=false; collectFaultRetryAt=0;
        Log("[COLLECT] User re-enable cleared the persistent fault state");
    }
    unsigned fault=GuardedCollectTick();
    auto now=GetTickCount64();
    if(collectApi.faulted) {
        if(now<collectFaultRetryAt) return;
        if(collectFaultCount>=10) {
            collectPersistentFault=true;
            CollectPersistentDisable("Collection fault persisted; disabled for this session");
            Log("[COLLECT] Persistent fault; disabled for this session");
            return;
        }
        collectApi.faulted=false;
        Log("[COLLECT] Fault recovered; resuming");
        return;
    }
    if(fault) {
        Log("[COLLECT] Native fault 0x%08X; recovering",fault);
        RecordCollectFault(now);
        auto status=farPickup.Read(); status.status="Recovering from collection fault..."; farPickup.Write(status);
    }
}
