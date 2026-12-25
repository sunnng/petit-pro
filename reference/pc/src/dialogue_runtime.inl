// Keyboard-only dialogue assistance. No presentation-list or graph hooks.
DialogueMode CurrentDialogueMode() {
    HWND window=gameWindow.load();
    return SelectDialogueMode(autoDialogueEnabled.load(),skipDialogueEnabled.load(),
        dialogueState==1,menuVisible.load(),window&&GetForegroundWindow()==window);
}
#include "dialogue_ui_runtime.inl"
bool InitDialogue() {
    if(!autoDropImage) return false;
    if(!PrepareDialogueMetadata(api,[](const char* name)->Ptr {
        return reinterpret_cast<Ptr>(table.find(name));
    },Executable)||!InitDialogueUi()) return false;
    Log("[DIALOGUE] v11 ready: keyboard-only repeat; Auto=500ms Skip=250ms; choices do not pause; no presentation hooks");
    return true;
}
bool GuardInitDialogue() {
    __try { return InitDialogue(); }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        Log("[DIALOGUE] Initialization native exception: 0x%08lX",GetExceptionCode()); return false;
    }
}
void UpdateDialogue() {
    if(!autoDialogueEnabled&&!skipDialogueEnabled) { dialogueSpace.Write({}); dialogueRepeater.Reset(); return; }
    if(dialogueState==0) {
        dialogueState=GuardInitDialogue()?1u:2u;
        if(dialogueState==2) Log("[DIALOGUE] Dialogue page bindings unavailable; keyboard assistance inactive");
    }
    if(dialogueState==1) GuardDialoguePoll(); else dialogueSpace.Write({});
}
