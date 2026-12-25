// Optional, lazy bindings. All inventory and network calls run on the Unity thread.
struct CookBindings {
    bool ready{},failed{}; int normal{},biota{},cooking{};
    Ptr bag{},itemClass{},guid{},count{},config{},equipped{},locked{};
    Ptr stove{},wareId{},chooseWare{},stoveEntity{};
    Ptr tableEntity{},sessionActive{},finishCook{};
    Ptr closePageBroadcast{},closePageListener{}; int closePageEvent{};
    Ptr learnedRecipes{},recipeGet{},recipeId{},recipeLearned{},recipeCfg{},recipeName{},recipeIngredients{},recipeWare{};
    Ptr itemByGuid{},compatible{}; size_t ingredientMinimum{},ingredientCondiment{};
    Ptr netInstance{},precheck{},startCook{},guidList{};
    Ptr pairGuid{},pairCount{};
    Ptr requestClass{},rspClass{},rspReq{},rspCode{},rspFood{},rspExtra{},foodCount{},extraGuid{};
    Ptr reqStove{},reqRecipe{},reqFree{},reqPairs{};
    void (*originalCheck)(Ptr,uint32_t,Ptr,Ptr){};
    void (*originalPack)(Ptr,Ptr,bool,uint32_t,Ptr){};
} cookApi;
struct CookReply { uint64_t stove{},item{}; int code{}; unsigned count{},recipe{}; std::vector<CookUse> uses; };
std::mutex cookReplyMutex;
std::vector<CookReply> cookReplies;
struct CookDispatch { uint64_t stove{}; unsigned recipe{},sequence{}; std::vector<CookUse> uses; };
std::vector<CookDispatch> cookDispatches;
std::atomic<unsigned> cookNativeFault{0};
CookProgress cookProgress;
CookSessionEnd cookEnd;
std::string cookStopReason;
uint64_t cookEndLog{};
CookSettings cookRun;
bool cookRunning{},cookSwitchSent{};
bool cookRequestObserved{};
uint64_t cookPlayer{},cookNext{},cookCatalogNext{},cookWaitLog{};
uint32_t cookSerial{};
uintptr_t cookScene{};
uint64_t cookStove{};
std::array<unsigned,2> cookBagCounts{};
std::string cookLastCatalogLog;
std::string cookLastContextLog;
Ptr CookProperty(Ptr cls,const char* name,const char* result,bool isStatic=false) {
    if(!cls) return nullptr; Ptr it{};
    while(Ptr p=api.properties(cls,&it)) if(metadata::Same(api.propertyName(p),name)) {
        Ptr m=api.getter(p); return metadata::Signature(api,m,isStatic,result,{})?m:nullptr;
    }
    return nullptr;
}
bool CookVoid(Ptr method,Ptr self=nullptr,Ptr* args=nullptr) { Ptr unused{}; return TryInvokeObject(method,self,args,unused); }
bool CookList(Ptr list,const char* element,int& count,Ptr& item,int limit=4096) {
    if(!list) return false;
    Ptr cls=api.objectClass(list),size=metadata::Property(api,cls,"Count","System.Int32");
    item=metadata::Property(api,cls,"Item",element,{"System.Int32"});
    return item&&size&&TryInvokeValue(size,list,nullptr,count)&&count>=0&&count<=limit;
}
void CookStatus(const std::string& text) {
    auto v=autoCook.Read();
    if(v.status!=text) Log("[AUTO-COOK] state: %s",text.c_str());
    v.status=text; v.completed=cookProgress.completed;
    v.target=cookProgress.target; v.pending=!cookProgress.pending.empty()||cookEnd.stopping; v.ready=cookApi.ready&&!cookApi.failed;
    autoCookPending=v.pending; autoCook.Write(std::move(v));
}
void StopAutoCook(const std::string& text) {
    autoCookEnabled=false; cookRunning=false; cookStopReason=text; cookEnd.Stop();
    CookStatus(cookEnd.stopping?text+"; finishing cooking session / 正在结束烹饪会话":text);
}
bool CookReadUses(Ptr list,std::vector<CookUse>& uses) {
    int n{}; Ptr item{};
    if(!CookList(list,"Proto.GuidCountPair",n,item,32)||n<1) return false;
    for(int i=0;i<n;++i) {
        Ptr pair{},args[]={&i}; CookUse use;
        if(!TryInvokeObject(item,list,args,pair)||!pair||
            !TryInvokeValue(cookApi.pairGuid,pair,nullptr,use.guid)||
            !TryInvokeValue(cookApi.pairCount,pair,nullptr,use.count)||!use.guid||!use.count) return false;
        uses.push_back(use);
    }
    return true;
}
void CaptureCookReply(Ptr message) {
    if(!cookApi.ready||!message||api.objectClass(message)!=cookApi.rspClass) return;
    Ptr req{},pairs{},food{},extra{}; bool free{}; unsigned recipe{}; CookReply reply;
    if(!TryInvokeObject(cookApi.rspReq,message,nullptr,req)||!req||
        !TryInvokeValue(cookApi.reqFree,req,nullptr,free)||free||
        !TryInvokeValue(cookApi.reqRecipe,req,nullptr,recipe)||!recipe||
        !TryInvokeValue(cookApi.reqStove,req,nullptr,reply.stove)||
        !TryInvokeObject(cookApi.reqPairs,req,nullptr,pairs)||!CookReadUses(pairs,reply.uses)||
        !TryInvokeValue(cookApi.rspCode,message,nullptr,reply.code)) return;
    if(reply.code==0) {
        if(!TryInvokeObject(cookApi.rspFood,message,nullptr,food)||!food||
            !TryInvokeValue(cookApi.foodCount,food,nullptr,reply.count)||
            !TryInvokeObject(cookApi.rspExtra,message,nullptr,extra)||!extra||
            !TryInvokeValue(cookApi.extraGuid,extra,nullptr,reply.item)) return;
    }
    reply.recipe=recipe;
    Log("[AUTO-COOK] result stove=%llu recipe=%u code=%d count=%u item=%llu",reply.stove,recipe,reply.code,reply.count,reply.item);
    std::lock_guard<std::mutex> l(cookReplyMutex);
    if(cookReplies.size()<32) cookReplies.push_back(std::move(reply));
}
unsigned GuardCookReply(Ptr message) {
    __try { CaptureCookReply(message); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
void CookCheckHook(Ptr self,uint32_t id,Ptr message,Ptr method) {
    if(unsigned code=GuardCookReply(message)) { autoCookEnabled=false; cookNativeFault=code; }
    cookApi.originalCheck(self,id,message,method);
}
void CaptureCookDispatch(Ptr message,uint32_t sequence) {
    if(!cookApi.ready||!message||api.objectClass(message)!=cookApi.requestClass) return;
    bool free{}; Ptr pairs{}; CookDispatch d; d.sequence=sequence;
    if(!TryInvokeValue(cookApi.reqFree,message,nullptr,free)||free||
        !TryInvokeValue(cookApi.reqRecipe,message,nullptr,d.recipe)||!d.recipe||
        !TryInvokeValue(cookApi.reqStove,message,nullptr,d.stove)||
        !TryInvokeObject(cookApi.reqPairs,message,nullptr,pairs)||!CookReadUses(pairs,d.uses)) return;
    Log("[AUTO-COOK] game send path seq=%u stove=%llu recipe=%u stacks=%zu",sequence,d.stove,d.recipe,d.uses.size());
    std::lock_guard<std::mutex> l(cookReplyMutex);
    if(cookDispatches.size()<32) cookDispatches.push_back(std::move(d));
}
unsigned GuardCookDispatch(Ptr message,uint32_t sequence) {
    __try { CaptureCookDispatch(message,sequence); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
void CookPackHook(Ptr self,Ptr message,bool option,uint32_t sequence,Ptr method) {
    if(unsigned code=GuardCookDispatch(message,sequence)) { autoCookEnabled=false; cookNativeFault=code; }
    cookApi.originalPack(self,message,option,sequence,method);
}
bool InitAutoCook() {
    if(cookApi.failed) return false;
    if(cookApi.ready) return true;
    cookApi.failed=true;
    Ptr game=autoDropImage,common=FindImage("Assembly-Common.dll");
    auto cls=[&](const char* ns,const char* name,bool proto=false){return metadata::Class(api,proto?common:game,ns,name);};
    auto stat=[&](Ptr c,const char* name,const char* ret,std::initializer_list<const char*> args={}) {
        return metadata::Method(api,c,name,true,ret,args);
    };
    Ptr packet=cls("miHoYo.HYG.LuaBridge","CsPacketModuleUtil"),module=cls("miHoYo.HYG.LuaBridge","CsCookModuleUtil");
    cookApi.learnedRecipes=stat(module,"GetAllLearnedCookRecipe","System.Collections.Generic.List<Proto.CookRecipe>");
    cookApi.recipeGet=stat(module,"GetCookRecipeDataById","Proto.CookRecipe",{"System.UInt32"});
    cookApi.recipeWare=stat(module,"GetCookwareCfgIdByRecipeId","System.UInt32",{"System.UInt32"});
    Ptr recipeClass=cls("Proto","CookRecipe",true),recipeCfg=cls("miHoYo.HYG.ExcelData","BCookRecipeCfg",true);
    cookApi.recipeId=CookProperty(recipeClass,"Id","System.UInt32");
    cookApi.recipeLearned=CookProperty(recipeClass,"IsLearned","System.Boolean");
    cookApi.recipeCfg=CookProperty(recipeClass,"Cfg","miHoYo.HYG.ExcelData.BCookRecipeCfg");
    cookApi.recipeName=CookProperty(recipeCfg,"cookrecipename","System.String");
    for(const char* result:{"System.Collections.Generic.IReadOnlyList<IngredientInfo>","System.Collections.Generic.List<IngredientInfo>",
        "System.Collections.Generic.IList<IngredientInfo>","System.Collections.Generic.IEnumerable<IngredientInfo>"})
        if(!cookApi.recipeIngredients) cookApi.recipeIngredients=CookProperty(recipeCfg,"IngredientInfosReadOnly",result);
    Ptr info=cls("","IngredientInfo",true);
    cookApi.ingredientMinimum=metadata::InstanceOffset(api,info,"minSize","System.UInt32",4);
    cookApi.ingredientCondiment=metadata::InstanceOffset(api,info,"isCondiment","System.Boolean",1);
    cookApi.itemByGuid=stat(packet,"GetItemByGUID","Proto.Item",{"System.UInt64"});
    cookApi.compatible=stat(packet,"CheckIngredientCompatibility","System.Boolean",{"Proto.Item","IngredientInfo"});
    Ptr cook=metadata::Class(api,game,"","Cook","StartCookFood"),net=cls("miHoYo.HYG.Network","NetHandler");
    cookApi.bag=stat(packet,OBFS("GetItemsByBackPackType"),"System.Collections.Generic.List<Proto.Item>",{"Proto.BackPackType"});
    if(!DropBagEnum(cls("Proto","BackPackType",true),"Normal",cookApi.normal)||
        !DropBagEnum(cls("Proto","BackPackType",true),"Biota",cookApi.biota)||
        !DropEnum(cls("miHoYo.HYG","BagShowType"),"Cooking","miHoYo.HYG.BagShowType",cookApi.cooking)) return false;
    cookApi.itemClass=cls("Proto","Item",true);
    cookApi.guid=CookProperty(cookApi.itemClass,"GUID","System.UInt64");
    cookApi.count=CookProperty(cookApi.itemClass,"Count","System.UInt32");
    cookApi.config=CookProperty(cookApi.itemClass,"ConFigID","System.UInt32");
    cookApi.equipped=CookProperty(cookApi.itemClass,"IsTakeOn","System.Boolean");
    cookApi.locked=stat(packet,"GetItemLockStateByBagShowType","System.Boolean",{"Proto.Item","miHoYo.HYG.BagShowType"});
    cookApi.stove=stat(module,"GetCurInteractingCookwareGuid","System.UInt64");
    cookApi.wareId=stat(cook,"GetCookwareConfigId","System.UInt32",{"System.UInt64"});
    cookApi.chooseWare=stat(cls("miHoYo.HYG.Network","NetHandleExtension"),"Request_CookwareSwitchReq","System.Boolean",
        {"miHoYo.HYG.Network.NetHandler","System.UInt64","System.UInt32","System.Action<Proto.CookwareSwitchRsp>"});
    // The active cookware GUID belongs to CookModule. Cook.GetCookTableEntity reads
    // a separate CookManager session cache, which need not be populated by this UI.
    cookApi.stoveEntity=stat(metadata::Class(api,game,"","Entities","GetCurrentSceneEntityManager"),
        "GetEntity","miHoYo.HYG.Entities.Entity",{"System.UInt64"});
    cookApi.tableEntity=stat(cook,"GetCookTableEntity","miHoYo.HYG.Entities.Entity");
    cookApi.sessionActive=CookProperty(cls("miHoYo.HYG.LuaBridge","CsCookManagerUtil"),"IsCookingSessionActive","System.Boolean",true);
    cookApi.finishCook=stat(cook,"StopCooking","System.Void");
    // StopCooking finishes gameplay but can leave the Lua cooking page open.
    // Resolve the dedicated UI close event by name instead of hiding objects or
    // simulating Escape, which could affect unrelated menus.
    Ptr events=cls("miHoYo.HYG","EventCenter");
    cookApi.closePageBroadcast=stat(events,"Broadcast","System.Void",{"System.Int32"});
    cookApi.closePageListener=stat(events,"ExistListener","System.Boolean",{"System.Int32"});
    bool closeEventReady=DropEnum(cls("miHoYo.HYG","EventID"),"LuaCloseCookStartPage","System.Int32",cookApi.closePageEvent);
    if(!closeEventReady||!cookApi.closePageBroadcast||!cookApi.closePageListener) {
        Log("[AUTO-COOK] cooking page close binding unavailable"); return false;
    }
    cookApi.netInstance=CookProperty(net,"instance","miHoYo.HYG.Network.NetHandler",true);
    cookApi.precheck=metadata::Method(api,net,"PreCheck",false,"System.Boolean",{});
    cookApi.startCook=stat(cook,"StartCookFood","System.Void",{"System.UInt64","System.UInt64",
        "System.Collections.Generic.List<System.UInt64>","System.UInt32","System.Boolean"});
    cookApi.guidList=stat(packet,OBFS("GetItemGuidList"),"System.Collections.Generic.List<System.UInt64>",{"System.Int32"});
    Ptr request=cls("Proto","CookFinishReq",true),pair=cls("Proto","GuidCountPair",true);
    cookApi.requestClass=request;
    cookApi.reqPairs=CookProperty(request,"NormalGuidCountList","Google.Protobuf.Collections.RepeatedField<Proto.GuidCountPair>");
    cookApi.reqStove=CookProperty(request,"StoveGuid","System.UInt64");
    cookApi.reqRecipe=CookProperty(request,"RecipeId","System.UInt32"); cookApi.reqFree=CookProperty(request,"IsFreeMode","System.Boolean");
    cookApi.pairGuid=CookProperty(pair,"Guid","System.UInt64"); cookApi.pairCount=CookProperty(pair,"Count","System.UInt32");
    cookApi.rspClass=cls("Proto","CookFinishRsp",true);
    cookApi.rspReq=CookProperty(cookApi.rspClass,"Req","Proto.CookFinishReq"); cookApi.rspCode=CookProperty(cookApi.rspClass,"Retcode","System.Int32");
    cookApi.rspFood=CookProperty(cookApi.rspClass,"ResultFood","Proto.RewardItemData"); cookApi.rspExtra=CookProperty(cookApi.rspClass,"ExtraInfo","Proto.CookExtraInfo");
    cookApi.foodCount=CookProperty(cls("Proto","RewardItemData",true),"Count","System.UInt32");
    cookApi.extraGuid=CookProperty(cls("Proto","CookExtraInfo",true),"ItemGuid","System.UInt64");
    const Ptr required[]={cookApi.bag,cookApi.guid,cookApi.count,cookApi.config,cookApi.equipped,cookApi.stove,
        cookApi.wareId,cookApi.chooseWare,cookApi.stoveEntity,
        cookApi.netInstance,cookApi.precheck,cookApi.startCook,cookApi.guidList,cookApi.reqPairs,
        cookApi.pairGuid,cookApi.pairCount,cookApi.rspReq,cookApi.rspCode,cookApi.rspFood,cookApi.rspExtra,cookApi.foodCount,
        cookApi.extraGuid,cookApi.reqStove,cookApi.reqRecipe,cookApi.reqFree,cookApi.tableEntity,cookApi.sessionActive,cookApi.finishCook,
        cookApi.learnedRecipes,cookApi.recipeGet,cookApi.recipeId,cookApi.recipeLearned,cookApi.recipeCfg,
        cookApi.recipeName,cookApi.recipeIngredients,cookApi.recipeWare,cookApi.itemByGuid,cookApi.compatible};
    for(unsigned i=0;i<std::size(required);++i) if(!required[i]) { Log("[AUTO-COOK] binding unavailable at %u",i); return false; }
    if(!cookApi.locked||!collectApi.staticGet||!cookApi.ingredientMinimum||!cookApi.ingredientCondiment) return false;
    Ptr check=metadata::Method(api,net,"CheckRectCode",false,"System.Void",{"System.UInt32","Google.Protobuf.IMessage"});
    Ptr address=FixedNativeMethod(check);
    if(!Executable(address)) return false;
    if(MH_CreateHook(address,reinterpret_cast<Ptr>(CookCheckHook),reinterpret_cast<Ptr*>(&cookApi.originalCheck))!=MH_OK) return false;
    if(MH_EnableHook(address)!=MH_OK) { MH_RemoveHook(address); return false; }
    Ptr pack=metadata::Method(api,net,"PackAndSend",false,"System.Void",{"Proto.IProtoMessage","System.Boolean","System.UInt32"});
    Ptr packAddress=FixedNativeMethod(pack);
    if(!Executable(packAddress)||MH_CreateHook(packAddress,reinterpret_cast<Ptr>(CookPackHook),reinterpret_cast<Ptr*>(&cookApi.originalPack))!=MH_OK) {
        MH_DisableHook(address); MH_RemoveHook(address); return false;
    }
    if(MH_EnableHook(packAddress)!=MH_OK) {
        MH_RemoveHook(packAddress); MH_DisableHook(address); MH_RemoveHook(address); return false;
    }
    cookApi.ready=true; cookApi.failed=false;
    Log("[AUTO-COOK] v11 ready: normal presentation; cooking page close event=%d; Normal=%d Biota=%d",cookApi.closePageEvent,cookApi.normal,cookApi.biota);
    return true;
}
bool ReadCookBag(std::vector<CookStack>& bag) {
    cookBagCounts={};
    const int types[]={cookApi.normal,cookApi.biota};
    for(unsigned source=0;source<std::size(types);++source) {
        int type=types[source],n{}; Ptr list{},args[]={&type},item{};
        if(!TryInvokeObject(cookApi.bag,nullptr,args,list)) return false;
        if(!list) continue;
        if(!CookList(list,"Proto.Item",n,item)) return false;
        cookBagCounts[source]=unsigned(n);
        // The getter can reuse a scratch list: snapshot this source before reading the next.
        for(int i=0;i<n;++i) {
            Ptr obj{},at[]={&i}; CookStack s; bool equipped{};
            if(!TryInvokeObject(item,list,at,obj)||!obj||api.objectClass(obj)!=cookApi.itemClass||
                !TryInvokeValue(cookApi.guid,obj,nullptr,s.guid)||!TryInvokeValue(cookApi.config,obj,nullptr,s.config)||
                !TryInvokeValue(cookApi.count,obj,nullptr,s.count)||!TryInvokeValue(cookApi.equipped,obj,nullptr,equipped)) return false;
            Ptr lockArgs[]={obj,&cookApi.cooking};
            if(!TryInvokeValue(cookApi.locked,nullptr,lockArgs,s.locked)) return false;
            s.locked|=equipped;
            if(!MergeCookStack(bag,s)) return false;
        }
    }
    return true;
}
bool CookRecipeData(unsigned id,Ptr& recipe,Ptr& cfg) {
    Ptr args[]={&id},boxed{}; bool learned{};
    if(!id||!TryInvokeObject(cookApi.recipeGet,nullptr,args,recipe)||!recipe||
        !TryInvokeValue(cookApi.recipeLearned,recipe,nullptr,learned)||!learned||
        !TryInvokeObject(cookApi.recipeCfg,recipe,nullptr,boxed)||!boxed) return false;
    cfg=api.unbox(boxed); return cfg!=nullptr;
}
bool RefreshCookCatalog() {
    auto view=autoCook.Read(); view.ingredients.clear(); view.wares.clear(); view.recipes.clear();
    Ptr list{},item{}; int count{};
    if(!TryInvokeObject(cookApi.learnedRecipes,nullptr,nullptr,list)||!CookList(list,"Proto.CookRecipe",count,item,4096)) return false;
    std::vector<unsigned> ids;
    for(int i=0;i<count;++i) {
        Ptr obj{},args[]={&i}; unsigned id{}; bool learned{};
        if(!TryInvokeObject(item,list,args,obj)||!obj||!TryInvokeValue(cookApi.recipeId,obj,nullptr,id)||
            !TryInvokeValue(cookApi.recipeLearned,obj,nullptr,learned)) return false;
        if(id&&learned&&std::find(ids.begin(),ids.end(),id)==ids.end()) ids.push_back(id);
    }
    for(unsigned id:ids) {
        Ptr recipe{},cfg{},name{};
        if(!CookRecipeData(id,recipe,cfg)||!TryInvokeObject(cookApi.recipeName,cfg,nullptr,name)) return false;
        auto text=EspString(name); if(text.empty()) text="Recipe "+std::to_string(id);
        view.recipes.push_back({id,0,text});
    }
    std::sort(view.recipes.begin(),view.recipes.end(),[](const auto& a,const auto& b){return a.name<b.name;});
    view.catalogStatus=view.recipes.empty()?"No learned recipes synced / 尚未读取到已解锁菜谱":
        "Learned recipes / 已解锁菜谱: "+std::to_string(view.recipes.size());
    if(view.catalogStatus!=cookLastCatalogLog) {
        Log("[AUTO-COOK] %s",view.catalogStatus.c_str()); cookLastCatalogLog=view.catalogStatus;
    }
    view.ready=true; autoCook.Write(std::move(view)); return true;
}
bool PrepareCookRecipe(unsigned id,const std::vector<CookStack>& bag,unsigned& ware,std::vector<CookUse>& uses) {
    Ptr recipe{},cfg{},list{},item{}; int count{}; Ptr recipeArgs[]={&id};
    if(!CookRecipeData(id,recipe,cfg)||!TryInvokeValue(cookApi.recipeWare,nullptr,recipeArgs,ware)||!ware||
        !TryInvokeObject(cookApi.recipeIngredients,cfg,nullptr,list)||!CookList(list,"IngredientInfo",count,item,16)) return false;
    std::vector<Ptr> objects(bag.size());
    for(size_t i=0;i<bag.size();++i) {
        if(bag[i].locked||!bag[i].count) continue;
        uint64_t guid=bag[i].guid; Ptr args[]={&guid};
        unsigned config{},stock{};
        if(!TryInvokeObject(cookApi.itemByGuid,nullptr,args,objects[i])||!objects[i]||
            !TryInvokeValue(cookApi.config,objects[i],nullptr,config)||config!=bag[i].config||
            !TryInvokeValue(cookApi.count,objects[i],nullptr,stock)||stock!=bag[i].count) return false;
    }
    std::vector<std::vector<size_t>> slots;
    for(int i=0;i<count;++i) {
        Ptr info{},args[]={&i}; unsigned minimum{}; bool condiment{};
        if(!TryInvokeObject(item,list,args,info)||!info) return false;
        memcpy(&minimum,static_cast<unsigned char*>(info)+cookApi.ingredientMinimum,4);
        memcpy(&condiment,static_cast<unsigned char*>(info)+cookApi.ingredientCondiment,1);
        if(condiment) continue; // Condiments are optional; required ingredients are separate.
        minimum=std::max(1u,minimum);
        if(minimum>32||slots.size()+minimum>32) return false;
        std::vector<size_t> candidates;
        for(size_t j=0;j<bag.size();++j) if(objects[j]) {
            bool matches{}; Ptr matchArgs[]={objects[j],info};
            if(!TryInvokeValue(cookApi.compatible,nullptr,matchArgs,matches)) return false;
            if(matches) candidates.push_back(j);
        }
        for(unsigned j=0;j<minimum;++j) slots.push_back(candidates);
    }
    if(slots.empty()) return false;
    uses=AllocateCookRecipe(bag,slots);
    if(uses.empty()) Log("[AUTO-COOK] recipe=%u insufficient stock: slots=%zu Normal=%u Biota=%u",id,slots.size(),cookBagCounts[0],cookBagCounts[1]);
    return true;
}
bool CookGuidList(const std::vector<CookUse>& uses,Ptr& list) {
    auto guids=ExpandCookUses(uses); if(guids.empty()) return false;
    // GetRange(0,0) allocates our own managed List<UInt64>. Never clear or append
    // to the game's inventory scratch list, and never fabricate a delegate layout.
    Ptr prototype{},args[]={&cookApi.biota};
    if(!TryInvokeObject(cookApi.guidList,nullptr,args,prototype)||!prototype) return false;
    Ptr cls=api.objectClass(prototype);
    Ptr range=metadata::Method(api,cls,"GetRange",false,"System.Collections.Generic.List<System.UInt64>",{"System.Int32","System.Int32"});
    Ptr add=metadata::Method(api,cls,"Add",false,"System.Void",{"System.UInt64"});
    int zero=0; Ptr rangeArgs[]={&zero,&zero};
    if(!range||!add||!TryInvokeObject(range,prototype,rangeArgs,list)||!list||list==prototype||api.objectClass(list)!=cls) return false;
    for(auto guid:guids) { Ptr a[]={&guid}; if(!CookVoid(add,list,a)) return false; }
    return true;
}
bool StartNativeCook(uint64_t player,uint64_t stove,unsigned recipe,Ptr list) {
    bool free=false; Ptr args[]={&player,&stove,list,&recipe,&free};
    // The game creates its cooking task, registers the result callback and owns
    // normal phase transitions. A void return is not evidence of a sent packet.
    return CookVoid(cookApi.startCook,nullptr,args);
}
bool UpdateCookEnd(const Snapshot& s) {
    if(!cookEnd.stopping) return false;
    // A toggle during teardown must not start a second job on the same session.
    autoCookEnabled=false;
    if(!cookProgress.pending.empty()) return false;
    bool active{};
    bool known=TryInvokeValue(cookApi.sessionActive,nullptr,nullptr,active);
    switch(cookEnd.Next(false,known,active)) {
    case CookEndAction::RequestClose: {
        uint64_t currentStove{};
        if(!TryInvokeValue(cookApi.stove,nullptr,nullptr,currentStove)) break;
        if(currentStove&&currentStove!=cookStove) {
            cookEnd={};
            CookStatus("Cooking session changed / 烹饪会话已变化，停止自动操作"); return true;
        }
        bool listener{}; Ptr args[]={&cookApi.closePageEvent};
        if(!TryInvokeValue(cookApi.closePageListener,nullptr,args,listener)) break;
        // Mark before broadcasting: a Lua callback may synchronously re-enter
        // native code. Never enqueue a second close for a newly opened page.
        cookEnd.closeRequested=true;
        bool invoked=!listener||CookVoid(cookApi.closePageBroadcast,nullptr,args);
        Log("[AUTO-COOK] cooking page close listener=%d invoked=%d stove=%llu progress=%u/%u",
            int(listener),int(invoked),cookStove,cookProgress.completed,cookProgress.target);
        if(!invoked) cookStopReason+="; cooking page close failed / 关闭烹饪界面失败，请手动关闭";
        CookStatus(invoked?"Closing cooking screen / 正在关闭烹饪界面":cookStopReason);
        return true;
    }
    case CookEndAction::Complete:
        Log("[AUTO-COOK] native session ended stove=%llu progress=%u/%u",cookStove,cookProgress.completed,cookProgress.target);
        cookEnd={}; CookStatus(cookStopReason); return true;
    case CookEndAction::RequestFinish: {
        EspEntity sessionTable{};
        if(!TryInvokeValue(cookApi.tableEntity,nullptr,nullptr,sessionTable)) break;
        if(EspGuid(sessionTable)!=cookStove) {
            // Never stop a different session the player opened during a delayed reply.
            cookEnd={}; CookStatus("Cooking session changed / 烹饪会话已变化，停止自动操作"); return true;
        }
        // This enqueues the game's Finish phase; a void return is not completion.
        // Mark before invoking so a managed exception cannot cause repeated Finish events.
        cookEnd.requested=true; cookEndLog=s.heartbeat+5000;
        bool invoked=CookVoid(cookApi.finishCook);
        Log("[AUTO-COOK] native StopCooking invoked=%d stove=%llu progress=%u/%u",int(invoked),cookStove,cookProgress.completed,cookProgress.target);
        CookStatus(invoked?"Finishing cooking session / 正在结束烹饪会话":
            "Finish call failed; close cooking screen manually / 结束调用失败，请手动退出烹饪界面");
        return true;
    }
    default: break;
    }
    CookStatus("Waiting for cooking session to end / 等待烹饪会话结束");
    if(s.heartbeat>=cookEndLog) {
        cookEndLog=s.heartbeat+15000;
        Log("[AUTO-COOK] finishing session known=%d active=%d requested=%d stove=%llu",int(known),int(active),int(cookEnd.requested),cookStove);
    }
    return true;
}
void AutoCookTick(const Snapshot& s) {
    bool refresh=autoCookRefresh.exchange(false);
    if(cookApi.ready&&!cookApi.failed&&menuVisible&&s.heartbeat>=cookCatalogNext) refresh=true;
    if(cookEnd.owned&&!autoCookEnabled&&!cookEnd.stopping) StopAutoCook("Stopped / 已停止");
    if(!autoCookEnabled&&!refresh&&cookProgress.pending.empty()&&!cookEnd.stopping) { cookRunning=false; return; }
    if(!s.playerReady) {
        if(cookRunning) StopAutoCook("Player unavailable / 角色不可用，已停止");
        if(refresh) autoCookRefresh=true;
        return;
    }
    if(!InitAutoCook()) { StopAutoCook("Cooking interface unavailable; see log / 烹饪接口不可用，请查看日志"); return; }
    Ptr scene{};
    if(!TryInvokeObject(collectApi.manager,nullptr,nullptr,scene)||!scene) {
        CookStatus("Waiting for scene / 等待场景就绪"); return;
    }
    if(cookPlayer&&(cookPlayer!=s.playerGuid||cookSerial!=s.playerSerial||cookScene!=reinterpret_cast<uintptr_t>(scene))) {
        cookProgress.pending.clear(); cookProgress.reward=0; cookPlayer=0; cookEnd={};
        StopAutoCook("World changed / 场景或角色变化，已停止"); return;
    }
    // Teardown does not depend on the bag/catalog still being readable or Chion being hidden.
    if(UpdateCookEnd(s)) return;
    std::vector<CookStack> bag;
    if(!ReadCookBag(bag)) { StopAutoCook("Cannot read ingredients / 原料读取失败"); return; }
    auto settings=autoCook.Settings();
    if(refresh||s.heartbeat>=cookCatalogNext) {
        if(!RefreshCookCatalog()) { StopAutoCook("Cannot read learned recipes / 已解锁菜谱读取失败"); return; }
        cookCatalogNext=s.heartbeat+2000;
    }
    std::vector<CookReply> replies; std::vector<CookDispatch> dispatches;
    { std::lock_guard<std::mutex> l(cookReplyMutex); replies.swap(cookReplies); dispatches.swap(cookDispatches); }
    for(const auto& d:dispatches) if(d.recipe==cookRun.recipe&&d.stove==cookProgress.stove&&CookUsesMatch(cookProgress.pending,d.uses))
        cookRequestObserved=true;
    for(const auto& r:replies) {
        if(r.recipe!=cookRun.recipe||r.stove!=cookProgress.stove||!CookUsesMatch(cookProgress.pending,r.uses)) {
            if(!cookProgress.pending.empty()) {
                Log("[AUTO-COOK] reply does not match pending request: stove=%llu recipe=%u stacks=%zu",r.stove,r.recipe,r.uses.size());
                for(const auto& use:r.uses) Log("[AUTO-COOK] reply ingredient guid=%llu count=%u",use.guid,use.count);
            }
            continue;
        }
        if(r.code) {
            cookProgress.pending.clear(); cookProgress.reward=0;
            StopAutoCook("Game rejected cooking / 游戏拒绝烹饪，错误码 "+std::to_string(r.code)); return;
        }
        bool accepted=cookProgress.Accept(r.stove,r.uses,r.item,r.count);
        Log("[AUTO-COOK] matching reply accepted=%d reward=%u",int(accepted),cookProgress.reward);
    }
    if(cookProgress.Confirm(bag)) {
        CookStatus("Cooking confirmed / 烹饪成功");
        Log("[AUTO-COOK] confirmed %u/%u",cookProgress.completed,cookProgress.target);
        // Let queued native phase/UI callbacks run before starting the next portion.
        cookNext=s.heartbeat+150;
    }
    if(!cookProgress.pending.empty()) {
        CookStatus(cookProgress.reward?"Cooking succeeded; waiting for stock update / 烹饪已成功，等待原料库存同步":
            cookRequestObserved?"Waiting for game cooking result / 游戏已进入发送流程，等待烹饪结果":
            "Waiting for game's cooking flow to start / 等待游戏烹饪流程启动");
        if(s.heartbeat>=cookWaitLog) {
            cookWaitLog=s.heartbeat+15000;
            Log("[AUTO-COOK] pending recipe=%u elapsed=%llu path=%d reward=%u consumed=%d",cookRun.recipe,
                s.heartbeat-cookProgress.sent,int(cookRequestObserved),cookProgress.reward,int(CookIngredientsConsumed(cookProgress.pending,bag)));
            for(const auto& use:cookProgress.pending) {
                auto it=std::find_if(bag.begin(),bag.end(),[&](const auto& v){return v.guid==use.guid;});
                Log("[AUTO-COOK] pending ingredient guid=%llu use=%u before=%u now=%u",use.guid,use.count,use.before,it==bag.end()?0:it->count);
            }
        }
        return;
    }
    if(UpdateCookEnd(s)) return;
    if(!autoCookEnabled) { cookRunning=false; return; }
    if(!cookRunning) {
        cookRun=settings; cookProgress={}; cookProgress.target=settings.target; cookSwitchSent=false;
        cookPlayer=s.playerGuid; cookSerial=s.playerSerial; cookScene=reinterpret_cast<uintptr_t>(scene); cookStove=0; cookRunning=true;
        Log("[AUTO-COOK] start recipe=%u target=%u",cookRun.recipe,cookRun.target);
    }
    if(cookProgress.completed>=cookProgress.target) {
        StopAutoCook("Target reached / 已达到目标数量"); UpdateCookEnd(s); return;
    }
    if(s.heartbeat<cookNext) return; cookNext=s.heartbeat+150;
    uint64_t moduleGuid{},stove{}; EspEntity entity{},tableTarget{};
    if(!TryInvokeValue(cookApi.stove,nullptr,nullptr,moduleGuid)) {
        CookStatus("Cannot read active cookware / 当前交互厨具读取失败"); return;
    }
    bool moduleValid{},tableValid{},session{};
    if(moduleGuid) {
        Ptr entityArgs[]={&moduleGuid};
        moduleValid=TryInvokeValue(cookApi.stoveEntity,nullptr,entityArgs,entity)&&EspGuid(entity)==moduleGuid&&
            TryInvokeValue(validGet,entity.data(),nullptr,moduleValid)&&moduleValid;
    }
    bool tableRead=TryInvokeValue(cookApi.tableEntity,nullptr,nullptr,tableTarget);
    if(tableRead&&EspGuid(tableTarget))
        tableValid=TryInvokeValue(validGet,tableTarget.data(),nullptr,tableValid)&&tableValid;
    bool sessionRead=cookApi.sessionActive&&TryInvokeValue(cookApi.sessionActive,nullptr,nullptr,session);
    stove=ResolveCookStove(moduleGuid,moduleValid,tableRead?EspGuid(tableTarget):0,tableValid);
    std::string context="module="+std::to_string(moduleGuid)+" valid="+std::to_string(moduleValid)+
        " table="+std::to_string(tableRead?EspGuid(tableTarget):0)+" valid="+std::to_string(tableValid)+
        " session="+(sessionRead?std::to_string(session):"unavailable")+" resolved="+std::to_string(stove);
    if(context!=cookLastContextLog) { Log("[AUTO-COOK] context %s",context.c_str()); cookLastContextLog=std::move(context); }
    if(!stove) { CookStatus("Cooking context unavailable; reopen cooking screen / 未识别到有效烹饪上下文，请重新进入烹饪界面"); return; }
    if(!moduleGuid) entity=tableTarget;
    if(cookStove&&stove!=cookStove) { StopAutoCook("Stove changed / 灶台变化，已停止"); return; }
    Vec3 pos{}; Ptr posArgs[]={entity.data()};
    if(!TryInvokeValue(positionGet,nullptr,posArgs,pos)||!ValidPosition(pos)) {
        CookStatus("Cannot read cookware position / 当前厨具位置读取失败"); return;
    }
    float dx=pos.x-s.position.x,dy=pos.y-s.position.y,dz=pos.z-s.position.z;
    if(dx*dx+dy*dy+dz*dz>25.f) { CookStatus("Move closer to the stove / 请靠近灶台"); return; }
    if(cookStove!=stove) Log("[AUTO-COOK] active stove=%llu distance=%.2f",stove,sqrtf(dx*dx+dy*dy+dz*dz));
    cookStove=stove;
    auto view=autoCook.Read();
    if(std::none_of(view.recipes.begin(),view.recipes.end(),[&](const auto& o){return o.id==cookRun.recipe;})) {
        StopAutoCook("Select a learned recipe / 请选择已解锁菜谱"); return;
    }
    unsigned ware{}; Ptr wa[]={&stove};
    if(!TryInvokeValue(cookApi.wareId,nullptr,wa,ware)) {
        CookStatus("Cannot read cooking method / 当前烹饪方式读取失败"); return;
    }
    if(!ware) { CookStatus("Waiting for cookware on the current table / 等待当前烹饪台的厨具就绪"); return; }
    // Diagnose read-only prerequisites even with Chion visible. Only mutations pause.
    if(menuVisible||!CollectForeground()) { CookStatus("Ready; hide 奶蛙辅助 and focus game / 已就绪，隐藏 奶蛙辅助 菜单并回到游戏后继续"); return; }
    if(cookSwitchSent&&ware!=cookRun.ware) { CookStatus("Waiting for cookware switch / 等待切换烹饪方式"); return; }
    std::vector<CookUse> uses;
    if(!PrepareCookRecipe(cookRun.recipe,bag,cookRun.ware,uses)) {
        StopAutoCook("Cannot prepare recipe / 菜谱配料读取失败，请查看日志"); return;
    }
    if(uses.empty()) { StopAutoCook("Not enough unlocked ingredients for recipe / 菜谱所需未锁定原料不足，已停止"); return; }
    Ptr net{}; bool blocked=true;
    // PreCheck returns true when sending is blocked (as in the native cooking sender).
    if(!TryInvokeObject(cookApi.netInstance,nullptr,nullptr,net)||!net||
        !TryInvokeValue(cookApi.precheck,net,nullptr,blocked)||blocked) { CookStatus("Waiting for connection / 等待网络就绪"); return; }
    if(ware!=cookRun.ware) {
        if(!cookSwitchSent) {
            Log("[AUTO-COOK] switching cookware current=%u wanted=%u stove=%llu",ware,cookRun.ware,stove);
            // The legacy ChooseCookWare(id) also depends on the cached CookManager
            // table. Route the normal game's switch API to the verified active GUID.
            Ptr args[]={net,&stove,&cookRun.ware,nullptr}; bool sent{};
            if(!TryInvokeValue(cookApi.chooseWare,nullptr,args,sent)) { StopAutoCook("Cookware switch failed / 切换厨具失败"); return; }
            if(!sent) { CookStatus("Cookware switch deferred by game / 游戏暂未执行厨具切换，等待重试"); return; }
            // True only means the wrapper ran; wait for the observed config below.
            cookSwitchSent=true;
        }
        CookStatus("Waiting for cookware switch / 等待切换烹饪方式"); return;
    }
    Ptr ingredientList{};
    if(!CookGuidList(uses,ingredientList)) { StopAutoCook("Cannot prepare native ingredient list / 游戏配料列表创建失败"); return; }
    if(!autoCookEnabled||!cookProgress.Begin(s.heartbeat,stove,uses)) return;
    cookEnd.Started();
    cookRequestObserved=false; cookWaitLog=s.heartbeat+5000;
    if(!StartNativeCook(s.playerGuid,stove,cookRun.recipe,ingredientList)) {
        StopAutoCook("Submit failed; waiting to avoid duplicate consumption / 提交异常，保留等待以避免重复消耗"); return;
    }
    Log("[AUTO-COOK] native start invoked stove=%llu recipe=%u ware=%u stacks=%zu progress=%u/%u",stove,cookRun.recipe,cookRun.ware,uses.size(),cookProgress.completed,cookProgress.target);
    CookStatus("Waiting for game's cooking flow to start / 等待游戏烹饪流程启动");
}
unsigned GuardAutoCook(const Snapshot& s) {
    __try { AutoCookTick(s); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
void UpdateAutoCook(const Snapshot& s) {
    if(unsigned code=cookNativeFault.exchange(0)) {
        cookApi.failed=true; StopAutoCook("Cooking reply fault; restart required / 烹饪回包异常，请重启游戏");
        Log("[AUTO-COOK] reply fault %08X",code); return;
    }
    if(cookApi.failed) return;
    if(unsigned code=GuardAutoCook(s)) {
        cookApi.failed=true; autoCookEnabled=false;
        StopAutoCook("Cooking native fault; see log / 烹饪接口异常，请查看日志");
        Log("[AUTO-COOK] native fault %08X",code);
    }
}




