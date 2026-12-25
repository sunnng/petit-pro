struct WaterBindings {
    bool attempted{},stateReady{},actionReady{};
    Ptr flowerInfo{},flowerClass{},watered{},harvested{},plantInfo{},plantClass{},benefit{};
    Ptr call{},heldItem{},guidList{};
    size_t plantType{}; int budType{},normalBag{};
} waterApi;
bool WaterEnum(Ptr cls,const char* name,const char* type,int& value) {
    if(!cls||!collectApi.staticGet) return false;
    Ptr it{};
    while(Ptr f=api.fields(cls,&it)) if(metadata::Same(api.fieldName(f),name)&&
        metadata::Same(api.typeName(api.fieldType(f)),type)&&(collectApi.fieldFlags(f)&0x10)) {
        collectApi.staticGet(f,&value); return true;
    }
    return false;
}
bool InitWatering() {
    if(waterApi.attempted) return waterApi.stateReady;
    waterApi.attempted=true;
    Ptr game=FindImage("Assembly-CSharp.dll"),common=FindImage("Assembly-Common.dll");
    auto cls=[&](const char* ns,const char* name){return metadata::Class(api,game,ns,name);};
    auto method=[&](Ptr c,const char* name,const char* ret,std::initializer_list<const char*> args) {
        return metadata::Method(api,c,name,true,ret,args);
    };
    Ptr farming=cls("","Farming"),packet=cls("miHoYo.HYG.LuaBridge","CsPacketModuleUtil");
    waterApi.flowerClass=metadata::Class(api,common,"Proto","FlowerEntityInfo");
    waterApi.flowerInfo=method(cls("miHoYo.HYG.UI","CsUIUtil"),OBFS("GetFlowerInfoByGuid"),"Proto.FlowerEntityInfo",{"System.UInt64"});
    waterApi.watered=metadata::Property(api,waterApi.flowerClass,"IsWateredToday","System.Boolean");
    waterApi.harvested=metadata::Property(api,waterApi.flowerClass,"IsHarvested","System.Boolean");
    waterApi.plantClass=cls("",OBFS("B0E4323EBDFFA5C0"));
    waterApi.plantType=metadata::InstanceOffset(api,waterApi.plantClass,OBFS("AA0255504229C733"),"miHoYo.HYG.PlantType",4);
    waterApi.plantInfo=method(farming,OBFS("GetPlantInfoOnCrop"),OBFS("B0E4323EBDFFA5C0"),{"miHoYo.HYG.Entities.Entity"});
    waterApi.benefit=method(farming,OBFS("CanCropBenefitFromWatering"),"System.Boolean",{"miHoYo.HYG.Entities.Entity"});
    waterApi.stateReady=waterApi.flowerInfo&&waterApi.watered&&waterApi.harvested&&waterApi.plantInfo&&waterApi.plantType&&
        WaterEnum(cls("miHoYo.HYG","PlantType"),"FlowerBud","miHoYo.HYG.PlantType",waterApi.budType);
    waterApi.call=method(farming,OBFS("CallWaterToTargets"),"System.Void",{"miHoYo.HYG.Entities.Entity","System.Collections.Generic.List<System.UInt64>","System.UInt64"});
    waterApi.heldItem=method(cls("","Tool"),OBFS("GetCurrentHoldingItemGuid"),"System.UInt64",{"miHoYo.HYG.Entities.Entity"});
    waterApi.guidList=method(packet,OBFS("GetItemGuidList"),"System.Collections.Generic.List<System.UInt64>",{"System.Int32"});
    waterApi.actionReady=waterApi.stateReady&&waterApi.benefit&&waterApi.call&&waterApi.heldItem&&waterApi.guidList&&
        WaterEnum(metadata::Class(api,common,"Proto","BackPackType"),"Normal","Proto.BackPackType",waterApi.normalBag);
    Log("[WATER] v1 bindings state=%d action=%d bud=%d; native CallWaterToTargets owns request and callback",
        waterApi.stateReady,waterApi.actionReady,waterApi.budType);
    return waterApi.stateReady;
}
FlowerWaterState ReadFlowerWater(EspEntity& entity) {
    FlowerWaterState result;
    if(!InitWatering()) return result;
    uint64_t guid=EspGuid(entity); Ptr a[]={&guid},one[]={entity.data()},info{},plant{}; bool harvested{};
    if(!guid||!TryInvokeObject(waterApi.flowerInfo,nullptr,a,info)||!info||api.objectClass(info)!=waterApi.flowerClass||
        !TryInvokeValue(waterApi.watered,info,nullptr,result.watered)||
        !TryInvokeValue(waterApi.harvested,info,nullptr,harvested)||
        !TryInvokeObject(waterApi.plantInfo,nullptr,one,plant)||!plant||api.objectClass(plant)!=waterApi.plantClass) return {};
    int type{}; memcpy(&type,static_cast<unsigned char*>(plant)+waterApi.plantType,4);
    // Harvested flowers retain their flower config/type in GenPlantInfoFromServerData.
    // Their server harvested flag identifies the remaining plant after picking.
    result.known=true; result.bud=type==waterApi.budType||harvested;
    if(result.NeedsWater()&&waterApi.benefit) {
        bool allowed{};
        result.benefit=TryInvokeValue(waterApi.benefit,nullptr,one,allowed)&&allowed;
    }
    static ULONGLONG nextLog{};
    auto now=GetTickCount64();
    if(now>=nextLog) {
        nextLog=now+10000;
        Log("[WATER] sample target=%llu plantType=%d budType=%d harvested=%d watered=%d eligible=%d",
            guid,type,waterApi.budType,int(harvested),int(result.watered),int(result.CanWater()));
    }
    return result;
}
void InspectWaterFlower(EspEntity& entity,CollectFacts& facts,unsigned mask) {
    if((mask&FarWaterMask)&&WaterFlowerIdentity(facts)) facts.water=ReadFlowerWater(entity);
}
bool NativeWaterFlowers(EspEntity& player,const WaterBatch& batch,uint64_t itemGuid) {
    if(!waterApi.actionReady||batch.targets.empty()||batch.targets.size()>WaterBatch::Limit||!itemGuid) return false;
    // Allocate a private managed list; never modify an inventory scratch list.
    Ptr prototype{},a[]={&waterApi.normalBag};
    if(!TryInvokeObject(waterApi.guidList,nullptr,a,prototype)||!prototype) return false;
    Ptr cls=api.objectClass(prototype);
    Ptr range=metadata::Method(api,cls,"GetRange",false,"System.Collections.Generic.List<System.UInt64>",{"System.Int32","System.Int32"});
    Ptr add=metadata::Method(api,cls,"Add",false,"System.Void",{"System.UInt64"});
    int zero=0; Ptr rangeArgs[]={&zero,&zero},list{},unused{};
    if(!range||!add||!TryInvokeObject(range,prototype,rangeArgs,list)||!list||list==prototype||api.objectClass(list)!=cls) return false;
    for(auto target:batch.targets) {
        if(!target) return false;
        Ptr addArgs[]={&target}; if(!TryInvokeObject(add,list,addArgs,unused)) return false;
    }
    Ptr args[]={player.data(),list,&itemGuid};
    return TryInvokeObject(waterApi.call,nullptr,args,unused);
}
