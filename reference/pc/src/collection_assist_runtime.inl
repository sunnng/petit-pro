struct CollectionAssistBindings {
    bool tools{},food{};
    Ptr configs{},make{},equip{},stamina{},canEat{},listClass{},listCount{},listItem{};
    Ptr controlsDisabled{},buttonsDisabled{};
    uint32_t axeTag{},waterTag{};
    Ptr foodSlots{},foodSlotGuid{},foodItem{},eat{},itemClass{},itemGuid{},itemMake{},itemConfig{},itemCount{};
} assistApi;
CollectionToolSwitch assistSwitch;
AutoEatCycle assistEat;
uint64_t assistPlayer{}; uint32_t assistSerial{};
uintptr_t assistScene{};
CollectKind assistHeld=CollectKind::None;
uint64_t assistHeldMake{};
unsigned assistToolBatch{};
bool assistPaused{};
Ptr assistGameImage{};
void InitCollectionAssist(Ptr game) {
    assistGameImage=game;
    try {
        Ptr avatar=FindClass(game,"","Avatar");
        assistApi.controlsDisabled=Method(avatar,OBFS("IsControlDisabled"),"System.Boolean",{});
        assistApi.buttonsDisabled=Method(avatar,OBFS("IsButtonCtrlDisabled"),"System.Boolean",{});
        EspSignature(assistApi.controlsDisabled,true,"System.Boolean",{});
        EspSignature(assistApi.buttonsDisabled,true,"System.Boolean",{});
        ResolveNativeMethod(assistApi.controlsDisabled);
        ResolveNativeMethod(assistApi.buttonsDisabled);
    } catch(const std::exception& e) {
        assistApi.controlsDisabled=assistApi.buttonsDisabled=nullptr;
        Log("[ASSIST] Input context unavailable: %s",e.what());
    }    try {
        Ptr packet=FindClass(game,"miHoYo.HYG.LuaBridge","CsPacketModuleUtil"),tool=FindClass(game,"","Tool");
        assistApi.configs=Method(packet,OBFS("GetItemCfgIdsByTag"),"System.Collections.Generic.List<System.UInt32>",{"System.UInt32"});
        assistApi.make=Method(tool,OBFS("GetFirstToolMakeIdByConfigId"),"System.UInt64",{"System.UInt64","System.UInt32"});
        assistApi.equip=Method(tool,OBFS("EquipToolByMakeGuid"),"System.Void",{"System.UInt64","System.UInt64"});
        EspSignature(assistApi.configs,true,"System.Collections.Generic.List<System.UInt32>",{"System.UInt32"});
        EspSignature(assistApi.make,true,"System.UInt64",{"System.UInt64","System.UInt32"});
        EspSignature(assistApi.equip,true,"System.Void",{"System.UInt64","System.UInt64"});
        ResolveNativeMethod(assistApi.configs);
        ResolveNativeMethod(assistApi.make);
        ResolveNativeMethod(assistApi.equip);
        assistApi.tools=assistApi.controlsDisabled&&assistApi.buttonsDisabled;
    } catch(const std::exception& e) { Log("[AUTO-TOOL] Binding failed: %s",e.what()); }
    try {
        Ptr cook=FindClass(game,"","Cook");
        assistApi.stamina=Method(cook,OBFS("TryGetStamina"),"System.Boolean",{"System.UInt32&"});
        assistApi.canEat=Method(cook,OBFS("CanUseItem"),"System.Boolean",{});
        EspSignature(assistApi.stamina,true,"System.Boolean",{"System.UInt32&"});
        EspSignature(assistApi.canEat,true,"System.Boolean",{});
        ResolveNativeMethod(assistApi.stamina);
        Ptr quick=FindClass(game,"miHoYo.HYG.LuaBridge","CsCookModuleUtil"),packet=FindClass(game,"miHoYo.HYG.LuaBridge","CsPacketModuleUtil");
        assistApi.foodSlots=Method(quick,OBFS("GetAllFoodQuickBarSlotData"),"System.Collections.Generic.Dictionary<System.UInt32,System.UInt64>",{});
        assistApi.foodSlotGuid=Method(quick,OBFS("TryGetFoodQuickBarSlotGuid"),"System.Boolean",{"System.UInt32","System.UInt64&"});
        assistApi.foodItem=Method(packet,OBFS("GetItemByGUIDForLua"),"Proto.Item",{"System.UInt64"});
        assistApi.eat=Method(packet,OBFS("EatFood"),"System.Void",{"Proto.Item"});
        EspSignature(assistApi.foodSlots,true,"System.Collections.Generic.Dictionary<System.UInt32,System.UInt64>",{});
        EspSignature(assistApi.foodSlotGuid,true,"System.Boolean",{"System.UInt32","System.UInt64&"});
        EspSignature(assistApi.foodItem,true,"Proto.Item",{"System.UInt64"});
        EspSignature(assistApi.eat,true,"System.Void",{"Proto.Item"});
        ResolveNativeMethod(assistApi.foodSlots);
        ResolveNativeMethod(assistApi.foodSlotGuid);
        ResolveNativeMethod(assistApi.foodItem);
        ResolveNativeMethod(assistApi.eat);
        Ptr common=FindImage("Assembly-Common.dll");
        if(!common) throw std::runtime_error("Assembly-Common missing");
        assistApi.itemClass=FindClass(common,"Proto","Item");
        assistApi.itemGuid=Property(assistApi.itemClass,"GUID");
        assistApi.itemMake=Property(assistApi.itemClass,"MakeGUID");
        assistApi.itemConfig=Property(assistApi.itemClass,"ConFigID");
        assistApi.itemCount=Property(assistApi.itemClass,"Count");
        EspSignature(assistApi.itemGuid,false,"System.UInt64",{});
        EspSignature(assistApi.itemMake,false,"System.UInt64",{});
        EspSignature(assistApi.itemConfig,false,"System.UInt32",{});
        EspSignature(assistApi.itemCount,false,"System.UInt32",{});
        assistApi.food=assistApi.controlsDisabled&&assistApi.buttonsDisabled;
    } catch(const std::exception& e) { Log("[AUTO-EAT] Binding failed: %s",e.what()); }
    Log("[ASSIST] v33 automatic tools=%d native food=%d; configured quickbar -> owned Item -> EatFood on Unity thread",assistApi.tools,assistApi.food);
}
bool AssistControlsAllowed() {
    bool disabled{};
    return TryInvokeValue(assistApi.controlsDisabled,nullptr,nullptr,disabled)&&!disabled&&
        TryInvokeValue(assistApi.buttonsDisabled,nullptr,nullptr,disabled)&&!disabled;
}
unsigned AssistToolTag(CollectKind kind) { return kind==CollectKind::Beach?2:kind==CollectKind::Insect?3:8; }
// Tool tag id: the axe is resolved separately from the creature tag set.
// Resolved lazily: InitCollectionAssist runs before the tag helpers are bound.
bool EnsureAxeTag() {
    if(assistApi.axeTag) return true;
    static ULONGLONG retry{};
    auto now=GetTickCount64(); if(now<retry) return false;
    retry=now+2000;
    if(!collectApi.staticGet||!assistGameImage) return false;
    try {
        Ptr types=FindClass(assistGameImage,"miHoYo.HYG.GameplayTags","EntityTagTags");
        Ptr field=CollectTagField(types,"chandheldtool_handheldtool_tool_axe");
        if(field) {
            uint32_t tag{}; bool valid{}; collectApi.staticGet(field,&tag);
            if(tag&&TryInvokeValue(collectApi.tagValid,&tag,nullptr,valid)&&valid) {
                assistApi.axeTag=tag;
                Log("[AUTO-TOOL] Axe tag resolved: %u",assistApi.axeTag);
            }
        } else Log("[AUTO-TOOL] Axe tag not found in EntityTagTags");
    } catch(const std::exception& e) { Log("[AUTO-TOOL] Axe tag unavailable: %s",e.what()); }
    return assistApi.axeTag!=0;
}
unsigned AssistToolTagId(CollectKind kind) {
    if(kind==CollectKind::Water) {
        if(!assistApi.waterTag&&collectApi.staticGet&&assistGameImage) {
            Ptr cls=metadata::Class(api,assistGameImage,"miHoYo.HYG.GameplayTags","EntityTagTags"),it{};
            if(cls) while(Ptr f=api.fields(cls,&it)) if(metadata::Same(api.fieldName(f),"chandheldtool_handheldtool_tool_wateringpot")&&
                (collectApi.fieldFlags(f)&0x10)&&metadata::Same(api.typeName(api.fieldType(f)),"miHoYo.HYG.GameplayTags.GameplayTag")) {
                uint32_t tag{}; bool valid{}; collectApi.staticGet(f,&tag);
                if(tag&&TryInvokeValue(collectApi.tagValid,&tag,nullptr,valid)&&valid) assistApi.waterTag=tag;
                break;
            }
        }
        return assistApi.waterTag;
    }
    if(kind==CollectKind::Tree) return EnsureAxeTag()?assistApi.axeTag:0;
    unsigned idx=AssistToolTag(kind);
    return idx<creatureApi.tags.size()?creatureApi.tags[idx]:0;
}
bool ReadAssistHeld(EspEntity& player,CollectKind& kind,uint64_t& make) {
    kind=CollectKind::None; make=0;
    if(!CreatureEnsureTags()) return false;
    Ptr args[]={player.data()}; EspEntity tool{}; bool valid{}; uint32_t config{};
    if(!TryInvokeValue(creatureApi.tool,nullptr,args,tool)) return false;
    if(!EspGuid(tool)) return true;
    if(!TryInvokeValue(validGet,tool.data(),nullptr,valid)||!valid||
       !TryInvokeValue(treeApi.configId,tool.data(),nullptr,config)) return false;
    unsigned matches{};
    for(auto candidate:{CollectKind::Beach,CollectKind::Insect,CollectKind::Fish,CollectKind::Tree,CollectKind::Water}) {
        bool match{};
        uint32_t tag=AssistToolTagId(candidate); if(!tag) continue;
        if(!CreatureHasType(tool,config,tag,match)) return false;
        if(match) { kind=candidate; ++matches; }
    }
    if(matches>1) return false;
    return TryInvokeValue(creatureApi.toolMake,nullptr,args,make);
}
bool AssistRodIdle(EspEntity& player,CollectKind held) {
    if(held!=CollectKind::Fish) return true;
    EspEntity fisher{}; Ptr rod{}; std::string stage;
    return TryLocalFishingRod(fisher,rod)&&EspGuid(fisher)==EspGuid(player)&&EspSerial(fisher)==EspSerial(player)&&
        TryFishingStage(rod,stage)&&ParseFishStage(stage.c_str())==FishStage::Idle;
}
// Bind collection accessors by their actual runtime signatures without throwing
// if a dynamic/generic list shape is unavailable in this world.
bool AssistListMethods(Ptr list) {
    Ptr cls=api.objectClass(list); if(cls==assistApi.listClass) return true;
    Ptr count{},item{},it{};
    while(Ptr p=api.properties(cls,&it)) {
        Ptr method=api.getter(p); if(!method) continue;
        uint32_t impl{}; if(api.methodFlags(method,&impl)&0x10) continue;
        if(!strcmp(api.propertyName(p),"Count")&&!api.paramCount(method)&&!strcmp(api.typeName(api.returnType(method)),"System.Int32")) count=method;
        if(!strcmp(api.propertyName(p),"Item")&&api.paramCount(method)==1&&
           !strcmp(api.typeName(api.returnType(method)),"System.UInt32")&&!strcmp(api.typeName(api.param(method,0)),"System.Int32")) item=method;
    }
    if(!count||!item) return false;
    assistApi.listClass=cls; assistApi.listCount=count; assistApi.listItem=item; return true;
}
bool FindOwnedAssistTool(EspEntity& player,CollectKind kind,uint64_t& make,uint32_t& config) {
    make=0; config=0; uint32_t tag=AssistToolTagId(kind); if(!tag) return false; Ptr args[]={&tag},list{};
    if(!TryInvokeObject(assistApi.configs,nullptr,args,list)||!list||!AssistListMethods(list)) return false;
    int count{}; if(!TryInvokeValue(assistApi.listCount,list,nullptr,count)||count<0||count>4096) return false;
    // Iterate a bounded page, carrying the cursor when a family has many skins.
    static std::array<unsigned,CollectKindCount> cursors{};
    unsigned& cursor=cursors[unsigned(kind)]; uint64_t playerGuid=EspGuid(player);
    for(int n=0;n<std::min(count,64);++n) {
        int index=int(cursor++%unsigned(count)); Ptr itemArgs[]={&index};
        if(!TryInvokeValue(assistApi.listItem,list,itemArgs,config)) return false;
        bool match{}; Ptr typeArgs[]={&config,&tag};
        if(!config||!TryInvokeValue(treeApi.configHasTag,nullptr,typeArgs,match)||!match) continue;
        Ptr makeArgs[]={&playerGuid,&config};
        if(TryInvokeValue(assistApi.make,nullptr,makeArgs,make)&&make) return true;
    }
    return false;
}
bool EnsureAssistTool(EspEntity& player,CollectKind kind,uint64_t now) {
    // Throttled per-reason diagnostics: a silent early return is what made the
    // tree/ore tool path look like "nothing happens".
    static std::array<ULONGLONG,10> whyLog{};
    auto why=[&](int slot,const char* text) {
        ULONGLONG at=GetTickCount64();
        if(at<whyLog[size_t(slot)]) return;
        whyLog[size_t(slot)]=at+3000;
        Log("[AUTO-TOOL] skip kind=%u: %s",unsigned(kind),text);
    };
    if(!autoCollectTools) { why(0,"auto tool switching off"); return false; }
    if(!assistApi.tools) { why(1,"tool bindings unavailable"); return false; }
    if(!CollectionToolSwitch::Switchable(kind)) { why(2,"kind is not tool driven"); return false; }
    if(!CreatureEnsureTags()) { why(3,"creature tags unavailable"); return false; }
    CollectKind held{}; uint64_t make{};
    if(!ReadAssistHeld(player,held,make)) { why(4,"held tool read failed"); return false; }
    if(!AssistRodIdle(player,held)) { why(5,"fishing rod is busy"); return false; }
    if(held==kind&&make) return true;
    if(!assistSwitch.Ready(kind,now)) { why(6,"switch cooldown"); return false; }
    if(CollectBusy(player)) { why(7,"player busy interaction"); return false; }
    if(!AssistControlsAllowed()) { why(8,"controls blocked by the game"); return false; }
    auto s=collectionAssist.Read(); uint32_t config{};
    if(!FindOwnedAssistTool(player,kind,make,config)) {
        assistSwitch.Backoff(kind,now); s.toolStatus="No owned matching tool found; checking another page after cooldown";
        collectionAssist.Write(s); Log("[AUTO-TOOL] No owned tool in scanned configs: kind=%u",unsigned(kind)); return false;
    }
    // Inventory queries can run game code. Recheck context and user controls.
    EspEntity current{};
    if(!autoCollectTools||!farPickupEnabled||menuVisible||!CollectForeground()||autoReelEnabled||
       (GetAsyncKeyState(VK_LBUTTON)&0x8000)||!TryInvokeValue(playerGet,nullptr,nullptr,current)||
       EspGuid(current)!=EspGuid(player)||EspSerial(current)!=EspSerial(player)||CollectBusy(current)||!AssistControlsAllowed()) return false;
    if(!assistSwitch.Begin(kind,make,now)) return false;
    uint64_t guid=EspGuid(player); Ptr equipArgs[]={&guid,&make},ignored{};
    bool called=TryInvokeObject(assistApi.equip,nullptr,equipArgs,ignored);
    if(called) ++s.toolCalls;
    s.toolStatus=called?"Equipping owned tool; waiting for actual held item":"Equip call failed; waiting before retry";
    collectionAssist.Write(s);
    Log("[AUTO-TOOL] kind=%u config=%u make=%llu call=%d; actual held item must confirm",unsigned(kind),config,make,called);
    return false; // Never capture during the same tick that requests a switch.
}
// These dynamic generic accessors are read-only and fail without C++ exceptions.
Ptr AssistNoArgMethod(Ptr cls,const char* name,const char* result=nullptr) {
    Ptr it{};
    while(Ptr m=api.methods(cls,&it)) {
        uint32_t impl{};
        if(strcmp(api.methodName(m),name)||api.paramCount(m)||api.generic(m)||(api.methodFlags(m,&impl)&0x10)) continue;
        if(!result||!strcmp(api.typeName(api.returnType(m)),result)) return m;
    }
    return nullptr;
}
Ptr AssistValueData(Ptr boxed) {
    if(!boxed) return nullptr;
    uint32_t align{}; int size=api.valueSize(api.objectClass(boxed),&align);
    return size>0&&size<=256?api.unbox(boxed):nullptr;
}
bool ReadFoodSlotKeys(std::vector<uint32_t>& slots) {
    slots.clear(); Ptr dictionary{};
    if(!TryInvokeObject(assistApi.foodSlots,nullptr,nullptr,dictionary)||!dictionary) return false;
    Ptr cls=api.objectClass(dictionary); int count{};
    if(!TryInvokeValue(AssistNoArgMethod(cls,"get_Count","System.Int32"),dictionary,nullptr,count)||count<0||count>32) return false;
    Ptr boxed{};
    if(!TryInvokeObject(AssistNoArgMethod(cls,"GetEnumerator"),dictionary,nullptr,boxed)||!boxed) return false;
    Ptr data=AssistValueData(boxed),ec=api.objectClass(boxed);
    Ptr move=AssistNoArgMethod(ec,"MoveNext","System.Boolean"),current=AssistNoArgMethod(ec,"get_Current");
    if(!data||!move||!current) return false;
    for(int i=0;i<=count;++i) {
        bool more{};
        if(!TryInvokeValue(move,data,nullptr,more)) return false;
        if(!more) {
            if(slots.size()!=size_t(count)) return false;
            std::sort(slots.begin(),slots.end());
            return std::adjacent_find(slots.begin(),slots.end())==slots.end();
        }
        if(i==count) return false; // Mutated/unsupported dictionary; never partially consume.
        Ptr pair{}; uint32_t slot{};
        if(!TryInvokeObject(current,data,nullptr,pair)||!pair) return false;
        Ptr pairData=AssistValueData(pair);
        if(!pairData||!TryInvokeValue(AssistNoArgMethod(api.objectClass(pair),"get_Key","System.UInt32"),pairData,nullptr,slot)) return false;
        slots.push_back(slot);
    }
    return false;
}
bool ResolveFoodSlot(uint32_t slot,Ptr& item,AssistFoodItem& info) {
    item=nullptr; info={}; uint64_t guid{}; bool exists{}; Ptr slotArgs[]={&slot,&guid};
    if(!TryInvokeValue(assistApi.foodSlotGuid,nullptr,slotArgs,exists)||!exists||!guid) return false;
    Ptr args[]={&guid};
    if(!TryInvokeObject(assistApi.foodItem,nullptr,args,item)||!item||api.objectClass(item)!=assistApi.itemClass) return false;
    return TryInvokeValue(assistApi.itemGuid,item,nullptr,info.guid)&&
        TryInvokeValue(assistApi.itemMake,item,nullptr,info.make)&&
        TryInvokeValue(assistApi.itemConfig,item,nullptr,info.config)&&
        TryInvokeValue(assistApi.itemCount,item,nullptr,info.count)&&FoodMatchesSlot(guid,info);
}
bool FindQuickbarFood(uint32_t& slot,AssistFoodItem& info,const char*& reason) {
    std::vector<uint32_t> slots;
    if(!ReadFoodSlotKeys(slots)) { reason="Food quickbar read unavailable"; return false; }
    for(auto key:slots) {
        Ptr item{};
        if(ResolveFoodSlot(key,item,info)) { slot=key; return true; }
    }
    reason="No stocked food in configured quickbar; assign food in game"; return false;
}
void UpdateCollectionAssist() {
    auto now=GetTickCount64(); auto s=collectionAssist.Read();
    bool previousKnown=s.staminaKnown; uint32_t previousStamina=s.stamina;
    s.toolAvailable=assistApi.tools&&creatureApi.ready; s.eatAvailable=assistApi.food;
    s.observed=now; s.staminaKnown=false; assistPaused=false;
    if(!autoCollectTools) { assistSwitch={}; s.toolStatus="Automatic tools disabled"; }
    if(!autoEatFood) { assistEat={}; s.pauseUntil=0; s.eatAttempts=0; s.eatRetryAt=0; s.foodConfig=0; s.eatStatus="Automatic food disabled"; }
    if(!autoCollectTools&&!autoEatFood) { collectionAssist.Write(s); return; }
    EspEntity player{}; Ptr manager{};
    if(!TryInvokeValue(playerGet,nullptr,nullptr,player)||!CollectEntityValid(player)||
       !TryInvokeObject(collectApi.manager,nullptr,nullptr,manager)||!manager) {
        assistHeld=CollectKind::None; s.eatStatus="Waiting for player"; collectionAssist.Write(s); return;
    }
    if(assistPlayer!=EspGuid(player)||assistSerial!=EspSerial(player)||assistScene!=reinterpret_cast<uintptr_t>(manager)) {
        assistPlayer=EspGuid(player); assistSerial=EspSerial(player); assistScene=reinterpret_cast<uintptr_t>(manager);
        assistSwitch={}; assistEat={}; assistToolBatch=0;
        s.pauseUntil=0; s.foodConfig=0;
    }
    auto oldHeld=assistHeld; bool heldKnown=ReadAssistHeld(player,assistHeld,assistHeldMake);
    if(oldHeld!=assistHeld) assistToolBatch=0;
    bool busy=CollectBusy(player);
    bool controlsAllowed=AssistControlsAllowed(); assistPaused=!controlsAllowed;
    auto pending=assistSwitch.Pending();
    if(assistSwitch.Observe(assistHeld,heldKnown?assistHeldMake:0,busy,now)) s.toolStatus="Matching held tool confirmed";
    else if(pending!=CollectKind::None&&assistSwitch.Pending()==CollectKind::None) s.toolStatus="Tool switch timed out; category backed off";
    if(autoCollectTools&&!farPickupEnabled) assistSwitch={};
    if(autoEatFood&&assistApi.food) {
        bool known{}; uint32_t stamina{}; Ptr args[]={&stamina};
        s.staminaKnown=TryInvokeValue(assistApi.stamina,nullptr,args,known)&&known; s.stamina=stamina;
        bool foreground=CollectForeground(),mouse=fishingMouseHeld||(GetAsyncKeyState(VK_LBUTTON)&0x8000),
            manualZ=(GetAsyncKeyState('Z')&0x8000)!=0,
            modifier=(GetAsyncKeyState(VK_CONTROL)&0x8000)||(GetAsyncKeyState(VK_MENU)&0x8000)||(GetAsyncKeyState(VK_SHIFT)&0x8000);
        const char* blocked=nullptr; bool canEat{};
        if(!s.staminaKnown) blocked="Stamina read unavailable";
        else if(stamina) blocked="Stamina above zero";
        else if(menuVisible) blocked="Hide GM menu to eat";
        else if(!foreground) blocked="Game is not foreground";
        else if(mouse||manualZ||modifier) blocked="Manual / fishing input is held";
        else if(!controlsAllowed) blocked="Game UI / performance blocks controls";
        else if(!heldKnown) blocked="Held tool state unavailable";
        else if(!AssistRodIdle(player,assistHeld)) blocked="Fishing rod is not idle";
        else if(busy) blocked="Game interaction / tool / edit mode is busy";
        else if(collectPress.Active()||pendingCollect.active) blocked="Finishing collection press / observation";
        else if(assistSwitch.Pending()!=CollectKind::None) blocked="Waiting for tool switch";
        else if(!TryInvokeValue(assistApi.canEat,nullptr,nullptr,canEat)||!canEat) blocked="Game CanUseItem rejected / unavailable";
        if(previousKnown&&!previousStamina&&s.staminaKnown&&stamina&&assistEat.Attempts())
            Log("[AUTO-EAT] Stamina increased 0 -> %u after %u request(s); source manual/automatic UNKNOWN",stamina,assistEat.Attempts());
        // Observe recovery even when action is blocked; inventory reads are bounded
        // to twice a second, and managed objects never survive across ticks.
        assistEat.Step(now,s.staminaKnown,stamina,false);
        static uint64_t nextFoodScan{};
        const char* outcome=nullptr;
        if(!blocked&&assistEat.Ready(now)&&now>=nextFoodScan) {
            nextFoodScan=now+500;
            uint32_t slot{}; AssistFoodItem selected{};
            if(FindQuickbarFood(slot,selected,outcome)) {
                EspEntity current{}; Ptr currentManager{}; bool stillKnown{},stillCanEat{}; uint32_t currentStamina{};
                Ptr staminaArgs[]={&currentStamina}; CollectKind held{}; uint64_t heldMake{};
                bool context=autoEatFood&&!menuVisible&&CollectForeground()&&!fishingMouseHeld&&
                    !(GetAsyncKeyState(VK_LBUTTON)&0x8000)&&!(GetAsyncKeyState('Z')&0x8000)&&
                    !(GetAsyncKeyState(VK_CONTROL)&0x8000)&&!(GetAsyncKeyState(VK_MENU)&0x8000)&&!(GetAsyncKeyState(VK_SHIFT)&0x8000)&&
                    TryInvokeValue(playerGet,nullptr,nullptr,current)&&CollectEntityValid(current)&&
                    EspGuid(current)==assistPlayer&&EspSerial(current)==assistSerial&&
                    TryInvokeObject(collectApi.manager,nullptr,nullptr,currentManager)&&currentManager==manager&&
                    !CollectBusy(current)&&AssistControlsAllowed()&&ReadAssistHeld(current,held,heldMake)&&AssistRodIdle(current,held)&&
                    !collectPress.Active()&&!pendingCollect.active&&assistSwitch.Pending()==CollectKind::None&&
                    TryInvokeValue(assistApi.canEat,nullptr,nullptr,stillCanEat)&&stillCanEat&&
                    TryInvokeValue(assistApi.stamina,nullptr,staminaArgs,stillKnown)&&stillKnown&&!currentStamina;
                Ptr item{}; AssistFoodItem fresh{};
                if(!context) outcome="Food deferred: player context changed";
                else if(!ResolveFoodSlot(slot,item,fresh)||fresh.guid!=selected.guid||fresh.make!=selected.make||fresh.config!=selected.config)
                    outcome="Food deferred: quickbar / inventory changed";
                else if(assistEat.Step(now,true,0,true)) {
                    // Invoke expects the reference object itself, not &item. Reserve
                    // the cooldown first, since a failed call may have side effects.
                    Ptr eatArgs[]={item},ignored{};
                    s.foodSlot=slot; s.foodConfig=fresh.config; s.foodCount=fresh.count; s.pauseUntil=now+1500;
                    ++s.eatCalls;
                    bool called=TryInvokeObject(assistApi.eat,nullptr,eatArgs,ignored);
                    outcome=called?"EatFood called; waiting for stamina recovery":"EatFood call failed; waiting before bounded retry";
                    Log("[AUTO-EAT] Native EatFood call=%u slot=%u guid=%llu make=%llu config=%u count=%u returned=%d attempt=%u/3; consumption UNCONFIRMED",
                        s.eatCalls,slot,fresh.guid,fresh.make,fresh.config,fresh.count,called,assistEat.Attempts());
                }
            } else s.foodConfig=0;
        }
        s.eatAttempts=assistEat.Attempts(); s.eatRetryAt=assistEat.RetryAt();
        assistPaused=assistPaused||(s.staminaKnown&&!stamina)||now<s.pauseUntil;
        if(blocked) s.eatStatus=blocked;
        else if(outcome) s.eatStatus=outcome;
        else if(assistEat.Exhausted()) s.eatStatus="Three calls issued; waiting for recovery. Check configured food / game restrictions";
        else if(!assistEat.Ready(now)) s.eatStatus="Waiting for stamina recovery; retry after 4s if still zero";
        static ULONGLONG nextDiagnostic{};
        if((!s.staminaKnown||!stamina)&&now>=nextDiagnostic) {
            nextDiagnostic=now+5000;
            Log("[AUTO-EAT-DIAG] staminaKnown=%d stamina=%u attempts=%u status=%s",s.staminaKnown,stamina,s.eatAttempts,s.eatStatus.c_str());
        }
    }
    collectionAssist.Write(s);
}
