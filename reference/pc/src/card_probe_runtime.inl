// Only current-step payloads update hands; queued tasks remain diagnostic.
CardTracker cardTracker;
CardDecoder cardDecoder;
unsigned cardTrackerEpoch{};
std::vector<int> cardSafeActions;
int cardPhaseDealing{},cardPhasePlaying{};
struct CardProbeBindings {
    Ptr syncClass{},eventClass{},localUid{},table{},round{},selfCards{},events{},affected{},added{},played{},actor{},delta{};
    Ptr tasks{},step{},stepClass{},payload{},stepIndex{},stepCount{},stepType{};
    Ptr syncActor{},syncAffected{},syncDelta{},syncPlayed{},syncAction{},eventAction{},top{},drawPile{},briefs{},briefClass{},briefUid{},briefCount{};
    Ptr address{};
    Ptr turn{};
    Ptr phase{};
    void (*original)(Ptr,Ptr,Ptr){};
} cardProbeApi;
bool CardProbeList(Ptr list,const char* element,int& count,Ptr& item) {
    if(!list) { count=0; item=nullptr; return true; }
    auto cls=api.objectClass(list);
    auto size=metadata::Property(api,cls,"Count","System.Int32");
    item=metadata::Property(api,cls,"Item",element,{"System.Int32"});
    return size&&item&&TryInvokeValue(size,list,nullptr,count)&&count>=0&&count<=256;
}
const char* CardProbeRelation(uint32_t uid,uint32_t local) { return !uid?"none":uid==local?"self":"other"; }
bool ReadCardProbeEvent(Ptr event,uint32_t local,const char* source,int index,CardEvent* captured=nullptr) {
    if(!event) { Log("[CARD-PROBE] source=%s index=%d payload=null",source,index); return true; }
    Ptr added{}; uint32_t affected{},played{},actor{},delta{}; int action{};
    if(api.objectClass(event)!=cardProbeApi.eventClass||
        !TryInvokeValue(cardProbeApi.affected,event,nullptr,affected)||
        !TryInvokeValue(cardProbeApi.played,event,nullptr,played)||
        !TryInvokeValue(cardProbeApi.actor,event,nullptr,actor)||
        !TryInvokeValue(cardProbeApi.delta,event,nullptr,delta)||
        !TryInvokeValue(cardProbeApi.eventAction,event,nullptr,action)||
        !TryInvokeObject(cardProbeApi.added,event,nullptr,added)) return false;
    int count{}; Ptr item{};
    if(!CardProbeList(added,"System.UInt32",count,item)) return false;
    std::string ids; unsigned nonzero{}; std::vector<uint32_t> received;
    for(int j=0;j<count;++j) {
        uint32_t id{}; Ptr arg[]={&j};
        if(!TryInvokeValue(item,added,arg,id)) return false;
        if(j) ids+=','; ids+=std::to_string(id); nonzero+=id!=0;
        received.push_back(id);
    }
    if(affected&&affected!=local&&nonzero) ++cardProbeOtherEvents;
    Log("[CARD-PROBE] source=%s index=%d action=%d actor=%s affected=%s drawDelta=%u addedCount=%d addedIds=[%s] playedId=%u",
        source,index,action,CardProbeRelation(actor,local),CardProbeRelation(affected,local),delta,count,ids.c_str(),played);
    if(captured) *captured={actor,affected,played,uint32_t(index),action,
        !delta&&std::find(cardSafeActions.begin(),cardSafeActions.end(),action)==cardSafeActions.end(),std::move(received)};
    return true;
}
bool ReadCardProbe(Ptr sync) {
    if(!sync||api.objectClass(sync)!=cardProbeApi.syncClass) return false;
    CardSample sample; sample.time=GetTickCount64(); int phase{};
    uint32_t local{},round{}; uint64_t tableGuid{}; Ptr own{},events{},tasks{},step{},briefs{};
    if(!TryInvokeValue(cardProbeApi.localUid,nullptr,nullptr,local)||!local||
        !TryInvokeValue(cardProbeApi.table,sync,nullptr,tableGuid)||
        !TryInvokeValue(cardProbeApi.round,sync,nullptr,round)||
        !TryInvokeValue(cardProbeApi.turn,sync,nullptr,sample.turn)||
        !TryInvokeValue(cardProbeApi.phase,sync,nullptr,phase)||
        !TryInvokeObject(cardProbeApi.selfCards,sync,nullptr,own)||
        !TryInvokeObject(cardProbeApi.events,sync,nullptr,events)||
        !TryInvokeObject(cardProbeApi.tasks,sync,nullptr,tasks)||
        !TryInvokeObject(cardProbeApi.step,sync,nullptr,step)||
        !TryInvokeObject(cardProbeApi.briefs,sync,nullptr,briefs)) return false;
    int ownCount{},eventCount{},taskCount{},briefCount{}; Ptr ownItem{},eventItem{},taskItem{},briefItem{};
    if(!CardProbeList(own,"System.UInt32",ownCount,ownItem)||
        !CardProbeList(events,"Proto.TutuCardPlayEvent",eventCount,eventItem)||
        !CardProbeList(tasks,"Proto.TutuCardPlayEvent",taskCount,taskItem)||
        !CardProbeList(briefs,"Proto.TutuCardHandBriefInfo",briefCount,briefItem)) return false;
    uint32_t actor{},affected{},delta{},played{},top{},pile{}; int action{};
    if(!TryInvokeValue(cardProbeApi.syncActor,sync,nullptr,actor)||
        !TryInvokeValue(cardProbeApi.syncAffected,sync,nullptr,affected)||
        !TryInvokeValue(cardProbeApi.syncDelta,sync,nullptr,delta)||
        !TryInvokeValue(cardProbeApi.syncPlayed,sync,nullptr,played)||
        !TryInvokeValue(cardProbeApi.syncAction,sync,nullptr,action)||
        !TryInvokeValue(cardProbeApi.top,sync,nullptr,top)||
        !TryInvokeValue(cardProbeApi.drawPile,sync,nullptr,pile)) return false;
    Log("[CARD-PROBE] v2 sample=%u table=%llu round=%u selfCards=%d events=%d tasks=%d briefs=%d stepPresent=%d",
        cardProbeSamples.load()+1,tableGuid,round,ownCount,eventCount,taskCount,briefCount,step!=nullptr);
    Log("[CARD-PROBE] source=sync action=%d actor=%s affected=%s drawDelta=%u playedId=%u topId=%u drawPile=%u",
        action,CardProbeRelation(actor,local),CardProbeRelation(affected,local),delta,played,top,pile);
    for(int i=0;i<eventCount;++i) {
        Ptr event{},args[]={&i};
        if(!TryInvokeObject(eventItem,events,args,event)||!ReadCardProbeEvent(event,local,"events",i)) return false;
    }
    for(int i=0;i<taskCount;++i) {
        Ptr event{},args[]={&i};
        if(!TryInvokeObject(taskItem,tasks,args,event)||!ReadCardProbeEvent(event,local,"tasks",i)) return false;
    }
    if(step) {
        uint32_t index{},count{}; int type{}; Ptr payload{};
        if(api.objectClass(step)!=cardProbeApi.stepClass||
            !TryInvokeValue(cardProbeApi.stepIndex,step,nullptr,index)||
            !TryInvokeValue(cardProbeApi.stepCount,step,nullptr,count)||
            !TryInvokeValue(cardProbeApi.stepType,step,nullptr,type)||
            !TryInvokeObject(cardProbeApi.payload,step,nullptr,payload)) return false;
        Log("[CARD-PROBE] source=step index=%u count=%u type=%d",index,count,type);
        CardEvent captured;
        if(!ReadCardProbeEvent(payload,local,"step",int(index),&captured)) return false;
        if(payload) sample.events.push_back(std::move(captured));
    }
    for(int i=0;i<briefCount;++i) {
        Ptr brief{},args[]={&i}; uint32_t uid{},count{};
        if(!TryInvokeObject(briefItem,briefs,args,brief)||!brief||api.objectClass(brief)!=cardProbeApi.briefClass||
            !TryInvokeValue(cardProbeApi.briefUid,brief,nullptr,uid)||
            !TryInvokeValue(cardProbeApi.briefCount,brief,nullptr,count)) return false;
        Log("[CARD-PROBE] source=hand-brief index=%d owner=%s count=%u",i,CardProbeRelation(uid,local),count);
        if(count>256) return false;
        sample.hands.push_back({uid,count,{}});
    }
    sample.table=tableGuid; sample.local=local; sample.round=round;
    sample.active=phase==cardPhaseDealing||phase==cardPhasePlaying;
    if(cardTrackerEpoch!=cardEspEpoch.load()) { cardTracker={}; cardTrackerEpoch=cardEspEpoch.load(); }
    cardTracker.Apply(sample);
    CardEspSnapshot view; view.time=cardTracker.time;
    unsigned number{};
    for(auto& hand:cardTracker.hands) {
        CardEspRow row; row.number=++number; row.uid=hand.uid; row.total=hand.total; row.unknown=hand.total-unsigned(hand.known.size());
        for(auto id:hand.known) row.cards.push_back(cardDecoder.Decode(id));
        view.rows.push_back(std::move(row));
    }
    WriteCardEsp(std::move(view));
    ++cardProbeSamples; return true;
}
void ClearCardEspView() { WriteCardEsp({}); }
void GuardCardProbe(Ptr sync) {
    __try {
        if(!ReadCardProbe(sync)) { cardProbeState=2; ClearCardEspView(); Log("[CARD-PROBE] Read failed; probe stopped"); }
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        cardProbeState=2; ClearCardEspView(); Log("[CARD-PROBE] Native read fault; probe stopped");
    }
}
void CardProbeHook(Ptr self,Ptr sync,Ptr method) {
    // Snapshot before the game can recycle event contents. Never retain managed pointers.
    if(cardProbeEnabled&&cardProbeState==1) GuardCardProbe(sync);
    cardProbeApi.original(self,sync,method);
}
bool InitCardProbe() {
    auto common=FindImage("Assembly-Common.dll");
    auto data=metadata::Class(api,autoDropImage,"miHoYo.HYG.Entities","TuTuTabletopGameplayData");
    auto player=metadata::Class(api,autoDropImage,"","Player","GetLocalPlayerUid");
    auto method=metadata::Method(api,data,"ApplyFromPlaySync",false,"System.Void",{"Proto.TutuCardPlaySyncNotify"});
    cardProbeApi.localUid=metadata::Method(api,player,"GetLocalPlayerUid",true,"System.UInt32",{});
    cardProbeApi.syncClass=metadata::Class(api,common,"Proto","TutuCardPlaySyncNotify");
    cardProbeApi.eventClass=metadata::Class(api,common,"Proto","TutuCardPlayEvent");
    auto s=cardProbeApi.syncClass,e=cardProbeApi.eventClass;
    cardProbeApi.table=metadata::Property(api,s,"TableGuid","System.UInt64");
    cardProbeApi.round=metadata::Property(api,s,"Round","System.UInt32");
    cardProbeApi.turn=metadata::Property(api,s,"TurnRoundId","System.UInt32");
    cardProbeApi.phase=metadata::Property(api,s,"Phase","Proto.TabletopGameDeskPhase");
    cardProbeApi.selfCards=metadata::Property(api,s,"SelfHandCardList","Google.Protobuf.Collections.RepeatedField<System.UInt32>");
    cardProbeApi.events=metadata::Property(api,s,"EventList","Google.Protobuf.Collections.RepeatedField<Proto.TutuCardPlayEvent>");
    cardProbeApi.affected=metadata::Property(api,e,"AffectedUid","System.UInt32");
    cardProbeApi.played=metadata::Property(api,e,"PlayedCardId","System.UInt32");
    cardProbeApi.actor=metadata::Property(api,e,"OperatorUid","System.UInt32");
    cardProbeApi.delta=metadata::Property(api,e,"DeltaDrawCount","System.UInt32");
    cardProbeApi.added=metadata::Property(api,e,"AddedCardIdList","Google.Protobuf.Collections.RepeatedField<System.UInt32>");
    cardProbeApi.tasks=metadata::Property(api,s,"TurnTaskList","Google.Protobuf.Collections.RepeatedField<Proto.TutuCardPlayEvent>");
    cardProbeApi.step=metadata::Property(api,s,"CurrentStep","Proto.TutuCardTurnStepInfo");
    cardProbeApi.stepClass=metadata::Class(api,common,"Proto","TutuCardTurnStepInfo");
    auto step=cardProbeApi.stepClass;
    cardProbeApi.payload=metadata::Property(api,step,"Payload","Proto.TutuCardPlayEvent");
    cardProbeApi.stepIndex=metadata::Property(api,step,"StepIndex","System.UInt32");
    cardProbeApi.stepCount=metadata::Property(api,step,"StepCount","System.UInt32");
    cardProbeApi.stepType=metadata::Property(api,step,"StepType","Proto.TutuCardTurnStepType");
    cardProbeApi.syncActor=metadata::Property(api,s,"OperatorUid","System.UInt32");
    cardProbeApi.syncAffected=metadata::Property(api,s,"AffectedUid","System.UInt32");
    cardProbeApi.syncDelta=metadata::Property(api,s,"DeltaDrawCount","System.UInt32");
    cardProbeApi.syncPlayed=metadata::Property(api,s,"PlayedCardId","System.UInt32");
    cardProbeApi.syncAction=metadata::Property(api,s,"ActionKind","Proto.TutuCardPlayActionKind");
    cardProbeApi.eventAction=metadata::Property(api,e,"ActionKind","Proto.TutuCardPlayActionKind");
    cardProbeApi.top=metadata::Property(api,s,"TopCardId","System.UInt32");
    cardProbeApi.drawPile=metadata::Property(api,s,"DrawPileCount","System.UInt32");
    cardProbeApi.briefs=metadata::Property(api,s,"HandBriefList","Google.Protobuf.Collections.RepeatedField<Proto.TutuCardHandBriefInfo>");
    cardProbeApi.briefClass=metadata::Class(api,common,"Proto","TutuCardHandBriefInfo");
    cardProbeApi.briefUid=metadata::Property(api,cardProbeApi.briefClass,"Uid","System.UInt32");
    cardProbeApi.briefCount=metadata::Property(api,cardProbeApi.briefClass,"HandCardNum","System.UInt32");
    for(auto binding:{cardProbeApi.tasks,cardProbeApi.step,cardProbeApi.payload,cardProbeApi.stepIndex,
        cardProbeApi.stepCount,cardProbeApi.stepType,cardProbeApi.syncActor,cardProbeApi.syncAffected,
        cardProbeApi.syncDelta,cardProbeApi.syncPlayed,cardProbeApi.syncAction,cardProbeApi.eventAction,
        cardProbeApi.top,cardProbeApi.drawPile,cardProbeApi.briefs,cardProbeApi.briefUid,cardProbeApi.briefCount})
        if(!binding) { Log("[CARD-PROBE] v2 extended signature unavailable"); return false; }
    if(!method||!table.ready||!cardProbeApi.localUid||!cardProbeApi.table||!cardProbeApi.round||!cardProbeApi.turn||!cardProbeApi.phase||
        !cardProbeApi.selfCards||!cardProbeApi.events||!cardProbeApi.affected||!cardProbeApi.played||!cardProbeApi.added||
        !cardProbeApi.actor||!cardProbeApi.delta) return false;
    auto enumValues=[&](const char* name,std::map<std::string,int>& out) {
        Ptr cls=metadata::Class(api,common,"Proto",name),it{};
        if(!cls) return;
        std::string full="Proto."; full+=name;
        while(Ptr field=api.fields(cls,&it)) {
            auto label=api.fieldName(field); int value{};
            if(label&&DropEnum(cls,label,full.c_str(),value)) { out[label]=value; Log("[CARD-ESP] %s.%s=%d",name,label,value); }
        }
    };
    enumValues("TutuCardBitShift",cardDecoder.shifts);
    enumValues("TutuCardFaceKind",cardDecoder.faces);
    enumValues("TutuCardSuit",cardDecoder.suits);
    enumValues("TutuCardActionKind",cardDecoder.actions);
    enumValues("TutuCardWildKind",cardDecoder.wilds);
    std::map<std::string,int> actionValues,phaseValues;
    enumValues("TutuCardPlayActionKind",actionValues);
    enumValues("TabletopGameDeskPhase",phaseValues);
    for(auto name:{"None","PlayCard","DrawCard","TakeStackedDraw","SkipHit","GameStart","WildColorChoice","ColorChanged"}) {
        auto found=actionValues.find(name); if(found!=actionValues.end()) cardSafeActions.push_back(found->second);
    }
    if(!phaseValues.count("Dealing")||!phaseValues.count("Playing")) return false;
    cardPhaseDealing=phaseValues["Dealing"]; cardPhasePlaying=phaseValues["Playing"];
    Ptr address=FixedNativeMethod(method);
    MEMORY_BASIC_INFORMATION region{};
    if(!Executable(address)||!VirtualQuery(address,&region,sizeof(region))||region.AllocationBase!=GetModuleHandleW(L"GameAssembly.dll")) return false;
    if(MH_CreateHook(address,reinterpret_cast<Ptr>(CardProbeHook),reinterpret_cast<Ptr*>(&cardProbeApi.original))!=MH_OK) return false;
    if(MH_EnableHook(address)!=MH_OK) { MH_RemoveHook(address); return false; }
    cardProbeApi.address=address;
    Log("[CARD-PROBE] v3 Ready: known-hand ESP; missing cards remain unknown");
    return true;
}
void UpdateCardProbe(const Snapshot& s) {
    static uint64_t player{};
    if(!s.playerReady||!cardProbeEnabled||player!=s.playerGuid) {
        cardTracker={}; WriteCardEsp({}); player=s.playerGuid;
    }
    if(!s.playerReady) return;
    if(!cardProbeEnabled||cardProbeState!=0) return;
    cardProbeState=InitCardProbe()?1u:2u;
    if(cardProbeState==2) Log("[CARD-PROBE] Optional binding unavailable");
}
