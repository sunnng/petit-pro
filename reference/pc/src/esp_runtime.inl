// Included inside runtime.cpp's anonymous namespace; all managed calls stay on
// the Unity window thread. Only native value copies reach the render thread.
struct EspBindings {
    bool ready{}, faulted{};
    Ptr manager{}, all{}, camera{}, fallbackCamera{}, rect{};
    Ptr realPosition{}, spherePosition{}, viewMatrix{}, projectionMatrix{};
    Ptr isPlayer{}, isNpc{}, isDrop{}, isGadget{}, active{}, displayName{};
    Ptr stringClass{};
    size_t stringLength{}, stringChars{};
    Ptr listClass{}, listCount{}, listItem{};
    std::string error;
} espApi;
using EspEntity=std::array<unsigned char,16>;
bool CollectEspResource(EspEntity& entity,std::string& label,EspResourceTraits& traits);
void RefreshEspResourceVisibility(EspEntity& entity,EspResourceVisibility& visibility,ULONGLONG now);
struct EspCached {
    EspEntity entity{};
    uint32_t serial{};
    EspKind kind{};
    Vec3 position{};
    ULONGLONG seen{}, named{};
    std::string name, resource;
    int fruitCount{-1};
    TreeChopVisibility chopping;
    EspResourceVisibility visibility;
};
std::vector<EspEntity> espEntities;
std::unordered_map<uint64_t,EspCached> espCache;
size_t espCursor{};
uintptr_t espScene{};
uint64_t espLocalGuid{};
uint32_t espLocalSerial{};
unsigned espLastMask{}, espTotal{};
ULONGLONG espRefresh{}, espNextAttempt{}, espNextStatus{}, espNextClassification{}, espRateStart{};
unsigned espRateCount{};

void EspSignature(Ptr method,bool isStatic,const char* result,std::initializer_list<const char*> args) {
    uint32_t impl{};
    if(!method||api.paramCount(method)!=args.size()||api.generic(method)||
       strcmp(api.typeName(api.returnType(method)),result)||bool(api.methodFlags(method,&impl)&0x10)!=isStatic)
        throw std::runtime_error("ESP method signature mismatch");
    unsigned i{};
    for(auto type:args) if(strcmp(api.typeName(api.param(method,i++)),type))
        throw std::runtime_error("ESP parameter signature mismatch");
}
#include "tree_runtime.inl"
void RefreshEspTreeState(EspCached& cached,ULONGLONG now) {
    if(cached.kind!=EspKind::Tree||!cached.chopping.Due(now)) return;
    int fruit=TreeFruitCount(cached.entity);
    if(fruit>=0) cached.fruitCount=fruit;
    int previous=cached.chopping.remaining;
    cached.chopping.Observe(TreeDropCount(cached.entity),now);
    if(previous>=0&&previous!=cached.chopping.remaining)
        Log("[TREE-ESP] remaining chops %d -> %d; visible=%d",previous,cached.chopping.remaining,int(cached.chopping.Visible()));
}
void InitEsp(Ptr game,Ptr core) {
    try {
        constexpr const char* entity="miHoYo.HYG.Entities.Entity";
        Ptr entities=FindClass(game,"","Entities");
        Ptr manager=FindClass(game,"miHoYo.HYG.Entities","EntityManager");
        Ptr query=FindClass(game,"miHoYo.HYG.Entities","EntityQueryExtension");
        Ptr value=FindClass(game,"miHoYo.HYG.Entities","Entity");

        Ptr camera=FindClass(game,"","Camera");
        Ptr unityCamera=FindClass(core,"UnityEngine","Camera");
        espApi.manager=Method(entities,"GetCurrentSceneEntityManager","miHoYo.HYG.Entities.EntityManager",{});
        // The game's debug snapshot API returns a List<Entity>. Never mutate it.
        espApi.all=Method(manager,"DontUseThis_GetAllEntity","System.Collections.Generic.List<miHoYo.HYG.Entities.Entity>",{});
        EspSignature(espApi.manager,true,"miHoYo.HYG.Entities.EntityManager",{});
        EspSignature(espApi.all,false,"System.Collections.Generic.List<miHoYo.HYG.Entities.Entity>",{});
        espApi.camera=Method(camera,"GetMainCamera","UnityEngine.Camera",{});
        espApi.fallbackCamera=Property(unityCamera,"main");
        espApi.rect=Property(unityCamera,"rect");
        EspSignature(espApi.camera,true,"UnityEngine.Camera",{});
        EspSignature(espApi.fallbackCamera,true,"UnityEngine.Camera",{});
        EspSignature(espApi.rect,false,"UnityEngine.Rect",{});
        espApi.realPosition=Method(query,"GetRealPosition","UnityEngine.Vector3",{entity});
        EspSignature(espApi.realPosition,true,"UnityEngine.Vector3",{entity});
        Ptr mathematics=FindImage("Unity.Mathematics.dll");
        if(!mathematics) throw std::runtime_error("ESP Unity.Mathematics image unavailable");
        Ptr float3=FindClass(mathematics,"Unity.Mathematics","float3"); uint32_t floatAlign{};
        if(api.valueSize(float3,&floatAlign)!=sizeof(Vec3)) throw std::runtime_error("ESP float3 size mismatch");
        unsigned components{}; Ptr floatIter{};
        while(Ptr field=api.fields(float3,&floatIter)) {
            const char* name=api.fieldName(field);
            if(strlen(name)!=1||name[0]<'x'||name[0]>'z') continue;
            unsigned index=unsigned(name[0]-'x');
            if(api.fieldOffset(field)!=16+index*4) throw std::runtime_error("ESP float3 layout mismatch");
            components|=1u<<index;
        }
        if(components!=7) throw std::runtime_error("ESP float3 fields missing");
        Ptr sphere=FindClass(game,"","SphereLandCharacter");
        espApi.spherePosition=Method(sphere,"GetSpherePosition","UnityEngine.Vector3",{"Unity.Mathematics.float3"});
        EspSignature(espApi.spherePosition,true,"UnityEngine.Vector3",{"Unity.Mathematics.float3"});
        // Required: use linear matrices after the game's sphere transform.
        // An engine WorldToViewportPoint fallback could deform the point twice.
        {
            Ptr matrix=FindClass(core,"UnityEngine","Matrix4x4"); uint32_t align{};
            if(api.valueSize(matrix,&align)!=sizeof(EspMatrix)) throw std::runtime_error("Matrix size mismatch");
            unsigned found{}; Ptr iter{};
            while(Ptr field=api.fields(matrix,&iter)) {
                const char* name=api.fieldName(field);
                if(strlen(name)!=3||name[0]!='m'||name[1]<'0'||name[1]>'3'||name[2]<'0'||name[2]>'3') continue;
                unsigned index=unsigned(name[1]-'0')+unsigned(name[2]-'0')*4;
                if(api.fieldOffset(field)!=16+index*4) throw std::runtime_error("Matrix field layout mismatch");
                found|=1u<<index;
            }
            if(found!=0xffff) throw std::runtime_error("Matrix fields missing");
            espApi.viewMatrix=Property(unityCamera,"worldToCameraMatrix");
            espApi.projectionMatrix=Property(unityCamera,"projectionMatrix");
            EspSignature(espApi.viewMatrix,false,"UnityEngine.Matrix4x4",{});
            EspSignature(espApi.projectionMatrix,false,"UnityEngine.Matrix4x4",{});
        }
        espApi.isPlayer=Method(query,"IsPlayer","System.Boolean",{entity,"System.Boolean"});
        espApi.isNpc=Method(query,"IsNpc","System.Boolean",{entity});
        espApi.isDrop=Method(query,"IsDropItem","System.Boolean",{entity});
        espApi.isGadget=Method(query,"IsGadget","System.Boolean",{entity});

        espApi.displayName=Method(query,"GetDisplayName","System.String",{entity});
        espApi.active=Property(value,"IsActive");
        EspSignature(espApi.isPlayer,true,"System.Boolean",{entity,"System.Boolean"});
        for(Ptr m:{espApi.isNpc,espApi.isDrop,espApi.isGadget}) EspSignature(m,true,"System.Boolean",{entity});

        EspSignature(espApi.displayName,true,"System.String",{entity});
        EspSignature(espApi.active,false,"System.Boolean",{});
        Ptr mscorlib=FindImage("mscorlib.dll");
        if(!mscorlib) throw std::runtime_error("ESP mscorlib image unavailable");
        espApi.stringClass=FindClass(mscorlib,"System","String");
        Ptr it{};
        while(Ptr f=api.fields(espApi.stringClass,&it)) {
            if(!strcmp(api.fieldName(f),"_stringLength")) espApi.stringLength=api.fieldOffset(f);
            if(!strcmp(api.fieldName(f),"_firstChar")) espApi.stringChars=api.fieldOffset(f);
        }
        if(espApi.stringLength!=0x10||espApi.stringChars!=0x14)
            throw std::runtime_error("ESP string layout does not match dump");
        espApi.ready=true;
        Log("[ESP] Resolved scene entities, classification, camera and SphereLandCharacter.GetSpherePosition -> linear matrices");
    } catch(const std::exception& e) {
        espApi.ready=false; espApi.error=e.what();
        Log("[ESP] Unavailable: %s",e.what());
    }
    auto snapshot=esp.Read(); snapshot.available=espApi.ready; snapshot.error=espApi.error; esp.Write(snapshot);
}
uint64_t EspGuid(const EspEntity& entity) { uint64_t id{}; memcpy(&id,entity.data()+entityGuidOffset,8); return id; }
uint32_t EspSerial(const EspEntity& entity) { uint32_t id{}; memcpy(&id,entity.data()+entitySerialOffset,4); return id; }
std::string EspString(Ptr value) {
    if(!value||api.objectClass(value)!=espApi.stringClass) return {};
    int length{}; memcpy(&length,static_cast<unsigned char*>(value)+espApi.stringLength,4);
    if(length<=0||length>8192) return {};
    wchar_t chars[96]{}; length=std::min(length,95);
    memcpy(chars,static_cast<unsigned char*>(value)+espApi.stringChars,length*sizeof(wchar_t));
    if(length&&chars[length-1]>=0xD800&&chars[length-1]<=0xDBFF) --length;
    for(int i=0;i<length;++i) if(chars[i]<32||chars[i]==127) chars[i]=L' ';
    return DisplayUtf8(chars,length);
}
void ClearEspCache() { espEntities.clear(); espCache.clear(); espCursor=0; espRefresh=0; espTotal=0; espNextClassification=0; espRateStart=0; espRateCount=0; }
void RefreshEspEntities(Ptr manager,ULONGLONG now) {
    Ptr list{};
    if(!TryInvokeObject(espApi.all,manager,nullptr,list)||!list) { ClearEspCache(); espRefresh=now+1000; return; }
    Ptr cls=api.objectClass(list);
    if(cls!=espApi.listClass) {
        Ptr count=Property(cls,"Count"), item=Property(cls,"Item");
        EspSignature(count,false,"System.Int32",{});
        EspSignature(item,false,"miHoYo.HYG.Entities.Entity",{"System.Int32"});
        espApi.listClass=cls; espApi.listCount=count; espApi.listItem=item;
    }
    int count{};
    if(!TryInvokeValue(espApi.listCount,list,nullptr,count)||count<0||count>1000000) {
        ClearEspCache(); espRefresh=now+1000; return;
    }
    espTotal=static_cast<unsigned>(count);
    count=std::min(count,8192);
    std::vector<EspEntity> next; next.reserve(count);
    for(int i=0;i<count;++i) {
        Ptr args[]={&i}; EspEntity entity{};
        if(!TryInvokeValue(espApi.listItem,list,args,entity)) break;
        next.push_back(entity);
    }
    espEntities.swap(next); espCursor=espEntities.empty()?0:espCursor%espEntities.size();
    espRefresh=now+1500;
}
float EspDistance(Vec3 a,Vec3 b) { float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z; return std::sqrt(x*x+y*y+z*z); }
bool TryEspPosition(EspEntity& entity,Vec3& pos,bool knownTree=false) {
    bool valid{},active{}; Ptr args[]={entity.data()};
    return TryInvokeValue(validGet,entity.data(),nullptr,valid)&&valid&&
        TryInvokeValue(espApi.active,entity.data(),nullptr,active)&&(active||knownTree)&&
        TryInvokeValue(espApi.realPosition,nullptr,args,pos)&&ValidPosition(pos);
}
void EspTick(const Snapshot& local) {
    LARGE_INTEGER started{}, frequency{}; QueryPerformanceCounter(&started); QueryPerformanceFrequency(&frequency);
    auto settings=esp.Settings(); auto result=esp.Read();
    result.points.clear(); result.counts.fill(0); result.updated=0; result.cameraReady=false; result.fastProjection=false;
    result.available=espApi.ready&&!espApi.faulted;
    ULONGLONG now=GetTickCount64();
    if(!settings.mask) {
        ClearEspCache(); espLastMask=0; result.entityCount=0; result.scanned=0; result.truncated=false;
        result.status="ESP disabled"; esp.Write(result); return;
    }
    if(!result.available) { result.error=espApi.error; esp.Write(result); return; }
    if(!local.playerReady) {
        ClearEspCache(); result.status="Waiting for local player / world"; esp.Write(result); return;
    }
    if(now<espNextAttempt) { esp.Write(result); return; }
    try {
        Ptr manager{};
        if(!TryInvokeObject(espApi.manager,nullptr,nullptr,manager)||!manager) { ClearEspCache(); result.status="Waiting for current scene"; esp.Write(result); return; }
        uintptr_t scene=reinterpret_cast<uintptr_t>(manager);
        if(scene!=espScene||local.playerGuid!=espLocalGuid||local.playerSerial!=espLocalSerial||settings.mask!=espLastMask) {
            ClearEspCache(); espScene=scene; espLocalGuid=local.playerGuid; espLocalSerial=local.playerSerial; espLastMask=settings.mask;
        }
        Ptr camera{}; TryInvokeObject(espApi.camera,nullptr,nullptr,camera);
        if(!camera) TryInvokeObject(espApi.fallbackCamera,nullptr,nullptr,camera);
        if(!camera) { result.status="Waiting for main camera"; esp.Write(result); return; }
        EspRect rect{}; EspMatrix view{},projection{};
        if(!TryInvokeValue(espApi.rect,camera,nullptr,rect)||!TryInvokeValue(espApi.viewMatrix,camera,nullptr,view)||
           !TryInvokeValue(espApi.projectionMatrix,camera,nullptr,projection)) {
            result.status="Waiting for readable camera"; esp.Write(result); return;
        }
        result.cameraReady=true;
        if(now>=espRefresh) RefreshEspEntities(manager,now);
        // Classification is spread over ticks. Keep only value types/strings;
        // no managed object reference survives this main-thread call.
        // Discovery/classification stays at 20 Hz; camera and marker positions
        // use the faster dispatcher without multiplying discovery work.
        const size_t batch=now>=espNextClassification?std::min<size_t>(128,espEntities.size()):0;
        if(batch) espNextClassification=now+50;
        unsigned skipped{}, scanned{}; std::string firstError; LARGE_INTEGER scanStarted{}; QueryPerformanceCounter(&scanStarted);
        for(size_t n=0;n<batch;++n) {
            LARGE_INTEGER current{}; QueryPerformanceCounter(&current);
            if(n&&double(current.QuadPart-scanStarted.QuadPart)/double(frequency.QuadPart)>.003) break;
            ++scanned; EspEntity entity=espEntities[espCursor++]; espCursor%=espEntities.size();
            uint64_t guid=EspGuid(entity); uint32_t serial=EspSerial(entity);
            if(!guid||guid==local.playerGuid) continue;
            try {
                auto previous=espCache.find(guid);
                bool knownTree=previous!=espCache.end()&&previous->second.serial==serial&&previous->second.kind==EspKind::Tree;
                Vec3 pos{};
                if(!TryEspPosition(entity,pos,knownTree)) { espCache.erase(guid); ++skipped; continue; }
                Ptr args[]={entity.data()};
                if(!ValidPosition(pos)||EspDistance(pos,local.position)>settings.maxDistance) { espCache.erase(guid); continue; }
                bool playerOption=false; Ptr playerArgs[]={entity.data(),&playerOption};
                EspKind kind=EspKind::Count; std::string resource; EspResourceTraits traits;
                bool classificationKnown=true;
                auto query=[&](Ptr method,Ptr* parameters) {
                    bool value{}; if(!TryInvokeValue(method,nullptr,parameters,value)) classificationKnown=false; return value;
                };
                // Tree identity belongs to this GUID/serial, not its current
                // interaction/drop tags. Hits must not reclassify it as loot.
                if(knownTree) kind=EspKind::Tree;
                else if(query(espApi.isPlayer,playerArgs)) kind=EspKind::Player;
                else if(query(espApi.isNpc,args)) kind=EspKind::Npc;
                else if(TreeIs(entity)) kind=EspKind::Tree;
                else if(query(espApi.isDrop,args)) kind=EspKind::Drop;
                else if(CollectEspResource(entity,resource,traits)) {
                    kind=traits.waterBud?EspKind::WaterBud:(resource=="Fish"?EspKind::Fish:EspKind::Collectable);
                }
                else if(query(espApi.isGadget,args)) kind=EspKind::Gadget;
                if(!classificationKnown) { espCache.erase(guid); ++skipped; continue; }
                if(!EspEnabled(settings.mask,kind)) { espCache.erase(guid); continue; }
                auto& cached=espCache[guid];
                if(cached.serial!=serial) cached={};
                cached.entity=entity; cached.serial=serial; cached.kind=kind; cached.position=pos; cached.seen=now; cached.resource=resource;
                cached.visibility.Classify(traits);
                RefreshEspTreeState(cached,now);
                if(!cached.named||now-cached.named>5000) {
                    Ptr text{};
                    if(TryInvokeObject(espApi.displayName,nullptr,args,text)) cached.name=EspString(text);
                    cached.named=now;
                }
            } catch(const std::exception& e) { espCache.erase(guid); ++skipped; if(firstError.empty()) firstError=e.what(); }
        }
        std::vector<std::pair<uint64_t,EspCached*>> nearest;
        for(auto it=espCache.begin();it!=espCache.end();) {
            if(now-it->second.seen>5000||!EspEnabled(settings.mask,it->second.kind)) it=espCache.erase(it);
            else {
                // Keep depleted trees cached: a later resource reset can make
                // them visible again without waiting for a new entity identity.
                nearest.push_back({it->first,&it->second});
                ++it;
            }
        }
        std::sort(nearest.begin(),nearest.end(),[&](const auto& a,const auto& b) {
            return EspDistance(a.second->position,local.position)<EspDistance(b.second->position,local.position);
        });
        result.truncated=espTotal>8192||nearest.size()>512;
        for(size_t i=0;i<std::min<size_t>(nearest.size(),512)&&result.points.size()<256;++i) {
            auto& cached=*nearest[i].second;
            try {
                Vec3 pos{};
                if(!TryEspPosition(cached.entity,pos,cached.kind==EspKind::Tree)) {
                    // No pointer to this erased entry is used again in nearest.
                    espCache.erase(nearest[i].first); ++skipped; continue;
                }
                cached.position=pos;
                float distance=EspDistance(pos,local.position); if(distance>settings.maxDistance) continue;
                // Keep hidden entries in discovery/cache so regrowth can restore
                // them. Refresh only plant state at 4 Hz, independent of names.
                if(cached.visibility.Due(now)) RefreshEspResourceVisibility(cached.entity,cached.visibility,now);
                if(!cached.visibility.Visible()) continue;
                // Fruit depletion is not chopping depletion. Only confirmed
                // zero remaining wood drops hides a valid tree marker.
                RefreshEspTreeState(cached,now);
                if(cached.kind==EspKind::Tree&&!cached.chopping.Visible()) continue;
                // Keep cached coordinates/range in world space. Deform only the
                // display anchor, with the current game sphere settings each tick.
                Vec3 projected{};
                if(!EspCurvedViewport(view,projection,pos,settings.anchorHeight,[](Vec3 world) {
                    Ptr a[]={&world}; Vec3 curved{};
                    if(!TryInvokeValue(espApi.spherePosition,nullptr,a,curved)) return Vec3{NAN,NAN,NAN};
                    return curved;
                },projected.x,projected.y,projected.z)) continue;
                float x{},y{}; if(!EspProject(projected.x,projected.y,projected.z,rect,x,y)) continue;
                result.points.push_back({cached.kind,x,y,distance,nearest[i].first,cached.name,cached.fruitCount,cached.resource});
                ++result.counts[static_cast<unsigned>(cached.kind)];
            } catch(const std::exception& e) { ++skipped; if(firstError.empty()) firstError=e.what(); }
        }
        if(result.points.size()==256) result.truncated=true;
        result.entityCount=espTotal; result.scanned=scanned; result.updated=now;
        if(!espRateStart) espRateStart=now;
        ++espRateCount;
        if(now-espRateStart>=1000) {
            result.updateHz=static_cast<float>(espRateCount)*1000.f/static_cast<float>(now-espRateStart);
            espRateStart=now; espRateCount=0;
        }
        LARGE_INTEGER ended{}; QueryPerformanceCounter(&ended);
        result.sampleMs=static_cast<float>(double(ended.QuadPart-started.QuadPart)*1000./double(frequency.QuadPart));
        result.fastProjection=true;
        result.status="Active (game sphere transform + camera matrices)";
        result.error=firstError;
        if(now>=espNextStatus) {
            Log("[ESP] mask=0x%X scene=%u cached=%zu visible=%zu (player=%u npc=%u collectable=%u drop=%u gadget=%u tree=%u)%s",
                settings.mask,espTotal,espCache.size(),result.points.size(),result.counts[0],result.counts[1],result.counts[2],result.counts[3],result.counts[4],result.counts[5],result.truncated?"; bounded scan/display":"");
            if(skipped) Log("[ESP] Skipped %u entity reads this tick: %s",skipped,firstError.c_str());
            Log("[ESP] Updates=%.1f Hz sample=%.2f ms projection=%s height=%.2f (visual positions)",result.updateHz,result.sampleMs,
                "game-sphere + matrix",settings.anchorHeight);
            espNextStatus=now+10000;
        }
    } catch(const std::exception& e) {
        ClearEspCache(); espNextAttempt=now+1500; result.points.clear(); result.updated=0;
        result.status="ESP read failed; retrying";
        if(result.error!=e.what()) Log("[ESP] %s",e.what());
        result.error=e.what();
    }
    esp.Write(result);
}
unsigned EspGuardedTick(const Snapshot& local) {
    __try { EspTick(local); return 0; }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
void UpdateEsp(const Snapshot& local) {
    unsigned fault=EspGuardedTick(local);
    if(fault) {
        espApi.faulted=true; espApi.error="Native ESP fault; ESP disabled for this session. See log.";
        ClearEspCache(); auto result=esp.Read(); result.points.clear(); result.updated=0;
        result.available=false; result.error=espApi.error; esp.Write(result);
        Log("[ESP] Native fault 0x%08X; ESP stopped, existing controls preserved",fault);
    }
}
