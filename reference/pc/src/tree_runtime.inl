// Included after EspSignature. Shared read-only tree queries for ESP and collection.
struct TreeBindings {
    bool ready{}, tagsReady{};
    Ptr configId{}, configHasTag{}, hasTag{}, fruitCount{}, dropCount{}, allowShake{}, shakeCall{}, tagValid{}, treeField{};
    void (*staticGet)(Ptr,Ptr){};
    uint32_t treeTag{};
    ULONGLONG retry{}, nextLog{};
} treeApi;
void InitTrees(Ptr game) {
    try {
        constexpr const char* entity="miHoYo.HYG.Entities.Entity",*tag="miHoYo.HYG.GameplayTags.GameplayTag";
        Ptr trees=FindClass(game,"","Trees"), shake=FindClass(game,"","ShakeTree");
        Ptr query=FindClass(game,"miHoYo.HYG.Entities","EntityQueryExtension"),tags=FindClass(game,"miHoYo.HYG.GameplayTags","GameplayTag");
        Ptr value=FindClass(game,"miHoYo.HYG.Entities","Entity"), config=FindClass(game,"",OBFS("B153BE934122BE77"));
        treeApi.configId=Property(value,"ConfigId"); EspSignature(treeApi.configId,false,"System.UInt32",{});
        treeApi.configHasTag=Method(config,OBFS("B0C1769E23BB48C5"),"System.Boolean",{"System.UInt32",tag});
        EspSignature(treeApi.configHasTag,true,"System.Boolean",{"System.UInt32",tag});
        treeApi.fruitCount=Method(trees,"GetFruitCount","System.Int32",{entity});
        // Remaining chopping drops: 3 on a fresh tree, 0 once it has been chopped out.
        treeApi.dropCount=Method(trees,"GetDropCount","System.Int32",{entity});
        treeApi.allowShake=Method(shake,OBFS("IsAllowShakeTree"),"System.Boolean",{});
        treeApi.shakeCall=Method(shake,OBFS("ShakeTreeCall"),"System.Void",{entity,entity});
        treeApi.hasTag=Method(query,"HasTag","System.Boolean",{entity,tag});
        treeApi.tagValid=Property(tags,"IsValid");
        EspSignature(treeApi.fruitCount,true,"System.Int32",{entity});
        EspSignature(treeApi.dropCount,true,"System.Int32",{entity});
        EspSignature(treeApi.allowShake,true,"System.Boolean",{});
        EspSignature(treeApi.shakeCall,true,"System.Void",{entity,entity});
        EspSignature(treeApi.hasTag,true,"System.Boolean",{entity,tag});
        EspSignature(treeApi.tagValid,false,"System.Boolean",{});
        uint32_t align{}; if(api.valueSize(tags,&align)!=4) throw std::runtime_error("Tree tag layout mismatch");
        Bind(treeApi.staticGet,"il2cpp_field_static_get_value");
        int (*flags)(Ptr){}; Ptr (*fieldType)(Ptr){};
        Bind(flags,"il2cpp_field_get_flags"); Bind(fieldType,"il2cpp_field_get_type");
        Ptr types=FindClass(game,"miHoYo.HYG.GameplayTags","EntityTagTags"), it{};
        while(Ptr f=api.fields(types,&it)) if(!strcmp(api.fieldName(f),"organism_plant_tree")) {
            if(!(flags(f)&0x10)||strcmp(api.typeName(fieldType(f)),tag)) throw std::runtime_error("Tree tag field mismatch");
            treeApi.treeField=f; break;
        }
        if(!treeApi.treeField) throw std::runtime_error("Tree identity tag missing");
        treeApi.ready=true;
        Log("[TREE] Bound Trees.GetFruitCount(Entity), tree identity and IsAllowShakeTree; fruit state is queried separately from generic drops");
    } catch(const std::exception& ex) { Log("[TREE] Unavailable: %s",ex.what()); }
}
bool TreeEnsureTags() {
    if(!treeApi.ready) return false;
    if(treeApi.tagsReady) return true;
    auto now=GetTickCount64(); if(now<treeApi.retry) return false;
    treeApi.staticGet(treeApi.treeField,&treeApi.treeTag);
    bool valid{};
    if(!treeApi.treeTag||!TryInvokeValue(treeApi.tagValid,&treeApi.treeTag,nullptr,valid)||!valid) {
        treeApi.retry=now+2000; return false;
    }
    treeApi.tagsReady=true; treeRuntimeReady=true; return true;
}
bool TryEntityHasType(EspEntity& entity,uint32_t configId,uint32_t tag,bool& match) {
    match=false;
    Ptr live[]={entity.data(),&tag};
    if(!TryInvokeValue(treeApi.hasTag,nullptr,live,match)) return false;
    if(match||!configId) return true;
    Ptr config[]={&configId,&tag}; return TryInvokeValue(treeApi.configHasTag,nullptr,config,match);
}
bool EntityHasType(EspEntity& entity,uint32_t configId,uint32_t tag) {
    bool match{}; return TryEntityHasType(entity,configId,tag,match)&&match;
}
uint32_t EntityConfigId(EspEntity& entity) {
    uint32_t config{}; TryInvokeValue(treeApi.configId,entity.data(),nullptr,config); return config;
}
bool TreeIs(EspEntity& entity) {
    if(!TreeEnsureTags()) return false;
    return EntityHasType(entity,EntityConfigId(entity),treeApi.treeTag);
}
int TreeFruitCount(EspEntity& entity) {
    if(!treeApi.ready) return -1;
    Ptr args[]={entity.data()}; int count{};
    return TryInvokeValue(treeApi.fruitCount,nullptr,args,count)&&count>=0?count:-1;
}
bool TreeCanShake() {
    bool allowed{}; return treeApi.ready&&TryInvokeValue(treeApi.allowShake,nullptr,nullptr,allowed)&&allowed;
}
// Remaining chops (wood drops) on a tree; -1 when the query is unavailable.
int TreeDropCount(EspEntity& entity) {
    if(!treeApi.dropCount) return -1;
    Ptr args[]={entity.data()}; int count{};
    return TryInvokeValue(treeApi.dropCount,nullptr,args,count)&&count>=0?count:-1;
}
