Ptr unstuckMethod{};
bool unstuckResolved{};
UnstuckAction unstuckAction;
void UpdateUnstuck(Snapshot& s,bool validEntity) {
    if(!unstuckResolved&&autoDropImage) {
        unstuckResolved=true;
        Ptr bridge=metadata::Class(api,autoDropImage,"miHoYo.HYG.LuaBridge","CsGameplayUtilitiesCommonUtil");
        unstuckMethod=metadata::Method(api,bridge,"UnstuckScene",true,"System.Boolean",{});
        Log("[UNSTUCK] Built-in scene recovery %s",unstuckMethod?"ready":"unavailable");
    }
    s.unstuckAvailable=unstuckMethod!=nullptr;
    s.unstuckReady=s.unstuckAvailable&&validEntity;
    s.unstuckNext=unstuckAction.next;
}
bool GuardInvokeUnstuck(bool& accepted) {
    __try { return TryInvokeValue(unstuckMethod,nullptr,nullptr,accepted); }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return false; }
}
void ExecuteUnstuck(Snapshot& s) {
    s.unstuckResult=unstuckAction.Run(s.heartbeat,[](bool& accepted) { return GuardInvokeUnstuck(accepted); });
    s.unstuckNext=unstuckAction.next;
    // A true return is acceptance, not proof that asynchronous recovery finished.
    Log("[UNSTUCK] Built-in recovery result=%u (1=requested,2=declined,3=call failed,4=debounced)",unsigned(s.unstuckResult));
}
