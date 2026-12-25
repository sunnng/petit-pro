void FarFlowerState(EspEntity& entity,CollectFacts& facts) {
    if(!facts.flower||facts.tree||facts.crop||ResourceExcluded(facts)||!collectApi.flowerRequest) return;
    uint64_t guid=EspGuid(entity); Ptr args[]={&guid};
    Ptr info{};
    facts.flowerStateKnown=TryInvokeObject(collectApi.flowerInfo,nullptr,args,info)&&info&&
        api.objectClass(info)==collectApi.flowerClass&&TryInvokeValue(collectApi.flowerHarvested,info,nullptr,facts.flowerHarvested);
}
bool CanUseDropInteraction(EspEntity& player,EspEntity& target) {
    Vec3 origin{}; Ptr originArgs[]={player.data()};
    if(!TryInvokeValue(collectApi.interactionPosition,nullptr,originArgs,origin)||!ValidPosition(origin)) return false;
    uint32_t tag=collectApi.actions[4]; bool reachable{}; int slot=-1;
    Ptr check[]={player.data(),&origin,target.data(),&tag};
    if(!TryInvokeValue(collectApi.canInteract,nullptr,check,reachable)||!reachable) return false;
    Ptr slots[]={player.data(),target.data(),&tag};
    bool read=TryInvokeValue(collectApi.bestSlot,nullptr,slots,slot);
    return RangeDropInteraction(true,read,reachable,slot);
}
void FarPickupFiltered(FarPickupSnapshot& s,EspEntity& entity,const ResourceInfo& r) {
    ++s.skipped;
    unsigned sample{};
    if(ResourceExcluded(r.facts)) sample=++s.excluded;
    else if(r.facts.tree) sample=++s.emptyTrees;
    else if(r.facts.flower) sample=++s.emptyFlowers;
    else if(!r.slots) sample=++s.noSlot;
    else sample=++s.unsupported;
    // Bounded diagnostic samples: names/configs show what the whitelist missed.
    if(sample>8) return;
    std::string name;
    if(espApi.displayName&&espApi.stringClass) {
        Ptr args[]={entity.data()},text{}; if(TryInvokeObject(espApi.displayName,nullptr,args,text)) name=EspString(text);
    }
    Log("[PICKUP-FILTER] guid=%llu config=%u name=%s slots=0x%X tree=%d chops=%d mine=%d flower=%d flowerState=%d harvested=%d crop=%d material=%d drop=%d excluded=%d beach=%d insect=%d catchable=%d looseFruit=%d farmingBlacklist=%d effectiveBlacklist=%d furniture=%d special=%d",
        EspGuid(entity),r.config,name.c_str(),r.slots,r.facts.tree,r.facts.dropCount,r.facts.canMine,r.facts.flower,
        r.facts.flowerStateKnown,r.facts.flowerHarvested,r.facts.crop,r.facts.naturalMaterial,r.facts.drop,ResourceExcluded(r.facts),
        r.facts.beach,r.facts.insect,r.facts.creatureCatchable,r.facts.fruit,r.facts.farmingBlacklist,r.facts.blacklisted,r.facts.furniture,r.facts.specialItem);
}
// Scanning, observations and dispatch advance independently on the Unity thread.
struct FarPickupWatch { EspEntity entity{}; uint32_t config{}; ULONGLONG issued{}; CollectKind kind{}; };
struct FarPickupRun {
    uintptr_t scene{}; uint64_t player{}; uint32_t serial{};
    float radius{}; unsigned mask{};
    bool scanning{}; size_t scan{}, observeCursor{}; uint64_t generation{};
    ULONGLONG scanFinished{}, nextNetwork{}, refreshDrops{};
    uint64_t axeFocus{},axeInputEpoch{}; uint32_t axeFocusSerial{};
    int axeFocusSlot{-1};
    ULONGLONG axeFocusUntil{},axeSettleUntil{};
    uint64_t plantFocus{},plantInputEpoch{}; uint32_t plantSerial{}; ULONGLONG plantSettleUntil{};
    std::vector<EspEntity> entities;
    std::unordered_map<uint64_t,CollectCandidate> targets;
    std::vector<FarPickupWatch> pending;
} farRun;
struct RangeWorkBudget {
    LARGE_INTEGER start{},frequency{};
    RangeWorkBudget() { QueryPerformanceCounter(&start); QueryPerformanceFrequency(&frequency); }
    bool Spent(double ms) const {
        LARGE_INTEGER now{}; QueryPerformanceCounter(&now);
        return double(now.QuadPart-start.QuadPart)*1000.0/frequency.QuadPart>=ms;
    }
};
RangePickupCooldown rangeCooldown;
bool rangeSession{}; ULONGLONG rangeNextWorld{}, rangeNextAction{};
uintptr_t rangeScene{}; uint64_t rangePlayer{}; uint32_t rangeSerial{};
void PublishFarPickup(FarPickupSnapshot& s) {
    s.creatureAvailable=creatureApi.ready;
    s.queued=unsigned(farRun.targets.size()); s.observing=unsigned(farRun.pending.size()); farPickup.Write(s);
}
void StopFarPickup(FarPickupSnapshot& s,const char* status) {
    s.unconfirmed+=unsigned(farRun.pending.size());
    farRun={}; rangeAxePipeline.Clear(); farPickupActive=false; s.status=status;
    Log("[PICKUP] %s; calls=%u targetChanges=%u unconfirmed=%u skipped=%u; inventory UNVERIFIED",
        status,s.calls,s.changed,s.unconfirmed,s.skipped);
}
void ObserveRangeTargets(FarPickupSnapshot& s,ULONGLONG now) {
    RangeWorkBudget budget;
    const size_t limit=std::min(size_t(32),farRun.pending.size());
    for(size_t checked=0;checked<limit&&!farRun.pending.empty();++checked) {
        if(checked&&budget.Spent(1.0)) break;
        if(farRun.observeCursor>=farRun.pending.size()) farRun.observeCursor=0;
        auto& watch=farRun.pending[farRun.observeCursor]; bool changed=false;
        try {
            bool active{}; uint32_t config{};
            bool known=TryCollectEntityValid(watch.entity,active);
            if(known&&active) known=TryInvokeValue(treeApi.configId,watch.entity.data(),nullptr,config);
            changed=known&&(!active||config!=watch.config);
            if(watch.kind==CollectKind::Water) {
                auto water=known&&active&&config==watch.config?ReadFlowerWater(watch.entity):FlowerWaterState{};
                changed=water.known&&water.watered;
            }
            if(known&&!changed&&watch.kind==CollectKind::Flower) {
                CollectFacts facts; facts.flower=true; FarFlowerState(watch.entity,facts);
                changed=facts.flowerStateKnown&&facts.flowerHarvested;
            }
        } catch(...) {}
        if(changed||now-watch.issued>=RangeObservationTime(watch.kind)) {
            if(watch.kind==CollectKind::Water) {
                Log("[WATER] target=%llu watered=%d elapsed=%llu; %s",EspGuid(watch.entity),int(changed),now-watch.issued,
                    changed?"observed watered state":"unconfirmed; back off target for 30s");
                if(!changed) rangeCooldown.Reserve(EspGuid(watch.entity),EspSerial(watch.entity),now,30000);
            }
            if(changed) ++s.changed; else ++s.unconfirmed;
            Log("[PICKUP-RESULT] target=%llu %s elapsed=%llums; cause UNKNOWN inventory UNVERIFIED",
                EspGuid(watch.entity),changed?"target changed":"unconfirmed",now-watch.issued);
            farRun.pending.erase(farRun.pending.begin()+farRun.observeCursor);
        } else ++farRun.observeCursor;
    }
}
void AdvanceAxePipeline(FarPickupSnapshot& s,ULONGLONG now) {
    auto result=rangeAxePipeline.Take(now); if(!result.id.target) return;
    bool accepted=result.replied&&result.code==0;
    rangeCooldown.Reserve(result.id.target,result.id.targetSerial,now,AxeTargetCooldown(result));
    if(accepted) {
        ++s.axeAccepted;
        farRun.axeFocus=result.id.target; farRun.axeFocusSerial=result.id.targetSerial;
        farRun.axeFocusUntil=now+2500;
    } else {
        if(result.replied) ++s.axeRejected; else ++s.axeTimeouts;
        farRun.axeFocus=0;
    }
    farRun.axeSettleUntil=0; farRun.refreshDrops=now+100;
    Log("[AXE-RESULT] target=%llu route=%s reply=%d code=%d accepted=%d cooldown=%llums; inventory UNVERIFIED",
        result.id.target,result.id.mine?"mine":"tree",result.replied,result.code,accepted,AxeTargetCooldown(result));
}
bool ReadAxePlanningSlots(EspEntity& player,EspEntity& target,uint32_t tag,std::vector<AxeInteractionSlot>& slots) {
    // Matches GetBestInteractionPosition's search mode. GetBestSlotByTag uses
    // false and filters out slots requiring an approach from the current position.
    bool planning=true; Ptr list{}; Ptr args[]={player.data(),target.data(),&tag,&planning};
    if(!TryInvokeObject(collectApi.axeSearchSlots,nullptr,args,list)||!list) return false;
    Ptr cls=api.objectClass(list);
    if(cls!=collectApi.axeSlotListClass) {
        Ptr count=Property(cls,"Count"),item=Property(cls,"Item");
        EspSignature(count,false,"System.Int32",{});
        EspSignature(item,false,"miHoYo.HYG.Entities.InteractInfo",{"System.Int32"});
        collectApi.axeSlotCount=count; collectApi.axeSlotItem=item; collectApi.axeSlotListClass=cls;
    }
    int count{};
    if(!TryInvokeValue(collectApi.axeSlotCount,list,nullptr,count)||count<0||count>64) return false;
    for(int i=0;i<count;++i) {
        AxeInteractionSlot slot; Ptr itemArgs[]={&i};
        if(!TryInvokeValue(collectApi.axeSlotItem,list,itemArgs,slot)) return false;
        slots.push_back(slot);
    }
    return true;
}
bool FaceAxeTarget(EspEntity& player,Vec3 origin,Vec3 target) {
    std::array<float,4> rotation;
    if(!ValidPosition(origin)||!ValidPosition(target)||!AxeFacingRotation(target.x-origin.x,target.z-origin.z,rotation)) return false;
    uint64_t guid=EspGuid(player);
    // Native CsUIUtil forwards these four floats unchanged as Quaternion x/y/z/w
    // to the game's entity rotation command, including its normal update path.
    Ptr args[]={&guid,&rotation[0],&rotation[1],&rotation[2],&rotation[3]};
    Invoke(collectApi.axeSetRotation,nullptr,args); return true;
}
AxePositionResult PrepareAxePosition(EspEntity& player,CollectCandidate& target,bool mine,ULONGLONG now) {
    uint32_t tag=collectApi.actions[mine?7:6]; int slot=-1;
    unsigned standChecks=0; float plannedRadius=NAN,anchorDistance=NAN;
    bool sameFocus=farRun.axeFocus==EspGuid(target.entity)&&farRun.axeFocusSerial==EspSerial(target.entity)&&now<farRun.axeFocusUntil;
    auto reject=[&](const char* reason,int planned=-1,size_t count=0) {
        Log("[AXE-POSITION] target=%llu route=%s reason=%s currentSlot=%d plannedSlot=%d candidates=%zu distance=%.2f checks=%u radius=%.2f anchorOffset=%.3f; no attack sent",
            EspGuid(target.entity),mine?"mine":"tree",reason,slot,planned,count,target.distance,standChecks,plannedRadius,anchorDistance);
        return AxePositionResult::Rejected;
    };
    Ptr slotArgs[]={player.data(),target.entity.data(),&tag};
    // Recheck the slot we actually moved to, using the CURRENT position and
    // native auto-forward check. A new orientation-ranked search must not veto
    // a valid arrival simply because teleport preserves the player's facing.
    if(sameFocus&&farRun.axeFocusSlot>=0) slot=farRun.axeFocusSlot;
    else if(!TryInvokeValue(collectApi.bestSlot,nullptr,slotArgs,slot)) return reject("current-slot-read");
    Vec3 origin{}; Ptr playerArgs[]={player.data()};
    Vec3 targetPosition=CollectPosition(target.entity),realOrigin=CollectPosition(player);
    if(!TryInvokeValue(collectApi.interactionPosition,nullptr,playerArgs,origin)||!ValidPosition(origin)||
       !ValidPosition(targetPosition)||!ValidPosition(realOrigin)) return reject("position-read");
    bool allowed{}; Ptr check[]={player.data(),&origin,target.entity.data(),&tag,&slot};
    if(slot>=0&&!TryInvokeValue(collectApi.axeCanStand,nullptr,check,allowed)) return reject("current-position-check-read");
    target.distance=EspDistance(realOrigin,targetPosition);
    bool alreadyPlaced=sameFocus&&farRun.axeSettleUntil;
    const char* reason=alreadyPlaced?"post-move-not-reachable":"planning-empty";
    int planned=-1; size_t count=0;
    auto result=ResolveAxeApproach(slot>=0&&AxeReachReady(target.distance,allowed),alreadyPlaced,
        [&](std::vector<AxeInteractionSlot>& slots) {
            if(!ReadAxePlanningSlots(player,target.entity,tag,slots)) { reason="planning-read"; return false; }
            count=slots.size(); return true;
        },[&](int candidate) {
            planned=candidate; Vec3 anchor{}; Ptr positionArgs[]={player.data(),target.entity.data(),&tag,&candidate};
            reason="candidate-position";
            if(!teleport||!TryInvokeValue(collectApi.axePosition,nullptr,positionArgs,anchor)||!ValidPosition(anchor)||
               !AxeReachReady(EspDistance(anchor,targetPosition),true)) return false;
            float radius=NAN;
            TryInvokeValue(collectApi.axeRadius,nullptr,positionArgs,radius);
            plannedRadius=radius; anchorDistance=EspDistance(anchor,targetPosition);
            std::vector<Vec3> positions{anchor};
            for(auto offset:AxeStandOffsets(origin.x-anchor.x,origin.z-anchor.z,radius))
                positions.push_back({anchor.x+offset[0],anchor.y,anchor.z+offset[1]});
            for(auto destination:positions) {
                if(standChecks>=33) { reason="stand-search-limit"; break; }
                ++standChecks;
                reason="candidate-distance";
                if(!ValidPosition(destination)||!AxeReachReady(EspDistance(destination,targetPosition),true)) continue;
                std::array<float,4> rotation;
                reason="candidate-facing";
                if(!AxeFacingRotation(targetPosition.x-destination.x,targetPosition.z-destination.z,rotation)) continue;
                Ptr candidateCheck[]={player.data(),&destination,target.entity.data(),&tag,&candidate};
                reason="candidate-check";
                if(!TryInvokeValue(collectApi.axeCanStand,nullptr,candidateCheck,allowed)||!allowed) continue;
                bool optionA=false,optionB=false,placed=false;
                alignas(16) std::array<unsigned char,120> placement{};
                Ptr move[]={player.data(),&destination,&optionA,&optionB,placement.data()};
                reason="placement-rejected";
                if(!TryInvokeValue(teleport,nullptr,move,placed)||!placed) continue;
                farRun.axeFocus=EspGuid(target.entity); farRun.axeFocusSerial=EspSerial(target.entity);
                farRun.axeFocusSlot=candidate;
                farRun.axeSettleUntil=now+250; farRun.axeFocusUntil=now+2500;
                farRun.axeInputEpoch=collectionManualInputEpoch.load();
                FaceAxeTarget(player,destination,targetPosition);
                Log("[AXE-POSITION] target=%llu route=%s moved to game slot=%d currentSlot=%d candidates=%zu checks=%u radius=%.2f standOffset=%.2f dest=(%.2f,%.2f,%.2f); rotation requested; wait for pose sync before attack",
                    farRun.axeFocus,mine?"mine":"tree",candidate,slot,count,standChecks,radius,EspDistance(destination,targetPosition),destination.x,destination.y,destination.z);
                return true;
            }
            return false;
        });
    if(result==AxePositionResult::Ready) {
        Vec3 forward{}; bool known{}; Ptr args[]={player.data(),&forward};
        if(!TryInvokeValue(collectApi.axeForward,nullptr,args,known)||!known) return reject("facing-read");
        if(!AxeFacingAligned(targetPosition.x-origin.x,targetPosition.z-origin.z,forward.x,forward.z)) {
            if(alreadyPlaced) return reject("post-move-facing");
            if(!FaceAxeTarget(player,origin,targetPosition)) return reject("facing-direction");
            farRun.axeFocus=EspGuid(target.entity); farRun.axeFocusSerial=EspSerial(target.entity);
            farRun.axeFocusSlot=slot; farRun.axeSettleUntil=now+250; farRun.axeFocusUntil=now+2500;
            farRun.axeInputEpoch=collectionManualInputEpoch.load();
            Log("[AXE-POSITION] target=%llu turning toward target; wait for facing readback before attack",farRun.axeFocus);
            return AxePositionResult::Waiting;
        }
        farRun.axeFocusSlot=slot;
    }
    return result==AxePositionResult::Rejected?reject(reason,planned,count):result;
}
AxePositionResult PreparePlantPosition(EspEntity& player,CollectCandidate& target,ULONGLONG now) {
    auto guid=EspGuid(target.entity); auto serial=EspSerial(target.entity);
    Vec3 origin=CollectPosition(player),position=CollectPosition(target.entity);
    if(!ValidPosition(origin)||!ValidPosition(position)) return AxePositionResult::Rejected;
    bool focused=farRun.plantFocus==guid&&farRun.plantSerial==serial;
    if(focused&&farRun.plantInputEpoch!=collectionManualInputEpoch.load()) return AxePositionResult::Rejected;
    target.distance=EspDistance(origin,position);
    if(!PlantInReach(target.distance)) {
        if(focused||!teleport) return AxePositionResult::Rejected;
        float dx=origin.x-position.x,dz=origin.z-position.z,length=sqrtf(dx*dx+dz*dz);
        if(length<.01f) { dx=1; dz=0; length=1; }
        for(unsigned i=0;i<8;++i) {
            float angle=float(i)*.785398163f,c=cosf(angle),s=sinf(angle);
            Vec3 destination{position.x+1.5f*(dx*c-dz*s)/length,position.y,position.z+1.5f*(dx*s+dz*c)/length};
            bool a=false,b=false,placed{}; alignas(16) std::array<unsigned char,120> placement{};
            Ptr args[]={player.data(),&destination,&a,&b,placement.data()};
            if(!TryInvokeValue(teleport,nullptr,args,placed)||!placed) continue;
            FaceAxeTarget(player,destination,position);
            farRun.plantFocus=guid; farRun.plantSerial=serial; farRun.plantInputEpoch=collectionManualInputEpoch.load();
            farRun.plantSettleUntil=now+250;
            Log("[PLANT] placed near target=%llu; waiting for position/facing readback",guid);
            return AxePositionResult::Waiting;
        }
        return AxePositionResult::Rejected;
    }
    Vec3 forward{}; bool known{}; Ptr args[]={player.data(),&forward};
    if(!TryInvokeValue(collectApi.axeForward,nullptr,args,known)||!known) return AxePositionResult::Rejected;
    if(!AxeFacingAligned(position.x-origin.x,position.z-origin.z,forward.x,forward.z)) {
        if(focused||!FaceAxeTarget(player,origin,position)) return AxePositionResult::Rejected;
        farRun.plantFocus=guid; farRun.plantSerial=serial; farRun.plantInputEpoch=collectionManualInputEpoch.load();
        farRun.plantSettleUntil=now+250; return AxePositionResult::Waiting;
    }
    return AxePositionResult::Ready;
}
void BeginRangeScan(Ptr manager,ULONGLONG now,bool clearQueue) {
    if(clearQueue) farRun.targets.clear();
    CollectSnapshot snapshot; RefreshCollect(manager,now,snapshot);
    farRun.entities=collectEntities; farRun.scan=0; farRun.scanning=true; ++farRun.generation;
}
void AddNearbyWaterTargets(EspEntity& player,WaterBatch& batch,std::vector<FarPickupWatch>& watches,ULONGLONG now) {
    Vec3 origin=CollectPosition(player); if(!ValidPosition(origin)) return;
    std::vector<CollectCandidate> nearby;
    for(const auto& entry:farRun.targets) {
        const auto& target=entry.second;
        if(target.kind!=CollectKind::Water||!PlantInReach(EspDistance(target.position,origin))) continue;
        nearby.push_back(target);
    }
    std::sort(nearby.begin(),nearby.end(),[&](const auto& a,const auto& b) {
        return EspDistance(a.position,origin)<EspDistance(b.position,origin);
    });
    RangeWorkBudget budget;
    for(size_t i=0;i<nearby.size()&&i<128&&batch.targets.size()<WaterBatch::Limit;++i) {
        if(i&&budget.Spent(3.0)) break;
        auto target=nearby[i]; auto guid=EspGuid(target.entity); auto serial=EspSerial(target.entity);
        if(std::any_of(farRun.pending.begin(),farRun.pending.end(),[&](const auto& w) {
            return EspGuid(w.entity)==guid&&EspSerial(w.entity)==serial;
        })) continue;
        auto resource=CollectInspect(target.entity);
        if(!WaterFlowerIdentity(resource.facts)) continue;
        Vec3 position=CollectPosition(target.entity); if(!ValidPosition(position)) continue;
        float distance=EspDistance(position,origin);
        if(!PlantInReach(distance)||!FarPickupInRange(distance,farRun.radius)||
            !rangeCooldown.Ready(guid,serial,now,distance)) continue;
        auto state=ReadFlowerWater(target.entity);
        if(batch.Add(guid,state,distance,true)) watches.push_back({target.entity,resource.config,now,CollectKind::Water});
    }
}
void ScanRangeSlice(FarPickupSnapshot& s,Vec3 origin,ULONGLONG now) {
    RangeWorkBudget budget;
    for(unsigned count=0;count<128&&farRun.scan<farRun.entities.size();++count) {
        if(count&&budget.Spent(2.0)) break;
        auto entity=farRun.entities[farRun.scan++]; ++s.scanned;
        try {
            if(!CollectEntityValid(entity)||EspGuid(entity)==farRun.player) continue;
            if(SkipAutoDropPickup(EspGuid(entity))) continue;
            Vec3 position=CollectPosition(entity); float distance=EspDistance(position,origin);
            if(!ValidPosition(position)) { ++s.readErrors; continue; }
            if(!FarPickupInRange(distance,farRun.radius)) continue;
            if(!rangeCooldown.Ready(EspGuid(entity),EspSerial(entity),now,distance)) continue;
            auto resource=CollectInspect(entity);
            InspectRangeCreature(entity,resource,farRun.mask,s);
            if(farRun.mask&FarFlowerMask) FarFlowerState(entity,resource.facts);
            InspectWaterFlower(entity,resource.facts,farRun.mask);
            auto kind=FarPickupKind(resource.facts,resource.slots,farRun.mask);
            if(kind==CollectKind::None&&autoCollectTools&&assistApi.tools)
                kind=CreatureToolCandidate(resource.facts,farRun.mask);
            if(kind==CollectKind::None) { FarPickupFiltered(s,entity,resource); continue; }
            CollectCandidate target; target.entity=entity; target.kind=kind; target.drop=resource.facts.drop||resource.facts.fruit;
            target.distance=distance; target.position=position; target.seen=farRun.generation;
            auto it=farRun.targets.find(EspGuid(entity));
            if(it==farRun.targets.end()||EspSerial(it->second.entity)!=EspSerial(entity)) ++s.total;
            farRun.targets[EspGuid(entity)]=target;
        } catch(const std::exception&) { ++s.skipped; ++s.readErrors; }
    }
    if(farRun.scan==farRun.entities.size()) {
        for(auto it=farRun.targets.begin();it!=farRun.targets.end();) {
            if(it->second.seen!=farRun.generation) it=farRun.targets.erase(it); else ++it;
        }
        farRun.scanning=false; farRun.entities.clear(); farRun.scanFinished=now;
    }
}
void FarPickupTick() {
    auto s=farPickup.Read(); auto now=GetTickCount64();
    if(!farPickupEnabled) {
        if(rangeSession||farPickupActive) {
            StopFarPickup(s,"Automatic range collection disabled"); rangeSession=false; rangeNextWorld=0; PublishFarPickup(s);
        }
        return;
    }
    if(!rangeSession) { s={}; rangeSession=true; rangeNextWorld=0; }
    if(now<rangeNextWorld) return;
    try {
        s.available=collectApi.ready&&collectApi.pickupRequest;
        if(!s.available) {
            farPickupEnabled=false; StopFarPickup(s,"Range collection unavailable; see log"); PublishFarPickup(s); return;
        }
        if(collectPress.Active()||pendingCollect.active) {
            // A press/observation is our own transient state; if it never resolves
            // (e.g. a faulted release), range collection must not stall forever.
            static ULONGLONG blockedSince{};
            if(!blockedSince) blockedSince=now;
            else if(now-blockedSince>=8000) {
                blockedSince=0; collectPress.Clear(); pendingCollect={};
                Log("[PICKUP] Stale press/observation cleared after 8s; range collection resumes");
            }
            s.status="Finishing previous nearby interaction"; PublishFarPickup(s); return;
        }
        EspEntity player{}; Ptr manager{};
        if(!TryInvokeValue(playerGet,nullptr,nullptr,player)||!TryInvokeObject(collectApi.manager,nullptr,nullptr,manager)||
           !manager||!CollectEntityValid(player)) {
            if(farPickupActive) StopFarPickup(s,"Waiting for playable world"); else s.status="Waiting for playable world";
            rangeNextWorld=now+500; PublishFarPickup(s); return;
        }
        if(farPickupActive&&(reinterpret_cast<uintptr_t>(manager)!=farRun.scene||EspGuid(player)!=farRun.player||EspSerial(player)!=farRun.serial))
            StopFarPickup(s,"World/player changed; discarding previous targets");
        if(!farPickupActive) {
            farRun={}; rangeAxePipeline.Clear();
            farRun.scene=reinterpret_cast<uintptr_t>(manager); farRun.player=EspGuid(player); farRun.serial=EspSerial(player);
            if(rangeScene!=farRun.scene||rangePlayer!=farRun.player||rangeSerial!=farRun.serial) {
                rangeCooldown.Clear(); rangeScene=farRun.scene; rangePlayer=farRun.player; rangeSerial=farRun.serial;
            }
            farRun.radius=farPickupRadius.load(); farRun.mask=farPickupMask.load(); farPickupActive=true;
            Log("[PICKUP] v21 continuous pipeline player=%llu radius=%.1f; independent scan/observation; no 16-target truncation",farRun.player,farRun.radius);
        }
        AdvanceAxePipeline(s,now);
        ObserveRangeTargets(s,now);
        if(std::any_of(farRun.pending.begin(),farRun.pending.end(),[](const auto& w){return w.kind==CollectKind::Water||w.kind==CollectKind::Flower;})) {
            s.status="Waiting for flower harvest / watering state / 等待采花或浇水状态同步"; PublishFarPickup(s); return;
        }
        if(menuVisible||!CollectForeground()||autoReelEnabled||(GetAsyncKeyState(VK_LBUTTON)&0x8000)) {
            s.status=menuVisible?"Paused: hide menu":autoReelEnabled?"Paused: turn off fishing assist":"Paused: focus/manual input";
            PublishFarPickup(s); return;
        }
        if(assistPaused) { s.status="Waiting for stamina / food action"; PublishFarPickup(s); return; }
        if(farRun.axeInputEpoch!=collectionManualInputEpoch.load()) {
            farRun.axeFocus=0; farRun.axeSettleUntil=0;
        }
        Vec3 origin=CollectPosition(player);
        if(!ValidPosition(origin)) { s.status="Waiting for valid player position"; PublishFarPickup(s); return; }
        bool settingsChanged=farRun.radius!=farPickupRadius.load()||farRun.mask!=farPickupMask.load();
        if(!FarPickupInRange(0,farPickupRadius.load())) {
            farPickupEnabled=false; StopFarPickup(s,"Invalid collection radius"); PublishFarPickup(s); return;
        }
        if(settingsChanged) { farRun.radius=farPickupRadius.load(); farRun.mask=farPickupMask.load(); }
        bool dropsDue=farRun.refreshDrops&&now>=farRun.refreshDrops;
        if(!farRun.generation||RangePickupRefresh(settingsChanged,farRun.scanning,now-farRun.scanFinished)||(dropsDue&&!farRun.scanning)) {
            if(dropsDue) farRun.refreshDrops=0;
            BeginRangeScan(manager,now,settingsChanged);
        }
        if(farRun.scanning) ScanRangeSlice(s,origin,now);
        if(rangeAxePipeline.Active()||now<farRun.axeSettleUntil||now<farRun.plantSettleUntil) {
            s.status="Waiting for axe reply / position sync; scanning continues"; PublishFarPickup(s); return;
        }
        if(autoCollectTools&&assistSwitch.Pending()!=CollectKind::None) {
            s.status="Waiting for requested tool to become held; scanning continues"; PublishFarPickup(s); return;
        }
        s.status="Collecting continuously; observations do not block the queue";
        if(now<farRun.nextNetwork||now<rangeNextAction) { PublishFarPickup(s); return; }
        // Busy gate diagnosis: a scene change can leave our button sequence
        // unreleased, which keeps the game's interaction alive and blocks every
        // dispatch until something (a manual pickup) clears it.
        static ULONGLONG busySince{}, busyLoggedAt{}, busyFailOpenUntil{}, busyBypassUntil{};
        if(CollectBusy(player)) {
            if(!busySince) busySince=now;
            const ULONGLONG busyFor=now-busySince;
            if(now>=busyLoggedAt) {
                busyLoggedAt=now+2000;
                Log("[PICKUP] busy gate held %llums (press=%d pending=%d targets=%zu)",
                    busyFor,collectPress.Active()?1:0,pendingCollect.active?1:0,farRun.targets.size());
            }
            if(busyFor>=3000&&collectPress.Active()) {
                collectPress.Clear();
                Ptr ignored{};
                Ptr upArgs[]={collectPressTarget.data(),&collectPressTag,&collectApi.phaseUp};
                if(TryInvokeObject(collectApi.buttonPhase,nullptr,upArgs,ignored))
                    Log("[PICKUP] busy gate: forced button release after %llums",busyFor);
            }
            if(busyFor<8000) { s.status="Waiting for current game interaction / tool"; PublishFarPickup(s); return; }
            if(now>=busyFailOpenUntil) {
                busyFailOpenUntil=now+1000;
                busyBypassUntil=now+2000;
                Log("[PICKUP] busy gate stuck %llums; ignoring it to resume collection",busyFor);
            }
        } else busySince=0;
        RangeWorkBudget dispatchBudget;
        unsigned interval=collection.Settings().intervalMs;
        const unsigned limit=RangeDispatchLimit(interval);
        Ptr net{}; unsigned sent=0;
        for(unsigned checked=0;checked<32&&sent<limit&&!farRun.targets.empty();++checked) {
            if(checked&&dispatchBudget.Spent(2.0)) break;
            now=GetTickCount64();
            if(!farPickupEnabled||menuVisible||!CollectForeground()||autoReelEnabled||(GetAsyncKeyState(VK_LBUTTON)&0x8000)||now<rangeNextAction) break;
            origin=CollectPosition(player); if(!ValidPosition(origin)) break;
            auto best=farRun.targets.end();
            auto priority=[&](const CollectCandidate& t) {
                if(autoCollectTools&&(IsCreatureCollection(t.kind)||t.kind==CollectKind::Water))
                    return (t.kind==assistHeld)==(assistToolBatch<8)?1u:3u;
                return RangePickupPriority(t.kind,t.drop);
            };
            for(auto it=farRun.targets.begin();it!=farRun.targets.end();++it) {
                auto& t=it->second;
                if(t.kind==CollectKind::Tree&&!rangeAxePipeline.Ready(now)) continue;
                if(autoCollectTools&&CollectionToolSwitch::Switchable(t.kind)&&
                   ((assistSwitch.Pending()!=CollectKind::None&&assistSwitch.Pending()!=t.kind)||
                    (t.kind!=assistHeld&&assistSwitch.Cooling(t.kind,now)))) continue;
                // Axe attacks do not produce ShakeTreeCall replies. A scan in
                // progress must not starve tool targets in a large scene.
                t.distance=EspDistance(t.position,origin);
                auto rank=[&](const CollectCandidate& item) {
                    bool focused=farRun.axeFocus&&now<farRun.axeFocusUntil;
                    // Finish arrival before any other movement; between hits,
                    // clear nearby drops without touring distant drop piles.
                    bool plantFocused=farRun.plantFocus&&farRun.targets.find(farRun.plantFocus)!=farRun.targets.end();
                    bool dropFirst=item.drop&&!plantFocused&&(!focused||(!farRun.axeSettleUntil&&item.distance<=3.f));
                    bool focus=(item.kind==CollectKind::Water||item.kind==CollectKind::Flower)&&EspGuid(item.entity)==farRun.plantFocus&&EspSerial(item.entity)==farRun.plantSerial;
                    return RangeQueueRank{dropFirst,focus||(item.kind==CollectKind::Tree&&EspGuid(item.entity)==farRun.axeFocus&&
                        EspSerial(item.entity)==farRun.axeFocusSerial&&now<farRun.axeFocusUntil),
                        rangeCooldown.Attempted(EspGuid(item.entity),EspSerial(item.entity)),priority(item),item.distance};
                };
                if(best==farRun.targets.end()||RangeWorkBefore(rank(t),rank(best->second))) best=it;
            }
            if(best==farRun.targets.end()) break;
            auto target=best->second; auto guid=EspGuid(target.entity);
            if(farRun.pending.size()>=128) {
                // Drop the oldest observation instead of stalling the whole queue.
                ++s.unconfirmed; farRun.pending.erase(farRun.pending.begin());
            }
            farRun.targets.erase(best); ++s.processed;
            if(SkipAutoDropPickup(guid)) { ++s.skipped; continue; }
            if(!rangeCooldown.Ready(guid,EspSerial(target.entity),now,target.distance)) { ++s.skipped; continue; }
            auto resource=CollectInspect(target.entity);
            InspectRangeCreature(target.entity,resource,farPickupMask.load(),s);
            if(target.kind==CollectKind::Flower) FarFlowerState(target.entity,resource.facts);
            InspectWaterFlower(target.entity,resource.facts,farPickupMask.load());
            auto kind=FarPickupKind(resource.facts,resource.slots,farPickupMask.load());
            // Keep the planned kind when the matching tool is not held yet: the
            // auto tool switch below is what equip it. Returning None here dropped
            // every creature target before that switch could ever run.
            if(autoCollectTools&&assistApi.tools&&IsCreatureCollection(target.kind)) {
                auto candidate=CreatureToolCandidate(resource.facts,farPickupMask.load());
                kind=candidate==CollectKind::None?target.kind:candidate;
            }
            Vec3 position{}; if(resource.facts.valid) position=CollectPosition(target.entity);
            float distance=EspDistance(position,origin);
            if(kind==CollectKind::None||kind!=target.kind||!ValidPosition(position)||!FarPickupInRange(distance,farPickupRadius.load())||
                !rangeCooldown.Ready(guid,EspSerial(target.entity),now,distance)) {
                static ULONGLONG nextSkipLog{};
                if(now>=nextSkipLog) {
                    nextSkipLog=now+2000;
                    Log("[PICKUP] skip target kind=%u planned=%u none=%d mismatch=%d pos=%d range=%d cooldown=%d dist=%.1f radius=%.1f",
                        unsigned(kind),unsigned(target.kind),kind==CollectKind::None?1:0,kind!=target.kind?1:0,
                        ValidPosition(position)?0:1,FarPickupInRange(distance,farPickupRadius.load())?1:0,
                        rangeCooldown.Ready(guid,EspSerial(target.entity),now,distance)?1:0,distance,farPickupRadius.load());
                }
                ++s.skipped; continue;
            }
            if(CollectBusy(player)&&now>=busyBypassUntil) { farRun.targets[guid]=target; break; }
            if(autoCollectTools&&assistApi.tools&&CollectionToolSwitch::Switchable(kind)) {
                if(!EnsureAssistTool(player,kind,now)) {
                    farRun.targets[guid]=target; ++s.creatureBlocked;
                    if(assistSwitch.Pending()!=CollectKind::None) break;
                    continue;
                }
                // Planning may include a creature without the held-tool slot.
                // Only a fresh, catchable post-equip result can authorize capture.
                resource=CollectInspect(target.entity);
                InspectRangeCreature(target.entity,resource,farPickupMask.load(),s);
                InspectWaterFlower(target.entity,resource.facts,farPickupMask.load());
                if(FarPickupKind(resource.facts,resource.slots,farPickupMask.load())!=kind) {
                    ++s.skipped; rangeCooldown.Reserve(guid,EspSerial(target.entity),now,500,distance,false); continue;
                }
            }
            CreatureToolIdentity creatureTool;
            uint64_t waterItem{};
            if(kind==CollectKind::Water) {
                CollectKind held{}; uint64_t make{}; Ptr args[]={player.data()};
                if(!waterApi.actionReady||CollectBusy(player)||!AssistControlsAllowed()||
                    !ReadAssistHeld(player,held,make)||held!=CollectKind::Water||!make||
                    !TryInvokeValue(waterApi.heldItem,nullptr,args,waterItem)||!waterItem) {
                    rangeCooldown.Reserve(guid,EspSerial(target.entity),now,3000,distance,false);
                    s.status="Watering: hold a watering can or enable automatic tools / 请手持浇水壶或开启自动切换工具";
                    continue;
                }
                auto prepared=PreparePlantPosition(player,target,now);
                if(prepared==AxePositionResult::Waiting) { farRun.targets[guid]=target; break; }
                if(prepared==AxePositionResult::Rejected) {
                    farRun.plantFocus=0; farRun.plantSettleUntil=0;
                    rangeCooldown.Reserve(guid,EspSerial(target.entity),now,5000,distance,false);
                    s.status="No usable watering position / 未找到可用浇水位置"; continue;
                }
                distance=target.distance;
            }
            if(kind==CollectKind::Flower) {
                auto prepared=PreparePlantPosition(player,target,now);
                if(prepared==AxePositionResult::Waiting) { farRun.targets[guid]=target; break; }
                if(prepared==AxePositionResult::Rejected) {
                    farRun.plantFocus=0; farRun.plantSettleUntil=0;
                    rangeCooldown.Reserve(guid,EspSerial(target.entity),now,5000,distance,false);
                    s.status="No usable flower picking position / 未找到可用采花位置"; continue;
                }
                distance=target.distance;
            }
            if(kind==CollectKind::Tree) {
                CollectKind held{}; uint64_t make{};
                Ptr attack=resource.facts.canMine?collectApi.attackMine:collectApi.attackTree;
                bool available=attack&&axeReplies[resource.facts.canMine?1:0].ready;
                if(!available||!ReadAssistHeld(player,held,make)||held!=CollectKind::Tree||!make) {
                    rangeCooldown.Reserve(guid,EspSerial(target.entity),now,500,distance,false);
                    s.status=available?"Axe collection: hold an axe or enable automatic tools":"Axe helpers / response observer unavailable; see log";
                    continue;
                }
                auto prepared=PrepareAxePosition(player,target,resource.facts.canMine,now);
                if(prepared==AxePositionResult::Waiting) { farRun.targets[guid]=target; break; }
                if(prepared==AxePositionResult::Rejected) {
                    rangeCooldown.Reserve(guid,EspSerial(target.entity),now,3000,distance,false);
                    farRun.axeFocus=0; farRun.axeSettleUntil=0;
                    s.status="No usable axe position; trying another target";
                    continue;
                }
                distance=target.distance;
            }
            if(IsCreatureCollection(kind)&&!ReadCreatureTool(player,kind,creatureTool)) {
                if(kind==CollectKind::Beach) ++s.beachToolBlocked;
                ++s.creatureBlocked; rangeCooldown.Reserve(guid,EspSerial(target.entity),now,500,distance,false);
                s.status="Creature skipped: hold matching pliers / net / idle fishing rod"; continue;
            }
            if(!net) TryInvokeObject(collectApi.netInstance,nullptr,nullptr,net);
            bool blocked{};
            if(!net||!TryInvokeValue(collectApi.netPreCheck,net,nullptr,blocked)||blocked) {
                farRun.targets[guid]=target; farRun.nextNetwork=now+500; s.status="Game network precheck blocked collection"; break;
            }
            if(!farPickupEnabled||menuVisible||autoReelEnabled||!CollectForeground()||
                !(farPickupMask.load()&(1u<<unsigned(kind)))) break;
            if(IsCreatureCollection(kind)) {
                CreatureToolIdentity current;
                if(CollectBusy(player)||!ReadCreatureTool(player,kind,current)||!creatureTool.Same(current)) {
                    if(kind==CollectKind::Beach) ++s.beachToolBlocked;
                    ++s.creatureBlocked; rangeCooldown.Reserve(guid,EspSerial(target.entity),now,500,distance,false); continue;
                }
            }
            bool looseDrop=resource.facts.drop||resource.facts.fruit;
            bool dropInteraction=kind==CollectKind::Material&&looseDrop&&CanUseDropInteraction(player,target.entity);
            std::string dropName;
            if(looseDrop&&espApi.displayName) {
                Ptr args[]={target.entity.data()},text{};
                if(TryInvokeObject(espApi.displayName,nullptr,args,text)) dropName=EspString(text);
            }
            // Readiness/name queries may run game code. Recheck before entering
            // the interaction and never overlap button sequences.
            if(!farPickupEnabled||menuVisible||autoReelEnabled||!CollectForeground()||
                (GetAsyncKeyState(VK_LBUTTON)&0x8000)||collectPress.Active()||
                !(farPickupMask.load()&(1u<<unsigned(kind)))) break;
            WaterBatch waterBatch;
            std::vector<FarPickupWatch> waterWatches;
            if(kind==CollectKind::Flower) {
                auto fresh=resource.facts; FarFlowerState(target.entity,fresh);
                if(!fresh.flowerStateKnown||fresh.flowerHarvested||
                    !PlantInReach(EspDistance(CollectPosition(player),CollectPosition(target.entity)))||
                    (farRun.plantFocus==guid&&farRun.plantInputEpoch!=collectionManualInputEpoch.load())) continue;
            }
            if(kind==CollectKind::Water) {
                CollectKind held{}; uint64_t make{},item{}; Ptr args[]={player.data()};
                if(CollectBusy(player)||!AssistControlsAllowed()||!ReadAssistHeld(player,held,make)||held!=CollectKind::Water||
                    !TryInvokeValue(waterApi.heldItem,nullptr,args,item)||item!=waterItem||!ReadFlowerWater(target.entity).CanWater()) continue;
                float currentDistance=EspDistance(CollectPosition(player),CollectPosition(target.entity));
                if(!waterBatch.Add(guid,ReadFlowerWater(target.entity),currentDistance,true)) continue;
                waterWatches.push_back({target.entity,resource.config,now,CollectKind::Water});
                AddNearbyWaterTargets(player,waterBatch,waterWatches,now);
                if(!farPickupEnabled||!(farPickupMask.load()&FarWaterMask)||!AssistControlsAllowed()) break;
            }
            // Far loose drops are frequently rejected by the server's pickup range.
            // Teleport the local player beside the drop and collect it in the SAME
            // tick: one camera jump per drop instead of a repeated jump/pick loop.
            if(looseDrop&&teleport&&distance>3.f&&ValidPosition(position)) {
                static std::unordered_map<uint64_t,ULONGLONG> dropTeleportedAt;
                auto seen=dropTeleportedAt.find(guid);
                const bool retry=seen==dropTeleportedAt.end()||now<seen->second||now-seen->second>5000;
                if(retry) {
                    Vec3 destination=position; destination.x+=0.8f;
                    bool optionA=false,optionB=false;
                    alignas(16) std::array<unsigned char,120> placement{};
                    Ptr tpArgs[]={player.data(),&destination,&optionA,&optionB,placement.data()};
                    bool accepted{};
                    if(TryInvokeValue(teleport,nullptr,tpArgs,accepted)) {
                        dropTeleportedAt[guid]=now;
                        if(dropTeleportedAt.size()>512) dropTeleportedAt.clear();
                        if(!accepted) {
                            s.status="Drop placement rejected; retrying later";
                            rangeCooldown.Reserve(guid,EspSerial(target.entity),now,1500,distance,false);
                            continue;
                        }
                        s.status="Teleported to drop; collecting now";
                    }
                }
            }
            // Reserve before every call; even throwing calls cannot be replayed in a burst.
            interval=collection.Settings().intervalMs;
            if(kind==CollectKind::Tree&&!rangeAxePipeline.Begin({EspGuid(player),guid,EspSerial(player),EspSerial(target.entity),resource.facts.canMine},now)) break;
            if(kind==CollectKind::Tree) farRun.axeInputEpoch=collectionManualInputEpoch.load();
            rangeNextAction=now+(kind==CollectKind::Tree?AxeActionInterval(interval):kind==CollectKind::Water?std::max(750u,interval):interval);
            rangeCooldown.Reserve(guid,EspSerial(target.entity),now,kind==CollectKind::Water?30000:2000,distance,kind!=CollectKind::Tree&&kind!=CollectKind::Water);
            auto pending=std::find_if(farRun.pending.begin(),farRun.pending.end(),[&](const auto& w){return EspGuid(w.entity)==guid&&EspSerial(w.entity)==EspSerial(target.entity);});
            if(pending!=farRun.pending.end()) { ++s.unconfirmed; farRun.pending.erase(pending); }
            uint64_t picker=EspGuid(player); bool npc=false;
            bool called=true;
            if(dropInteraction) {
                // Use the game's normal pickup ability, including group handling
                // and response callbacks, rather than a naked network request.
                collectScene=farRun.scene; collectPlayer=farRun.player; collectSerial=farRun.serial;
                collectPressTarget=target.entity; collectPressTag=collectApi.actions[4];
                collectPress.Begin(now); bool option=false; Ptr ignored{};
                Ptr args[]={player.data(),target.entity.data(),&collectPressTag,nullptr,&option};
                called=TryInvokeObject(collectApi.buttonPress,nullptr,args,ignored);
                if(!called) { ++s.readErrors; s.status="Drop interaction failed; release scheduled"; break; }
                ++s.dropInteractionCalls; ++s.dropCalls;
            } else if(kind==CollectKind::Water) {
                // Reserve every member before invoking once; exceptions or partial
                // success must not immediately replay the rest of this batch.
                for(const auto& watch:waterWatches) {
                    auto waterGuid=EspGuid(watch.entity);
                    rangeCooldown.Reserve(waterGuid,EspSerial(watch.entity),now,30000,0,false);
                    if(waterGuid!=guid) { farRun.targets.erase(waterGuid); ++s.processed; }
                }
                called=NativeWaterFlowers(player,waterBatch,waterItem);
                farRun.plantFocus=0; farRun.plantSettleUntil=0;
                // Observe all members even if invocation reports an exception:
                // the request might already have reached the native sender.
                farRun.pending.insert(farRun.pending.end(),waterWatches.begin(),waterWatches.end());
                Log("[WATER] batch count=%zu anchor=%llu heldItem=%llu call=%d; observing each target",waterBatch.targets.size(),guid,waterItem,int(called));
            } else if(IsCreatureCollection(kind)) {
                Ptr ignored{};
                if(kind==CollectKind::Insect) {
                    Ptr args[]={player.data(),target.entity.data()};
                    called=TryInvokeObject(creatureApi.catchNet,nullptr,args,ignored);
                    if(called) ++s.insectCalls;
                } else if(kind==CollectKind::Beach) {
                    // The actual pliers utility owns its request and success callback.
                    Ptr args[]={player.data(),target.entity.data()};
                    called=TryInvokeObject(creatureApi.catchBeach,nullptr,args,ignored);
                    if(called) ++s.beachCalls;
                } else {
                    // RealGetFish itself needs an active fishing task. Copy only
                    // its verified request payload; do not change rod/fish state.
                    auto capture=MakeRangeFishArgs(picker,guid,creatureTool.make);
                    Ptr args[]={net,&capture.picker,&capture.toolMake,&capture.target,&capture.operation,&capture.index,
                        &capture.enabled,&capture.npc,nullptr};
                    called=TryInvokeObject(creatureApi.attackRequest,nullptr,args,ignored);
                    if(called) ++s.fishCalls;
                }
                if(!called) {
                    creatureApi.ready=false; ++s.readErrors;
                    Log("[CREATURE] Managed dispatch failure; creature collection disabled for this session"); break;
                }
            } else DispatchFarCollection(kind,[&] {
                Ptr args[]={net,&picker,&npc,&guid,nullptr},ignored{};
                called=TryInvokeObject(collectApi.pickupRequest,nullptr,args,ignored);
                if(called&&looseDrop) ++s.dropCalls;
            },[&] {
                auto flower=MakeFlowerPickArgs(picker,guid);
                Ptr args[]={net,&flower.picker,&flower.tool,&flower.target,&flower.operation,&flower.index,&flower.enabled,&flower.npc,nullptr};
                Ptr ignored{}; called=TryInvokeObject(collectApi.flowerRequest,nullptr,args,ignored); if(called) ++s.flowerCalls;
            },[&] {
                // The game's Axe helpers create their own request and response
                // callback. SimulateButtonPress depends on nearby interaction
                // context and cannot implement an area axe attack.
                Ptr args[]={player.data(),target.entity.data()},ignored{};
                called=TryInvokeObject(resource.facts.canMine?collectApi.attackMine:collectApi.attackTree,nullptr,args,ignored);
                if(called) { if(resource.facts.canMine) ++s.mineCalls; else ++s.chopCalls; }
                farRun.refreshDrops=now+150;
            },[&] {
                // Crops and dew use the game's own interaction (harvest / pick_dew).
                // Farming.CallHarvestToTarget is intentionally unused: its managed
                // response callback cannot be supplied safely from native code.
                Ptr ignored{};
                unsigned idx=kind==CollectKind::Crop?((resource.slots&(1u<<1))?1u:2u):3u;
                collectScene=farRun.scene; collectPlayer=farRun.player; collectSerial=farRun.serial;
                collectPressTarget=target.entity; collectPressTag=collectApi.actions[idx];
                collectPress.Begin(now); bool option=false;
                Ptr args[]={player.data(),target.entity.data(),&collectPressTag,nullptr,&option};
                called=TryInvokeObject(collectApi.buttonPress,nullptr,args,ignored);
            });
            if(!called) {
                ++s.readErrors; s.status="Managed action failed; cooldown retained, no immediate replay";
                break;
            }
            ++sent; ++s.calls;
            // Mine nodes survive several successful hits. Only their actual
            // response can complete an axe attempt; disappearance is not required.
            if(kind!=CollectKind::Tree&&kind!=CollectKind::Water) farRun.pending.push_back({target.entity,resource.config,now,kind});
            if(kind==CollectKind::Flower) { farRun.plantFocus=0; farRun.plantSettleUntil=0; }
            if(IsCreatureCollection(kind)||kind==CollectKind::Water) ++assistToolBatch;
            Log("[PICKUP] %s from=%llu target=%llu serial=%u config=%u distance=%.2f drop=%d slots=0x%X; result UNCONFIRMED",
                dropInteraction?"DROP_INTERACTION_CALL":kind==CollectKind::Beach?"BEACH_CATCH_CALL":kind==CollectKind::Fish?"FISH_RANGE_CALL":kind==CollectKind::Insect?"INSECT_CATCH_CALL":
                kind==CollectKind::Tree?(resource.facts.canMine?"AXE_MINE_CALL":"AXE_TREE_CALL"):kind==CollectKind::Flower?"FLOWER_CALL":resource.facts.drop?"DROP_CALL":"CALL",
                picker,guid,EspSerial(target.entity),resource.config,distance,resource.facts.drop,resource.slots);
            if(looseDrop) Log("[DROP-DIAG] target=%llu config=%u name=%s route=%s distance=%.2f looseFruit=%d farmingBlacklist=%d; inventory UNVERIFIED",
                guid,resource.config,dropName.c_str(),dropInteraction?"game-interaction":"direct-request",distance,resource.facts.fruit,resource.facts.farmingBlacklist);
            if(IsCreatureCollection(kind)) Log("[CREATURE] held=%llu serial=%u make=%llu route=%s; inventory UNVERIFIED",
                creatureTool.entity,creatureTool.serial,creatureTool.make,kind==CollectKind::Beach?"SeaHunting":kind==CollectKind::Fish?"idle-rod-request":"InsectNet");
            if(kind==CollectKind::Tree||kind==CollectKind::Water||kind==CollectKind::Flower||dropInteraction) break;
        }
        // Stall diagnosis: nothing sent although targets are queued.
        static ULONGLONG nextStallLog{};
        if(!sent&&now>=nextStallLog) {
            nextStallLog=now+2500;
            Log("[PICKUP] no dispatch: targets=%zu calls=%u skipped=%u creatureBlocked=%u beachToolBlocked=%u status=%s",
                farRun.targets.size(),s.calls,s.skipped,s.creatureBlocked,s.beachToolBlocked,s.status.c_str());
        }
        PublishFarPickup(s);
    } catch(const std::exception& ex) {
        s.error=ex.what(); Log("[PICKUP] Exception: %s; recovering",ex.what());
        RecordCollectFault(now);
        s.status="Recovering from collection exception..."; PublishFarPickup(s);
    }
}

