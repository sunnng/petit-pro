// Observe only the active dialogue page and text-input focus. Do not inspect
// dialogue wording, typing completion, choices, next rules or native timers.
struct DialogueUiBindings {
    Ptr writer{},transform{},goTransform{},gameObject{},parent{},name{},active{};
    Ptr managedType{},findWriters{},arrayLength{},arrayGet{},getParentComponent{};
    Ptr current{},selected{},legacyFocused{},tmpFocused{};
    size_t textOffset{};
    Ptr (*newString)(const char16_t*,int){};
    int (*stringLength)(Ptr){}; const char16_t* (*stringChars)(Ptr){};
} dialogueUi;
DialogueSpaceRepeater dialogueRepeater;
uint64_t dialoguePollNext{},dialoguePollLog{};

bool DialogueString(Ptr value,std::u16string& out) {
    out.clear(); if(!value) return true;
    if(!metadata::Same(api.className(api.objectClass(value)),"String")) return false;
    int n=dialogueUi.stringLength(value); if(n<0||n>8192) return false;
    auto chars=dialogueUi.stringChars(value); if(n&&!chars) return false;
    if(n) out.assign(chars,chars+n); return true;
}
Ptr DialogueType(const char16_t* name) {
    Ptr text=dialogueUi.newString(name,static_cast<int>(std::char_traits<char16_t>::length(name))),type{};
    if(!text) return nullptr;
    Ptr args[]={text}; return TryInvokeObject(dialogueUi.managedType,nullptr,args,type)?type:nullptr;
}
bool DialoguePageActive(Ptr component) {
    Ptr t{}; if(!component||!TryInvokeObject(dialogueUi.transform,component,nullptr,t)) return false;
    for(unsigned depth=0;t&&depth<24;++depth) {
        Ptr value{}; std::u16string name;
        if(!TryInvokeObject(dialogueUi.name,t,nullptr,value)||!DialogueString(value,name)) return false;
        if(DialoguePageName(name)) {
            Ptr go{}; bool active{};
            return TryInvokeObject(dialogueUi.gameObject,t,nullptr,go)&&go&&
                TryInvokeValue(dialogueUi.active,go,nullptr,active)&&active;
        }
        // Choices can hide the text/helper child while keeping the page open.
        if(!TryInvokeObject(dialogueUi.parent,t,nullptr,t)) return false;
    }
    return false;
}
bool DialogueTextInputFocused() {
    Ptr eventSystem{},selected{},t{};
    if(!TryInvokeObject(dialogueUi.current,nullptr,nullptr,eventSystem)||!eventSystem||
        !TryInvokeObject(dialogueUi.selected,eventSystem,nullptr,selected)) return true;
    if(!selected) return false;
    if(!TryInvokeObject(dialogueUi.goTransform,selected,nullptr,t)||!t) return true;
    for(auto name:{u"UnityEngine.UI.InputField, UnityEngine.UI",u"TMPro.TMP_InputField, Unity.TextMeshPro"}) {
        Ptr type=DialogueType(name),input{}; if(!type) return true;
        Ptr args[]={type};
        if(!TryInvokeObject(dialogueUi.getParentComponent,t,args,input)) return true;
        if(input) {
            bool focused{}; Ptr getter=name[0]==u'U'?dialogueUi.legacyFocused:dialogueUi.tmpFocused;
            if(!TryInvokeValue(getter,input,nullptr,focused)||focused) return true;
        }
    }
    return false;
}
bool ReadDialoguePage(bool& active,int& count) {
    active=false; count=0;
    Ptr type=DialogueType(u"miHoYo.HYG.UI.MonoTMPTypewriter, Assembly-CSharp"),writers{};
    bool includeInactive=true; Ptr args[]={type,&includeInactive};
    if(!type||!TryInvokeObject(dialogueUi.findWriters,nullptr,args,writers)||!writers||
        !TryInvokeValue(dialogueUi.arrayLength,writers,nullptr,count)||count<0||count>512) return false;
    for(int i=0;i<count;++i) {
        Ptr writer{},itemArgs[]={&i};
        if(!TryInvokeObject(dialogueUi.arrayGet,writers,itemArgs,writer)) return false;
        if(!writer||api.objectClass(writer)!=dialogueUi.writer) continue;
        Ptr text{}; memcpy(&text,static_cast<unsigned char*>(writer)+dialogueUi.textOffset,sizeof(Ptr));
        if(DialoguePageActive(text)||DialoguePageActive(writer)) { active=true; break; }
    }
    return true;
}
void PollDialogueUi() {
    auto now=GetTickCount64(); auto mode=CurrentDialogueMode();
    if(mode==DialogueMode::Off) { dialogueSpace.Write({}); dialogueRepeater.Reset(); return; }
    if(now<dialoguePollNext) return;
    dialoguePollNext=now+50;
    bool active{}; int count{};
    bool read=ReadDialoguePage(active,count);
    bool focused=active&&DialogueTextInputFocused();
    auto request=dialogueRepeater.Observe(now,read&&active&&!focused,CurrentDialogueMode(),collectionManualInputEpoch.load());
    dialogueSpace.Write(request);
    if(now>=dialoguePollLog) {
        dialoguePollLog=now+5000;
        Log("[DIALOGUE] v11 repeat: scan=%d writers=%d page=%d input-focus=%d pulse=%llu",int(read),count,int(active),int(focused),request.sequence);
    }
}
void GuardDialoguePoll() {
    __try { PollDialogueUi(); }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        dialogueSpace.Write({}); dialogueRepeater.Reset(); autoDialogueEnabled=false; skipDialogueEnabled=false; dialogueState=2;
        Log("[DIALOGUE] Page observation fault; keyboard repeat stopped");
    }
}
bool InitDialogueUi() {
    auto& b=dialogueUi;
    auto bind=[&](auto& target,const char* name) {
        target=reinterpret_cast<std::remove_reference_t<decltype(target)>>(table.find(name));
        return Executable(reinterpret_cast<Ptr>(target));
    };
    if(!bind(b.stringLength,DialogueUiNativeApis[0])||!bind(b.stringChars,DialogueUiNativeApis[1])||!bind(b.newString,DialogueUiNativeApis[2])) return false;
    Ptr core=FindImage("UnityEngine.CoreModule.dll"),ui=FindImage("UnityEngine.UI.dll"),system=FindImage("mscorlib.dll");
    auto cls=[&](Ptr image,const char* ns,const char* name){return metadata::Class(api,image,ns,name);};
    auto prop=[&](Ptr c,const char* name,const char* type,bool stat=false){return CookProperty(c,name,type,stat);};
    Ptr type=cls(system,"System","Type"),array=cls(system,"System","Array");
    b.managedType=metadata::Method(api,type,"GetType",true,"System.Type",{"System.String"});
    b.arrayLength=prop(array,"Length","System.Int32");
    b.arrayGet=metadata::Method(api,array,"GetValue",false,"System.Object",{"System.Int32"});
    b.writer=cls(autoDropImage,"miHoYo.HYG.UI","MonoTMPTypewriter");
    b.textOffset=metadata::InstanceOffset(api,b.writer,"_text","TMPro.TextMeshProUGUI",sizeof(Ptr));
    Ptr component=cls(core,"UnityEngine","Component"),go=cls(core,"UnityEngine","GameObject");
    Ptr transform=cls(core,"UnityEngine","Transform"),object=cls(core,"UnityEngine","Object");
    b.findWriters=metadata::Method(api,object,"FindObjectsOfType",true,"UnityEngine.Object[]",{"System.Type","System.Boolean"});
    b.transform=prop(component,"transform","UnityEngine.Transform"); b.goTransform=prop(go,"transform","UnityEngine.Transform");
    b.gameObject=prop(component,"gameObject","UnityEngine.GameObject"); b.parent=prop(transform,"parent","UnityEngine.Transform");
    b.name=prop(object,"name","System.String"); b.active=prop(go,"activeInHierarchy","System.Boolean");
    b.getParentComponent=metadata::Method(api,component,"GetComponentInParent",false,"UnityEngine.Component",{"System.Type"});
    Ptr events=cls(ui,"UnityEngine.EventSystems","EventSystem");
    b.current=prop(events,"current","UnityEngine.EventSystems.EventSystem",true);
    b.selected=prop(events,"currentSelectedGameObject","UnityEngine.GameObject");
    b.legacyFocused=prop(cls(ui,"UnityEngine.UI","InputField"),"isFocused","System.Boolean");
    b.tmpFocused=prop(cls(FindImage("Unity.TextMeshPro.dll"),"TMPro","TMP_InputField"),"isFocused","System.Boolean");
#define CHION_DIALOGUE_BINDING(member) std::pair<const char*,Ptr>{#member,b.member}
    for(const auto& [label,value]:{
        CHION_DIALOGUE_BINDING(writer),CHION_DIALOGUE_BINDING(transform),CHION_DIALOGUE_BINDING(goTransform),
        CHION_DIALOGUE_BINDING(gameObject),CHION_DIALOGUE_BINDING(parent),CHION_DIALOGUE_BINDING(name),CHION_DIALOGUE_BINDING(active),
        CHION_DIALOGUE_BINDING(managedType),CHION_DIALOGUE_BINDING(findWriters),CHION_DIALOGUE_BINDING(arrayLength),CHION_DIALOGUE_BINDING(arrayGet),
        CHION_DIALOGUE_BINDING(getParentComponent),CHION_DIALOGUE_BINDING(current),CHION_DIALOGUE_BINDING(selected),
        CHION_DIALOGUE_BINDING(legacyFocused),CHION_DIALOGUE_BINDING(tmpFocused)}) {
        if(!value) { Log("[DIALOGUE] v11 UI binding missing: %s",label); return false; }
    }
#undef CHION_DIALOGUE_BINDING
    bool active{}; int count{};
    return b.textOffset&&ReadDialoguePage(active,count);
}
