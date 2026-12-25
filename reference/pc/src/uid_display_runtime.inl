struct UidDisplayBindings {
    Ptr controllerClass{},textClass{},stringClass{},getText{},setText{},refresh{};
    size_t textOffset{};
    int (*stringLength)(Ptr){};
    const char16_t* (*stringChars)(Ptr){};
    Ptr (*newString)(const char16_t*,int){};
    void (*originalUpdate)(Ptr){};
    void (*originalDestroy)(Ptr){};
    bool ready{},faulted{};
} uidApi;
// Only native identity keys and restoration flags are retained, never managed
// references. Each access uses the controller passed by the original game call.
std::unordered_map<uintptr_t,UidDisplayRecord> uidRecords;
bool UidMainThread() {
    HWND w=gameWindow.load(); return w&&GetWindowThreadProcessId(w,nullptr)==GetCurrentThreadId();
}
bool ReadUidText(Ptr text,std::u16string& result) {
    result.clear(); Ptr value{};
    if(!TryInvokeObject(uidApi.getText,text,nullptr,value)) return false;
    if(!value) return true;
    if(api.objectClass(value)!=uidApi.stringClass) return false;
    int length=uidApi.stringLength(value);
    if(length<0||length>512) return false;
    const char16_t* chars=uidApi.stringChars(value);
    if(length&&!chars) return false;
    if(length) result.assign(chars,chars+length);
    return true;
}
void ApplyUidDisplay(Ptr controller) {
    if(!uidApi.ready||uidApi.faulted||!controller||!UidMainThread()) return;
    ThreadScope scope(InUidDisplay); if(!scope.entered) return;
    if(api.objectClass(controller)!=uidApi.controllerClass) return;
    auto settings=uidDisplay.Settings();
    auto key=reinterpret_cast<uintptr_t>(controller);
    auto found=uidRecords.find(key);
    if(!settings.enabled&&found==uidRecords.end()) return;
    auto s=uidDisplay.Status(); s.observed=GetTickCount64();
    Ptr text{}; memcpy(&text,static_cast<unsigned char*>(controller)+uidApi.textOffset,sizeof(text));
    if(!text||api.objectClass(text)!=uidApi.textClass) {
        s.applied=false; s.message="Waiting for the bottom-right UID text"; uidDisplay.Report(s); return;
    }
    if(found==uidRecords.end()) {
        if(uidRecords.size()>=64) { s.message="UID controller limit reached"; uidDisplay.Report(s); return; }
        found=uidRecords.emplace(key,UidDisplayRecord{}).first;
    }
    auto& record=found->second;
    if(s.observed<record.retryAt) return;
    std::u16string current;
    if(settings.enabled&&!ReadUidText(text,current)) {
        record.retryAt=s.observed+1000; s.applied=false; s.message="UID text read unavailable; retrying"; uidDisplay.Report(s); return;
    }
    auto result=DriveUidDisplay(record,s.observed,settings,current,
        [&](const std::u16string& desired) {
            Ptr value=uidApi.newString(desired.data(),static_cast<int>(desired.size()));
            if(!value||api.objectClass(value)!=uidApi.stringClass) return false;
            Ptr args[]={value},ignored{};
            if(!TryInvokeObject(uidApi.setText,text,args,ignored)) return false;
            std::u16string actual;
            return ReadUidText(text,actual)&&actual==desired;
        },[&] {
            // Restore using the current account/language, not an old captured UID.
            Ptr ignored{};
            return TryInvokeObject(uidApi.refresh,controller,nullptr,ignored);
        });
    if(result==UidDisplayResult::Applied) {
        ++s.writes; s.applied=true; s.message="Custom UID label applied";
        Log("[UID-DISPLAY] Label updated; writes=%u; UI text only",s.writes);
    } else if(result==UidDisplayResult::Restored) {
        ++s.restores; s.applied=false; s.message="Original UID refresh completed";
        Log("[UID-DISPLAY] Original RefreshUid completed; restores=%u",s.restores);
    } else if(result==UidDisplayResult::Failed) {
        s.applied=false; s.message="UID label operation failed; retrying in 1s";
    } else if(result==UidDisplayResult::Invalid) {
        s.applied=false; s.message="Enter 1-20 decimal digits";
    } else if(settings.enabled) {
        s.applied=current==DisplayUidText(settings.digits);
        s.message=s.applied?"Custom UID label matches":"Waiting for UID refresh";
    }
    if(!settings.enabled&&!record.restorePending) uidRecords.erase(found);
    uidDisplay.Report(s);
}
void GuardUidDisplay(Ptr controller) {
    __try { ApplyUidDisplay(controller); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||GetExceptionCode()==EXCEPTION_ILLEGAL_INSTRUCTION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        uidApi.faulted=true;
        Log("[UID-DISPLAY] Native text access fault; custom display stopped");
    }
}
void UidUpdateHook(Ptr controller) {
    uidApi.originalUpdate(controller);
    // Original game behavior always runs. Add-on work stays on the UI thread.
    GuardUidDisplay(controller);
    if(uidApi.faulted) {
        auto s=uidDisplay.Status();
        if(s.available) { s.available=false; s.applied=false; s.message="UID display fault; stopped. Original game refresh remains active"; uidDisplay.Report(s); }
    }
}
void UidDestroyHook(Ptr controller) {
    if(UidMainThread()) uidRecords.erase(reinterpret_cast<uintptr_t>(controller));
    uidApi.originalDestroy(controller);
}
void InitUidDisplay(Ptr game) {
    std::vector<Ptr> hooks; auto s=uidDisplay.Status();
    try {
        uidApi.controllerClass=FindClass(game,"miHoYo.HYG.UI","UIDOverlayController");
        uidApi.textClass=FindClass(game,"miHoYo.HYG.UI","TextEx");
        uidApi.stringClass=FindClass(FindImage("mscorlib.dll"),"System","String");
        uidApi.textOffset=InstanceField(uidApi.controllerClass,"_uidText","miHoYo.HYG.UI.TextEx",sizeof(Ptr));
        uidApi.getText=Property(uidApi.textClass,"text"); uidApi.setText=Property(uidApi.textClass,"text",true);
        EspSignature(uidApi.getText,false,"System.String",{});
        EspSignature(uidApi.setText,false,"System.Void",{"System.String"});
        uidApi.refresh=Method(uidApi.controllerClass,"RefreshUid","System.Void",{});
        Ptr update=Method(uidApi.controllerClass,"Update","System.Void",{}),destroy=Method(uidApi.controllerClass,"OnDestroy","System.Void",{});
        for(auto m:{uidApi.refresh,update,destroy}) EspSignature(m,false,"System.Void",{});
        Bind(uidApi.stringLength,"il2cpp_string_length"); Bind(uidApi.stringChars,"il2cpp_string_chars");
        Bind(uidApi.newString,"il2cpp_string_new_utf16");
        // Verify allocation/UTF-16 roundtrip before installing any UI hook.
        const char16_t probe[]=u"UID: 00123";
        Ptr value=uidApi.newString(probe,10);
        if(!value||api.objectClass(value)!=uidApi.stringClass||uidApi.stringLength(value)!=10)
            throw std::runtime_error("UID string API roundtrip failed");
        const char16_t* chars=uidApi.stringChars(value);
        if(!chars||memcmp(chars,probe,10*sizeof(char16_t))) throw std::runtime_error("UID UTF-16 readback mismatch");
        auto hook=[&](Ptr method,Ptr detour,Ptr* original) {
            Ptr address=ResolveNativeMethod(method); auto status=MH_CreateHook(address,detour,original);
            if(status!=MH_OK) throw std::runtime_error(MH_StatusToString(status)); hooks.push_back(address);
        };
        hook(update,reinterpret_cast<Ptr>(UidUpdateHook),reinterpret_cast<Ptr*>(&uidApi.originalUpdate));
        hook(destroy,reinterpret_cast<Ptr>(UidDestroyHook),reinterpret_cast<Ptr*>(&uidApi.originalDestroy));
        for(auto address:hooks) if(MH_EnableHook(address)!=MH_OK) throw std::runtime_error("UID hook enable failed");
        uidApi.ready=true; s.available=true; s.message="Ready; enable to replace the bottom-right label";
        Log("[UID-DISPLAY] Dynamic UIDOverlayController hooks ready; only _uidText is replaced");
    } catch(const std::exception& e) {
        uidApi.ready=false; s.available=false; s.message=e.what();
        for(auto address:hooks) { MH_DisableHook(address); MH_RemoveHook(address); }
        Log("[UID-DISPLAY] Unavailable: %s",e.what());
    }
    uidDisplay.Report(s);
}
