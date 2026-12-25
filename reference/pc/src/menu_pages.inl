using ui::T;
using namespace ui::palette;
ui::MenuPreferences preferences;
std::filesystem::path preferencesPath;
bool preferencesLoaded{}, preferencesDirty{}, restoreFpsPreference{}, saveFailed{};
ULONGLONG nextSaveAttempt{};
bool automationHotkeyError{},menuHotkeyError{},autoDropHotkeyError{};

void LoadPreferences() {
    preferencesLoaded = true;
    preferencesPath = ui::MenuPreferencesPath();
    if (!ui::ReadMenuPreferences(preferencesPath, preferences)) return;
    ui::language = preferences.english ? ui::Language::English : ui::Language::Chinese;
    esp.Configure(preferences.esp);
    preferences.nearby.enabled = preferences.collecting && preferences.collectionMode == 1;
    collection.Configure(preferences.nearby);
    farPickupRadius = preferences.areaRadius;
    farPickupMask = preferences.areaMask;
    autoCollectTools = preferences.switchTools;
    autoEatFood = preferences.eatFood;
    farPickupEnabled = preferences.collecting && preferences.collectionMode == 0;
    fishingDelayMs = preferences.biteDelay;
    fishingInstantMode = preferences.instantCatch;
    autoReelEnabled = preferences.fishing;
    zeroGravityEnabled = preferences.zeroGravity;
    flightEnabled = preferences.flight;
    autoDialogueEnabled = preferences.autoDialogue;
    skipDialogueEnabled = preferences.skipDialogue;
    unlimitedBuildZoom = preferences.unlimitedBuildZoom;
    cardProbeEnabled = preferences.cardEsp;
    autoCook.Configure(preferences.cook);
    uidDisplay.Request(preferences.uid.enabled, preferences.uid.digits);
    restoreFpsPreference = preferences.unlockFps;
    if (preferences.menuHotkey) menuHotkey = preferences.menuHotkey;
    // The bypass starts disabled every session: a bad hook must never crash startup.
    if(preferences.automationHotkey&&!BindableAutomationKey(preferences.automationHotkey,menuHotkey.load())) {
        preferences.automationHotkey=0; preferencesDirty=true;
    }
    automationHotkey=preferences.automationHotkey;
    if(preferences.autoDropHotkey&&!BindableFeatureKey(preferences.autoDropHotkey,menuHotkey.load(),automationHotkey.load())) {
        preferences.autoDropHotkey=0; preferencesDirty=true;
    }
    autoDropHotkey=preferences.autoDropHotkey;
    autoDropIntervalMs=ClampAutoDropInterval(preferences.autoDropIntervalMs);
}

void SavePreferences() {
    const auto now = GetTickCount64();
    if (!preferencesDirty || now < nextSaveAttempt) return;
    saveFailed = !ui::WriteMenuPreferences(preferencesPath, preferences);
    preferencesDirty = saveFailed;
    nextSaveAttempt = saveFailed ? now + 1500 : 0;
}

template<class Value>
void Remember(Value& preference, const Value& value) {
    if (preference == value) return;
    preference = value;
    preferencesDirty = true;
}
std::string HotkeyName(unsigned vk) {
    if(!vk) return T("未绑定","Unbound");
    if(vk>=0x30&&vk<=0x39) return std::string(1,char(vk));
    if(vk>=0x41&&vk<=0x5A) return std::string(1,char(vk));
    if(vk>=VK_F1&&vk<=VK_F24) return "F"+std::to_string(vk-VK_F1+1);
    switch(vk) {
    case VK_INSERT:return "Insert"; case VK_DELETE:return "Delete";
    case VK_HOME:return "Home"; case VK_END:return "End";
    case VK_PRIOR:return "PageUp"; case VK_NEXT:return "PageDown";
    case VK_TAB:return "Tab"; case VK_SPACE:return "Space";
    case VK_OEM_3:return "`"; default:break;
    }
    return "VK "+std::to_string(vk);
}
void SetAutomationEnabled(bool enabled) {
    auto settings=collection.Settings();
    unsigned mode=preferences.collectionMode;
    if(farPickupEnabled) mode=0; else if(settings.enabled) mode=1;
    Remember(preferences.collectionMode,mode);
    Remember(preferences.collecting,enabled);
    settings.enabled=mode==1&&enabled; collection.Configure(settings);
    farPickupEnabled=mode==0&&enabled;
}
void UpdateAutomationHotkeys() {
    if(!menuVisible) { menuHotkeyCapturing=false; automationHotkeyCapturing=false; autoDropHotkeyCapturing=false; }
    if(menuHotkeyCaptured.exchange(false)) {
        unsigned vk=menuHotkeyCapturedValue.load();
        menuHotkeyError=vk&&(vk==automationHotkey.load()||vk==autoDropHotkey.load());
        if(vk&&!menuHotkeyError) { menuHotkey=vk; Remember(preferences.menuHotkey,vk); }
    }
    if(automationHotkeyCaptured.exchange(false)) {
        unsigned vk=automationHotkeyCapturedValue.load();
        automationHotkeyError=!BindableFeatureKey(vk,menuHotkey.load(),autoDropHotkey.load());
        if(!automationHotkeyError) { automationHotkey=vk; Remember(preferences.automationHotkey,vk); }
    }
    if(automationToggleRequests.exchange(0)&1u) {
        bool enabled=!(farPickupEnabled||collection.Settings().enabled);
        SetAutomationEnabled(enabled);
    }
    if(autoDropHotkeyCaptured.exchange(false)) {
        unsigned vk=autoDropHotkeyCapturedValue.load();
        autoDropHotkeyError=!BindableFeatureKey(vk,menuHotkey.load(),automationHotkey.load());
        if(!autoDropHotkeyError) { autoDropHotkey=vk; Remember(preferences.autoDropHotkey,vk); }
    }
    if(autoDropToggleRequests.exchange(0)&1u) {
        autoDropEnabled=!autoDropEnabled.load(); WriteAutoDropStatus({});
    }
}

void UpdateFpsPreference() {
    if (!restoreFpsPreference) return;
    const auto snapshot = state.Read();
    if (snapshot.runtimeReady && snapshot.fpsAvailable && snapshot.heartbeat &&
        GetTickCount64() - snapshot.heartbeat < 2000 && state.Push({Action::UnlockFps})) {
        restoreFpsPreference = false;
    }
}
void Hint(const char* zh,const char* en) {
    if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort|ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::BeginTooltip(); ImGui::PushTextWrapPos(ImGui::GetFontSize()*24);
        ImGui::TextUnformatted(T(zh,en)); ImGui::PopTextWrapPos(); ImGui::EndTooltip();
    }
}
void Note(const char* zh,const char* en) {
    ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(); ImGui::TextUnformatted(T(zh,en)); ImGui::PopTextWrapPos(); ImGui::PopStyleColor();
}
void Card(const char* id,const char* zh,const char* en) {
    ImGui::BeginChild(id,ImVec2(0,0),ImGuiChildFlags_Borders|ImGuiChildFlags_AutoResizeY|ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::TextColored(Accent,"%s",T(zh,en));
}
void EndCard() { ImGui::EndChild(); }
bool Button(const char* id,const char* zh,const char* en,bool primary=false,ImVec2 size=ImVec2(0,0)) {
    if(primary) {
        ImGui::PushStyleColor(ImGuiCol_Button,Primary);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,PrimaryHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,PrimaryActive);
        ImGui::PushStyleColor(ImGuiCol_Text,PrimaryInk);
    }
    bool pressed=ImGui::Button(ui::Label(id,zh,en).c_str(),size);
    if(primary) ImGui::PopStyleColor(4);
    return pressed;
}
bool Check(const char* id,const char* zh,const char* en,bool& value) {
    return ImGui::Checkbox(ui::Label(id,zh,en).c_str(),&value);
}
bool Toggle(const char* id,const char* zh,const char* en,bool& value) {
    ImGui::PushID(id); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(T(zh,en));
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x-42);
    auto at=ImGui::GetCursorScreenPos();
    bool pressed=ImGui::InvisibleButton("switch",ImVec2(42,24),ImGuiButtonFlags_EnableNav);
    if(pressed) value=!value;
    auto draw=ImGui::GetWindowDrawList();
    const bool hovered=ImGui::IsItemHovered();
    const auto fill=value?(hovered?SwitchOnHover:SwitchOn):(hovered?SwitchOffHover:SwitchOff);
    draw->AddRectFilled(at,ImVec2(at.x+42,at.y+24),ImGui::GetColorU32(fill),12);
    draw->AddCircleFilled(ImVec2(at.x+(value?30.f:12.f),at.y+12),8,ImGui::GetColorU32(SwitchKnob),24);
    ImGui::PopID(); return pressed;
}
void DrawGeneral(const Snapshot& s,bool alive) {
    Card("unstuck","快捷操作","Quick actions");
    static ULONGLONG nextUnstuckClick{};
    static bool unstuckQueueFull=false;
    auto now=GetTickCount64();
    ImGui::BeginDisabled(!s.runtimeReady||!s.unstuckReady||!alive||now<s.unstuckNext||now<nextUnstuckClick);
    if(Button("unstuck-now","一键脱离卡死","Unstuck",true,ImVec2(-1,0))) {
        Command command; command.action=Action::Unstuck;
        command.playerGuid=s.playerGuid; command.playerSerial=s.playerSerial;
        unstuckQueueFull=!state.Push(command);
        if(!unstuckQueueFull) nextUnstuckClick=now+1000;
    }
    ImGui::EndDisabled();
    Note("调用游戏自带脱困功能，遵循游戏冷却限制。","Uses the game's built-in recovery and cooldown.");
    if(!s.unstuckAvailable) Note("脱困接口尚未就绪。","Recovery is not available yet.");
    else if(!s.unstuckReady) Note("角色加载完成后可使用。","Available once your character has loaded.");
    if(unstuckQueueFull) Note("操作队列已满，请稍后再试。","Action queue is full; try again shortly.");
    switch(s.unstuckResult) {
    case UnstuckResult::Requested: Note("脱困请求已提交，请等待游戏处理。","Recovery requested; waiting for the game."); break;
    case UnstuckResult::Rejected: Note("游戏未接受脱困请求，可能处于冷却或当前状态不允许。","The game declined recovery; it may be on cooldown or unavailable in this state."); break;
    case UnstuckResult::Failed: Note("脱困调用失败，请查看日志。","Recovery call failed; see the log."); break;
    case UnstuckResult::Cooldown: Note("请勿连续点击，稍后再试。","Please wait before trying again."); break;
    case UnstuckResult::Cancelled: Note("角色状态已变化或操作已过期，请重新点击。","Character changed or the action expired; click again."); break;
    default: break;
    }
    EndCard();
    Card("performance","性能","Performance");
    bool unlock=s.fpsRequested||restoreFpsPreference;
    ImGui::BeginDisabled(!s.runtimeReady||!s.fpsAvailable||!alive);
    if(Toggle("unlock","解除帧率上限","Unlock frame rate",unlock) &&
        state.Push({unlock?Action::UnlockFps:Action::RestoreFps})) {
        restoreFpsPreference=false;
        Remember(preferences.unlockFps,unlock);
    }
    ImGui::EndDisabled(); Hint("关闭后恢复游戏原有帧率设置。","Turn off to restore the game's original frame limit.");
    bool showFps=preferences.showFpsIndicator;
    if(Toggle("fps-indicator","显示 FPS 指示器","Show FPS indicator",showFps))
        Remember(preferences.showFpsIndicator,showFps);
    EndCard();
    Card("time","时间缩放","Time scale");
    float requested=preferences.scale;
    ImGui::BeginDisabled(!s.runtimeReady||!alive);
    ImGui::SetNextItemWidth(-1);
    if(ImGui::SliderFloat("##time-value",&requested,0,10,"%.2f x",ImGuiSliderFlags_AlwaysClamp)&&ValidScale(requested))
        Remember(preferences.scale,requested);
    float w=(ImGui::GetContentRegionAvail().x-30)/4;
    if(Button("apply-scale","应用","Apply",true,ImVec2(w,0))) state.Push({Action::SetScale,requested});
    ImGui::SameLine(); if(Button("pause-scale","暂停","Pause",false,ImVec2(w,0))) state.Push({Action::SetScale,0.f});
    ImGui::SameLine(); if(Button("normal-scale","正常速度","Normal",false,ImVec2(w,0))) { Remember(preferences.scale,1.f); state.Push({Action::SetScale,1.f}); }
    ImGui::SameLine(); if(Button("restore-scale","恢复","Restore",false,ImVec2(w,0))) state.Push({Action::RestoreScale});
    ImGui::EndDisabled(); EndCard();
    Card("position","坐标传送。","Teleport");
    ImGui::TextDisabled(T("当前位置   %.2f / %.2f / %.2f","Current position   %.2f / %.2f / %.2f"),s.position.x,s.position.y,s.position.z);
    Vec3 target=preferences.target;
    auto send=[&](Action action) { Command c; c.action=action; c.position=target; c.playerGuid=s.playerGuid; c.playerSerial=s.playerSerial; state.Push(c); };
    ImGui::BeginDisabled(!s.runtimeReady||!s.playerReady||!alive);
    ImGui::SetNextItemWidth(-1); ImGui::InputFloat3("##coordinates",&target.x,"%.3f");
    w=(ImGui::GetContentRegionAvail().x-20)/3;
    if(Button("current-position","读取当前位置","Use current",false,ImVec2(w,0))) target=s.position;
    if(ValidPosition(target)) {
        Remember(preferences.target.x,target.x);
        Remember(preferences.target.y,target.y);
        Remember(preferences.target.z,target.z);
    }
    ImGui::SameLine(); if(Button("save-position","保存位置","Save position",false,ImVec2(w,0))) send(Action::SavePosition);
    ImGui::SameLine(); ImGui::BeginDisabled(!s.hasSaved);
    if(Button("return-position","返回保存位置","Return",false,ImVec2(w,0))) send(Action::ReturnPosition);
    ImGui::EndDisabled(); ImGui::BeginDisabled(!ValidPosition(target));
    if(Button("teleport","传送到目标位置","Teleport",true,ImVec2(-1,0))) send(Action::Teleport);
    ImGui::EndDisabled(); ImGui::EndDisabled();
    if(!s.playerReady) Note("进入游戏世界后可使用传送。","Enter the game world to use teleport.");
    EndCard();
    Card("hotkey","菜单热键","Menu hotkey");
    char hotkeyLine[64]{};
    sprintf_s(hotkeyLine,"%s: %s",T("当前热键","Current hotkey"),HotkeyName(menuHotkey.load()).c_str());
    ImGui::TextDisabled("%s",hotkeyLine);
    if(menuHotkeyCapturing.load()) Note("请按下要绑定的按键（Esc 取消）。","Press the key to bind (Esc cancels).");
    else if(Button("hotkey-set","修改热键","Change hotkey",false,ImVec2(-1,0))) {
        autoDropHotkeyCapturing=false; automationHotkeyCapturing=false; menuHotkeyCapturing=true; menuHotkeyError=false;
    }
    if(menuHotkeyError) Note("该按键已被其他功能使用，请选择其他按键。","This key is bound to another feature; choose another key.");
    Hint("用于打开/关闭本菜单，会保存到设置文件。","Toggles this menu; saved to the settings file.");
    EndCard();
    Card("loadlimit","无视负荷上限","Ignore load limit");
    bool limitOn=ignoreLoadLimit.load();
    if(Toggle("loadlimit-on","启用绕过","Enable bypass",limitOn)) { ignoreLoadLimit=limitOn; Remember(preferences.ignoreLoadLimit,limitOn); }
    auto limitStatus=loadLimit.Status();
    if(!limitStatus.error.empty()) Note("挂载失败，详见日志。","Hook installation failed; see the log.");
    else if(!limitStatus.attempted) ImGui::TextDisabled("%s",T("开启后生效。","Takes effect when enabled."));
    else {
        ImGui::TextDisabled("%s %u   %s %u",T("已挂钩检查","Hooked checks"),limitStatus.hooks,
            T("已放行","Forced results"),limitStatus.rewrites);
    }
    Hint("绕过种植 / 装饰 / 蓝图的客户端负荷检查；服务端若仍校验则该请求可能被拒绝。",
         "Bypasses the client load checks for planting, decoration and blueprint placement.");
    EndCard();
}
void DrawEspPage() {
    auto settings=esp.Settings(); bool changed=false;
    Card("esp-categories","显示目标","Visible targets");
    const char* zh[]={"其他玩家","NPC","采集物","掉落物","其他互动物","树木","未浇水花苞","鱼类"};
    const char* en[]={"Other players","NPCs","Collectables","Dropped items","Other objects","Tree","Unwatered flower buds","Fish"};
    if(ImGui::BeginTable("categories",2,ImGuiTableFlags_SizingStretchSame)) {
        for(unsigned i=0;i<EspKindCount;++i) {
            ImGui::TableNextColumn(); ImGui::PushID(int(i));
            bool enabled=EspEnabled(settings.mask,static_cast<EspKind>(i));
            if(Check("category",zh[i],en[i],enabled)) { settings.mask=enabled?settings.mask|EspBit(static_cast<EspKind>(i)):settings.mask&~EspBit(static_cast<EspKind>(i)); changed=true; }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if(Button("hide-esp","全部隐藏","Hide all")) { settings.mask=0; changed=true; }
    EndCard();
    Card("esp-style","标记样式","Marker style");
    changed|=Check("names","显示名称","Show names",settings.names); ImGui::SameLine();
    changed|=Check("distance","显示距离","Show distance",settings.distances);
    ImGui::TextUnformatted(T("显示范围","Display range")); ImGui::SetNextItemWidth(-1);
    changed|=ImGui::SliderFloat("##esp-range",&settings.maxDistance,25,1000,"%.0f m",ImGuiSliderFlags_AlwaysClamp);
    ImGui::TextUnformatted(T("标记高度","Marker height")); ImGui::SetNextItemWidth(-1);
    changed|=ImGui::SliderFloat("##esp-height",&settings.anchorHeight,-2,3,"%.2f m",ImGuiSliderFlags_AlwaysClamp);
    Hint("调整文字相对目标的位置。默认值为 0。","Adjust the marker offset. Default: 0.");
    EndCard();
    Card("card-probe","卡牌 ESP","Card ESP");
    bool probe=cardProbeEnabled.load();
    if(Toggle("card-probe-enabled","显示对手已知手牌","Show known opponent cards",probe)) {
        cardProbeEnabled=probe; ++cardEspEpoch; WriteCardEsp({}); Remember(preferences.cardEsp,probe);
    }
    Note("请在开局前开启；右侧显示已同步牌面和未知张数。开关自动保存。",
        "Enable before dealing. The right overlay shows received cards and unknown counts. Toggle is saved.");
    Note("未收到的牌保持未知；不能保证开局手牌全部同步。",
        "Cards not received remain unknown. Initial hands may not be fully synchronized.");
    if(probe) {
        ImGui::Text(T("同步次数：%u；含对手新增牌ID的事件：%u","Syncs: %u; events with opponent added-card IDs: %u"),cardProbeSamples.load(),cardProbeOtherEvents.load());
        if(cardProbeState==2) Note("卡牌接口不可用，请查看日志。","Card interface unavailable; see log.");
        else if(cardProbeState==1) Note("卡牌 ESP 已就绪。","Card ESP is ready.");
    }
    EndCard();
    if(changed) {
        esp.Configure(settings);
        preferences.esp=esp.Settings();
        preferencesDirty=true;
    }
    if(settings.mask&&!esp.Read().available) Note("透视暂不可用，请查看日志。","ESP is unavailable. See the log for details.");
}
const char* CollectionLabel(CollectKind kind) {
    switch(kind) {
    case CollectKind::Flower:return T("花朵","Flowers");
    case CollectKind::Crop:return T("作物","Crops");
    case CollectKind::Dew:return T("露水","Dew");
    case CollectKind::Material:return T("资源与掉落物","Resources & drops");
    case CollectKind::Tree:return T("砍树 / 挖矿（镐斧）","Chop trees / mine ore (axe)");
    case CollectKind::Beach:return T("赶海生物","Beach creatures");
    case CollectKind::Insect:return T("昆虫","Insects");
    case CollectKind::Water:return T("自动浇水（花苞）","Water flower buds");
    default:return T("鱼类（实验性）","Fish (experimental)");
    }
}
void DrawCollectionPage() {
    auto settings=collection.Settings();
    int mode=int(preferences.collectionMode);
    if(farPickupEnabled) mode=0; else if(settings.enabled) mode=1;
    Card("collect-main","自动化","Automation");
    bool enabled=mode==0?farPickupEnabled.load():settings.enabled;
    if(Toggle("collect-enabled","开启自动化","Enable automation",enabled)) {
        SetAutomationEnabled(enabled); settings=collection.Settings();
    }
    int previous=mode;
    ImGui::SetNextItemWidth(-1);
    const char* choices[]={T("范围自动化","Area automation"),T("近距离互动","Nearby interaction")};
    if(ImGui::Combo("##collect-mode",&mode,choices,2)&&mode!=previous) {
        Remember(preferences.collectionMode,unsigned(mode));
        settings.enabled=mode==1&&enabled; collection.Configure(settings); farPickupEnabled=mode==0&&enabled;
    }
    float radius=mode==0?farPickupRadius.load():settings.radius;
    ImGui::TextUnformatted(T("作用范围","Action range")); ImGui::SetNextItemWidth(-1);
    if(ImGui::SliderFloat("##collection-range",&radius,1,mode==0?AreaAutomationMaxRadius:NearbyAutomationMaxRadius,"%.1f m",ImGuiSliderFlags_AlwaysClamp)) {
        if(mode==0) { farPickupRadius=radius; Remember(preferences.areaRadius,radius); }
        else { settings.radius=radius; collection.Configure(settings); Remember(preferences.nearby.radius,radius); }
    }
    int interval=int(settings.intervalMs); ImGui::TextUnformatted(T("操作间隔","Action interval")); ImGui::SetNextItemWidth(-1);
    if(ImGui::SliderInt("##collection-interval",&interval,0,3000,"%d ms",ImGuiSliderFlags_AlwaysClamp)) {
        settings.intervalMs=unsigned(interval); collection.Configure(settings); Remember(preferences.nearby.intervalMs,settings.intervalMs);
    }
    Hint("设为 0 使用最快采集速度。","Set to 0 for the fastest collection rate.");
    EndCard();
    Card("automation-hotkey","自动化热键","Automation hotkey");
    bool showIndicator=preferences.showAutomationIndicator;
    if(Toggle("automation-indicator","显示左上角状态与热键","Show status and hotkey in HUD",showIndicator))
        Remember(preferences.showAutomationIndicator,showIndicator);
    Hint("仅控制左上角提示的显示；热键仍可正常使用。","Controls the HUD hint only; the hotkey remains active.");
    ImGui::TextDisabled("%s: %s",T("当前热键","Current hotkey"),HotkeyName(automationHotkey.load()).c_str());
    if(automationHotkeyCapturing) Note("按下要绑定的按键，Esc 取消。","Press a key to bind; Esc cancels.");
    else if(Button("automation-key-set","绑定热键","Bind hotkey",false,ImVec2(-1,0))) {
        autoDropHotkeyCapturing=false; menuHotkeyCapturing=false; automationHotkeyCapturing=true; automationHotkeyError=false;
    }
    if(Button("automation-key-clear","清除绑定","Clear binding",false,ImVec2(-1,0))) {
        automationHotkeyCapturing=false; automationHotkey=0; Remember(preferences.automationHotkey,0u); automationHotkeyError=false;
    }
    if(automationHotkeyError) Note("按键无效或与其他热键冲突，请重新绑定。","Invalid key or hotkey conflict; choose another key.");
    Note("切换本页总开关，保留当前模式和项目。推荐 F6 等功能键，避免聊天常用键。",
        "Toggles this page, keeping its mode and actions. Prefer F6 or another function key over typing keys.");
    EndCard();
    Card("collect-targets","自动化项目","Actions");
    auto drawTarget=[&](CollectKind kind) {
        ImGui::PushID(int(kind));
        const unsigned bit=1u<<unsigned(kind);
        unsigned mask=mode==0?farPickupMask.load():settings.mask;
        bool on=(mask&bit)!=0;
        if(ImGui::Checkbox((std::string(CollectionLabel(kind))+"###target").c_str(),&on)) {
            mask=on?mask|bit:mask&~bit;
            if(mode==0) { farPickupMask=mask; Remember(preferences.areaMask,mask); }
            else {
                settings.mask=mask; collection.Configure(settings);
                Remember(preferences.nearby.mask,settings.mask);
            }
        }
        if(mode==0) {
            if(kind==CollectKind::Fish) Hint("需要手持空闲鱼竿，并关闭钓鱼辅助。","Requires an idle fishing rod and fishing assist turned off.");
            if(kind==CollectKind::Tree) Hint("需要手持镐斧，或开启自动切换工具。","Hold an axe or enable automatic tool switching.");
            if(kind==CollectKind::Flower) Hint("先传送靠近并确认位置，再采集花朵。","Moves close and confirms arrival before picking flowers.");
            if(kind==CollectKind::Water) Hint("自动靠近，批量浇附近 2.5 米内未浇水花苞，每批最多 16 株。需手持浇水壶或开启自动切换工具。",
                "Moves close and waters eligible buds within 2.5 m, up to 16 per batch. Hold a watering can or enable automatic tools.");
        }
        ImGui::PopID();
    };
    auto drawGroup=[&](const char* id,const char* zh,const char* en,std::initializer_list<CollectKind> kinds) {
        ImGui::SeparatorText(T(zh,en));
        bool any=false;
        if(ImGui::BeginTable(id,2,ImGuiTableFlags_SizingStretchSame)) {
            for(auto kind:kinds) {
                if(mode==1&&unsigned(kind)>=CollectNearKindCount) continue;
                ImGui::TableNextColumn(); drawTarget(kind); any=true;
            }
            ImGui::EndTable();
        }
        if(!any) Note("范围自动化模式下可用。","Available in area automation mode.");
    };
    drawGroup("flora-targets","植物 · Flora","Flora",{CollectKind::Flower,CollectKind::Crop,CollectKind::Water});
    drawGroup("fauna-targets","动物 · Fauna","Fauna",{CollectKind::Fish,CollectKind::Beach,CollectKind::Insect});
    drawGroup("other-targets","其他 · Others","Others",{CollectKind::Material,CollectKind::Dew});
    Note("贝壳、珊瑚、雪堆和土堆暂未提供独立筛选。",
        "Seashells, coral, snow piles and dirt mounds have no individual filters yet.");
    if(mode==0) {
        ImGui::SeparatorText(T("共用工具项目","Shared tool action"));
        drawTarget(CollectKind::Tree);
        Note("植物类的树木与其他类的矿石目前共用此开关。",
            "Trees (Flora) and ore (Others) currently share this toggle.");
    }
    EndCard();
    Card("collect-assist","自动化辅助","Automation helpers");
    bool tools=autoCollectTools,eat=autoEatFood;
    ImGui::BeginDisabled(mode!=0);
    if(Toggle("tools","自动切换所需工具","Switch tools automatically",tools)) {
        autoCollectTools=tools; Remember(preferences.switchTools,tools);
    }
    ImGui::EndDisabled(); Hint("使用背包中已有的工具，适用于范围自动化。","Uses tools you own. Available in area automation mode.");
    if(Toggle("food","体力耗尽时自动食用","Eat when stamina is empty",eat)) {
        autoEatFood=eat; Remember(preferences.eatFood,eat);
    }
    Hint("请先在游戏食物快捷栏放入食物。","Place food in the game's food quickbar first.");
    bool dropping=autoDropEnabled.load();
    if(Toggle("auto-drop","联机自动丢下备用背包","Auto-drop temporary bag in multiplayer",dropping)) {
        autoDropEnabled=dropping; WriteAutoDropStatus({});
    }
    Hint("按每组数量从多到少丢下整组；跳过锁定或装备中的物品。",
        "Drop whole stacks, largest first. Skip locked or equipped items.");
    float dropSeconds=float(autoDropIntervalMs.load())/1000.f;
    ImGui::TextUnformatted(T("自动丢下间隔","Auto-drop interval")); ImGui::SetNextItemWidth(-1);
    if(ImGui::SliderFloat("##auto-drop-interval",&dropSeconds,.5f,60.f,"%.1f s",ImGuiSliderFlags_AlwaysClamp)) {
        unsigned interval=ClampAutoDropInterval(static_cast<unsigned>(std::round(dropSeconds*10.f))*100u);
        autoDropIntervalMs=interval; Remember(preferences.autoDropIntervalMs,interval);
    }
    Hint("首次丢下前也会等待，让采集物品先积累；间隔设置会保存。",
        "Also waits before the first drop so collected items can accumulate. Interval is saved.");
    ImGui::TextDisabled("%s: %s",T("自动丢下热键","Auto-drop hotkey"),HotkeyName(autoDropHotkey.load()).c_str());
    if(autoDropHotkeyCapturing) Note("按下要绑定的按键，Esc 取消。","Press a key to bind; Esc cancels.");
    else if(Button("auto-drop-key-set","绑定自动丢下热键","Bind auto-drop hotkey",false,ImVec2(-1,0))) {
        menuHotkeyCapturing=false; automationHotkeyCapturing=false; autoDropHotkeyCapturing=true; autoDropHotkeyError=false;
    }
    if(Button("auto-drop-key-clear","清除自动丢下热键","Clear auto-drop hotkey",false,ImVec2(-1,0))) {
        autoDropHotkeyCapturing=false; autoDropHotkey=0; Remember(preferences.autoDropHotkey,0u); autoDropHotkeyError=false;
    }
    if(autoDropHotkeyError) Note("按键无效或与菜单／自动化热键冲突，请重新绑定。",
        "Invalid key or menu/automation hotkey conflict; choose another key.");
    Note("空间不足时自动短距离换位，再继续丢下。","Moves a short distance when space is blocked, then resumes dropping.");
    Hint("隐藏菜单后执行。开启时自动采集跳过玩家丢下的物品；重启后默认关闭。",
        "Runs with menu hidden. Collection skips player-dropped items while enabled. Off on restart.");
    auto dropStatus=ReadAutoDropStatus();
    if(!autoDropReady) Note("进入游戏并开启后初始化；隐藏菜单开始执行。","Initializes after enabling in game. Hide the menu to start.");
    if(!dropStatus.text.empty()) ImGui::TextWrapped("%s",dropStatus.text.c_str());
    if(!dropStatus.inventory.empty()) ImGui::TextWrapped("%s",dropStatus.inventory.c_str());
    auto assist=collectionAssist.Read();
    if(eat&&assist.staminaKnown) ImGui::TextDisabled(T("当前体力  %u","Stamina  %u"),assist.stamina);
    if((tools&&mode==0&&!assist.toolAvailable)||(eat&&!assist.eatAvailable)) Note("部分辅助暂不可用，请查看日志。","A helper is unavailable. See the log for details.");
    EndCard();
    if(enabled) Note(autoReelEnabled?"钓鱼辅助开启时，自动化暂停。":"隐藏 奶蛙辅助 菜单后开始执行。",
        autoReelEnabled?"Automation is paused while fishing assist is on.":"Hide the 奶蛙辅助 menu to start automation.");
}
void DrawMiscPage() {
    Card("misc-building-camera","建设镜头","Building Camera");
    bool zoom=unlimitedBuildZoom.load();
    if(Toggle("unlimited-build-zoom","无限拉远","Unlimited Zoom Out",zoom)) {
        unlimitedBuildZoom=zoom; Remember(preferences.unlimitedBuildZoom,zoom);
    }
    Note("建设与地形编辑时继续用滚轮拉远；关闭后恢复原有范围。",
        "Keep scrolling out in building and terrain editing. Turning this off restores the normal range.");
    Hint("极远距离可能超出场景渲染范围。","Very distant views may exceed the scene's rendering range.");
    if(zoom&&buildZoomState==0) Note("等待镜头接口初始化。","Waiting for camera initialization.");
    if(buildZoomState==2) Note("建设镜头接口不可用，请查看日志。","Building camera bindings unavailable; see the log.");
    EndCard();
    Card("misc-dialogue","对话辅助","Dialogue");
    bool automatic=autoDialogueEnabled.load(),skip=skipDialogueEnabled.load();
    if(Toggle("auto-dialogue","自动对话","Auto Dialogue",automatic)) {
        autoDialogueEnabled=automatic; Remember(preferences.autoDialogue,automatic);
    }
    Note("对话界面打开时每 0.5 秒按一次空格，出现选项也继续；打开菜单或切出游戏时暂停。",
        "Presses Space every 0.5 seconds while dialogue is open, including choices. Pauses in the 奶蛙辅助 menu or when the game loses focus.");
    if(Toggle("skip-dialogue","跳过对话（快速推进）","Skip Dialogue (fast advance)",skip)) {
        skipDialogueEnabled=skip; Remember(preferences.skipDialogue,skip);
    }
    Note("快速模式每 0.25 秒按一次空格；不会修改游戏对话数据。",
        "Fast mode presses Space every 0.25 seconds without changing dialogue data.");
    Hint("开启后隐藏 奶蛙辅助 菜单即可，也支持已经打开的对话。关闭对话界面后停止连按。",
        "Enable and hide 奶蛙辅助; already-open conversations are supported. Repeating stops when the dialogue page closes.");
    if((automatic||skip)&&dialogueState==0) Note("等待对话接口初始化。","Waiting for dialogue initialization.");
    if(dialogueState==2) Note("对话辅助接口不可用，请查看日志。","Dialogue bindings unavailable; see the log.");
    EndCard();
    Card("misc-cook","自动烹饪","Auto Cook");
    auto cv=autoCook.Read(); auto cs=autoCook.Settings(); bool cooking=autoCookEnabled.load();
    if(ImGui::Button(T("刷新已解锁菜谱","Refresh learned recipes"))) autoCookRefresh=true;
    Hint("先打开游戏烹饪界面，再刷新菜谱。选择菜品与数量即可，自动配料及匹配烹饪方式。",
        "Open the game's cooking screen and refresh. Select a recipe and quantity; ingredients and cookware are automatic.");
    ImGui::BeginDisabled(cooking||cv.pending);
    bool cookChanged=false;
    auto choose=[&](const char* id,const char* label,unsigned& value,const std::vector<CookOption>& options,bool counts) {
        ImGui::TextUnformatted(label); ImGui::SetNextItemWidth(-1);
        auto it=std::find_if(options.begin(),options.end(),[&](const auto& o){return o.id==value;});
        std::string selected=it!=options.end()?it->name:value?std::to_string(value):T("请选择","Select...");
        if(ImGui::BeginCombo(id,selected.c_str())) {
            for(const auto& option:options) {
                ImGui::PushID(int(option.id)); std::string text=option.name;
                if(counts) text+="  ×"+std::to_string(option.count);
                if(ImGui::Selectable(text.c_str(),value==option.id)) { value=option.id; cookChanged=true; }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    };
    choose("##cook-recipe",T("已解锁菜谱","Learned recipe"),cs.recipe,cv.recipes,false);
    if(!cv.catalogStatus.empty()) ImGui::TextWrapped("%s",cv.catalogStatus.c_str());
    int target=int(cs.target); ImGui::TextUnformatted(T("目标数量（份）","Target quantity (servings)")); ImGui::SetNextItemWidth(-1);
    if(ImGui::InputInt("##cook-target",&target)) { cs.target=unsigned(std::clamp(target,1,9999)); cookChanged=true; }
    if(cookChanged) { autoCook.Configure(cs); preferences.cook=cs; preferencesDirty=true; autoCookRefresh=true; }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!cooking&&(!cv.ready||!cs.recipe||cv.pending));
    if(Toggle("auto-cook","自动烹饪至目标数量","Cook automatically to target",cooking)) autoCookEnabled=cooking;
    ImGui::EndDisabled();
    ImGui::Text(T("已完成  %u / %u","Completed  %u / %u"),cv.completed,cv.target?cv.target:cs.target);
    if(!cv.status.empty()) ImGui::TextWrapped("%s",cv.status.c_str());
    Note("按菜谱自动选择未锁定原料。隐藏 奶蛙辅助 菜单后执行；确认结果和库存更新后继续。烹饪动画和结果界面正常显示。",
        "Automatically selects unlocked ingredients. Hide 奶蛙辅助 to run; continues after result and stock confirmation. Cooking animations and result screens display normally.");
    Hint("未收到回包时继续等待，不重复提交。达到目标或原料不足时停止。",
        "Waits for delayed replies without resending. Stops at target or when ingredients run out.");
    EndCard();
    Card("misc-movement","移动辅助","Movement assists");
    bool gravity=zeroGravityEnabled.load(),fly=flightEnabled.load();
    if(Toggle("zero-gravity","零重力","Zero gravity",gravity)) {
        zeroGravityEnabled=gravity; Remember(preferences.zeroGravity,gravity);
    }
    Note("暂停本地角色下落。","Suspend gravity for your character.");
    if(Toggle("flight","飞行","Flight",fly)) {
        flightEnabled=fly; Remember(preferences.flight,fly);
    }
    Note("空格：Y +1；Ctrl：Y -1。每按一次移动一次。",
        "Space: Y +1; Ctrl: Y -1. One step per key press.");
    Note("飞行时暂停下落；隐藏菜单并保持游戏在前台后使用。",
        "Flight suspends gravity. Hide the menu and keep the game focused.");
    if(!miscReady) Note("移动辅助尚未就绪。","Movement assists are not ready yet.");
    EndCard();
}
void DrawAppearancePage() {
    auto snapshot=state.Read();
    bool alive=snapshot.heartbeat&&GetTickCount64()-snapshot.heartbeat<2000;
    auto outfitStatus=outfits.Status();
    static std::vector<OutfitEntry> outfitCatalog;
    static uint64_t outfitCatalogVersion{};
    outfits.CopyCatalog(outfitCatalogVersion,outfitCatalog);
    static char outfitSearch[64]{};
    static char outfitManual[11]{};
    static uint32_t outfitManualSynced{0xFFFFFFFFu};
    static bool outfitManualLoaded{};
    if(!outfitManualLoaded||outfitManualSynced!=preferences.outfitId) {
        std::string text=preferences.outfitManual;
        if(text.empty()&&ValidOutfitId(preferences.outfitId)) text=std::to_string(preferences.outfitId);
        sprintf_s(outfitManual,sizeof(outfitManual),"%s",text.c_str());
        outfitManualSynced=preferences.outfitId;
        outfitManualLoaded=true;
    }
    bool canApply=snapshot.runtimeReady&&snapshot.playerReady&&alive&&!outfitStatus.faulted&&
        (!outfitStatus.initialized||outfitStatus.available);
    bool canLoad=snapshot.runtimeReady&&snapshot.playerReady&&alive&&!outfitStatus.faulted&&
        (!outfitStatus.initialized||outfitStatus.catalogAvailable);
    bool canLookup=snapshot.runtimeReady&&alive&&!outfitStatus.faulted;
    auto send=[&](Action action,uint32_t id) {
        Command command; command.action=action; command.outfitId=id;
        command.playerGuid=snapshot.playerGuid; command.playerSerial=snapshot.playerSerial;
        state.Push(command);
    };
    Card("outfit-local","本地装扮","Local outfit");
    bool catalogBusy=outfitStatus.catalogLoading&&!outfitStatus.catalogReady;
    ImGui::BeginDisabled(!canLoad||catalogBusy);
    if(Button("load-outfits",
        outfitStatus.catalogReady?"重新读取列表":"读取装扮列表",
        outfitStatus.catalogReady?"Reload outfit list":"Load outfit list",
        !outfitStatus.catalogReady,ImVec2(-1,0))) outfits.RequestCatalog();
    ImGui::EndDisabled();
    if(!outfitStatus.initialized) {
        if(!snapshot.runtimeReady)
            Note("等待游戏运行时连接后即可手动读取装扮列表。",
                "Waiting for the game runtime before the outfit list can be loaded.");
        else if(!snapshot.playerReady)
            Note("进入游戏世界后再点击上方按钮读取装扮列表。",
                "Enter the game world before loading the outfit list.");
        else
            Note("尚未初始化；点击上方按钮读取列表，或直接应用 ID 时初始化。",
                "Not initialized. Click the button above to load the list, or apply an ID directly.");
    } else if(!outfitStatus.catalogAvailable) {
        if(!outfitStatus.catalogError.empty())
            Note("装扮列表不可用，可直接输入 ID。","Outfit list unavailable; enter an ID manually.");
    } else if(catalogBusy) {
        float progress=outfitStatus.catalogTotal?
            float(outfitStatus.catalogLoaded)/float(outfitStatus.catalogTotal):0.f;
        ImGui::ProgressBar(progress,ImVec2(-1,0));
        ImGui::TextDisabled(T("读取本地装扮配置  %u / %u","Loading local outfits  %u / %u"),
            outfitStatus.catalogLoaded,outfitStatus.catalogTotal);
    } else if(outfitStatus.catalogReady) {
        ImGui::TextUnformatted(T("搜索名称或 ID","Search name or ID"));
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##outfit-search",T("输入装扮名称或数字 ID","Type an outfit name or numeric ID"),
            outfitSearch,sizeof(outfitSearch));
        std::vector<size_t> matches;
        matches.reserve(outfitCatalog.size());
        static int outfitKind{0};
        static const char* kindZh[]={"全部","服装","发型","瞳型"};
        static const char* kindEn[]={"All","Clothes","Hair","Eyes"};
        for(int k=0;k<4;++k) {
            if(k) ImGui::SameLine();
            if(ImGui::RadioButton(T(kindZh[k],kindEn[k]),outfitKind==k)) outfitKind=k;
        }
        for(size_t i=0;i<outfitCatalog.size();++i) {
            if(outfitKind&&outfitCatalog[i].kind!=outfitKind-1) continue;
            if(OutfitMatches(outfitCatalog[i],outfitSearch)) matches.push_back(i);
        }
        size_t shown=std::min<size_t>(matches.size(),300);
        float listHeight=48.f;
        if(!matches.empty())
            listHeight=std::min(220.f,10.f+float(std::min<size_t>(matches.size(),7))*30.f);
        ImGui::BeginChild("outfit-list",ImVec2(0,listHeight),ImGuiChildFlags_Borders);
        if(matches.empty()) ImGui::TextDisabled(T("没有匹配的装扮","No matching outfits"));
        for(size_t i=0;i<shown;++i) {
            const auto& entry=outfitCatalog[matches[i]];
            std::string label=OutfitLabel(entry);
            for(char& c:label) if(c=='#') c='@';
            if(WearingOutfit(outfitStatus.worn,entry.id)||entry.id==outfitStatus.wornHair||entry.id==outfitStatus.wornEyes)
                label+=T("  (已穿着)","  (worn)");
            label+="###outfit";
            label+=std::to_string(entry.id);
            ImGui::PushID(static_cast<int>(entry.id));
            if(ImGui::Selectable(label.c_str(),preferences.outfitId==entry.id,0,ImVec2(0,20))) {
                Remember(preferences.outfitId,entry.id);
                Remember(preferences.outfitManual,std::to_string(entry.id));
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        if(matches.size()>shown)
            Note("结果过多，仅显示前 300 项，请继续输入关键字。","Too many results; showing the first 300. Refine the search.");
    } else {
        Note("尚未读取装扮列表，点击上方按钮开始读取。",
            "The outfit list is not loaded. Click the button above to load it.");
        if(!outfitStatus.catalogError.empty())
            Note("上次读取未完成，可再次点击读取。","The last read did not finish; click load again to retry.");
    }
    const OutfitEntry* selected=nullptr;
    for(const auto& entry:outfitCatalog) if(entry.id==preferences.outfitId) { selected=&entry; break; }
    ImGui::TextDisabled(T("已选：%s","Selected: %s"),
        selected?OutfitLabel(*selected).c_str():T("未选择","none"));
    float outfitButtonWidth=(ImGui::GetContentRegionAvail().x-10)/2;
    ImGui::BeginDisabled(!canApply||!ValidOutfitId(preferences.outfitId));
    if(Button("apply-outfit","穿上所选装扮","Apply selected outfit",true,ImVec2(outfitButtonWidth,0)))
        send(Action::ApplyOutfit,preferences.outfitId);
    ImGui::EndDisabled(); ImGui::SameLine();
    ImGui::BeginDisabled(!canApply||!outfitStatus.originalCaptured);
    if(Button("restore-outfit","恢复原始装扮","Restore original",false,ImVec2(outfitButtonWidth,0)))
        send(Action::RestoreOutfit,0);
    ImGui::EndDisabled();
    ImGui::Spacing(); ImGui::TextUnformatted(T("手动输入装扮 ID","Outfit ID"));
    float outfitIdButtonWidth=110.f;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x-outfitIdButtonWidth-10);
    if(ImGui::InputText("##outfit-id",outfitManual,sizeof(outfitManual),ImGuiInputTextFlags_CallbackCharFilter,
        [](ImGuiInputTextCallbackData* data) -> int { return data->EventChar<'0'||data->EventChar>'9'; }))
        Remember(preferences.outfitManual,std::string(outfitManual));
    uint32_t parsedOutfit{};
    bool validManual=ParseOutfitId(outfitManual,parsedOutfit);
    ImGui::SameLine();
    ImGui::BeginDisabled(!canApply||!validManual);
    if(Button("apply-outfit-id","应用 ID","Apply ID",false,ImVec2(outfitIdButtonWidth,0))) {
        Remember(preferences.outfitId,parsedOutfit);
        send(Action::ApplyOutfit,parsedOutfit);
    }
    ImGui::EndDisabled();
    Hint("服装走 PutOnCloth；发型/瞳型样式 ID 会自动改走 EquipStyle。","Cloth uses PutOnCloth; hairstyle / eye style ids are applied via EquipStyle.");
    ImGui::Spacing();
    float lookupButtonWidth=110.f;
    ImGui::BeginDisabled(!canLookup||!validManual);
    if(Button("lookup-name","查询名称","Look up name",false,ImVec2(lookupButtonWidth,0)))
        outfits.RequestNameLookup(parsedOutfit);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if(validManual&&outfitStatus.nameFound&&outfitStatus.lookedUpId==parsedOutfit)
        ImGui::TextDisabled(T("ID %u：%s","ID %u: %s"),outfitStatus.lookedUpId,outfitStatus.lookedUpName.c_str());
    else if(validManual&&outfitStatus.lookedUpId==parsedOutfit)
        ImGui::TextDisabled(T("未找到 ID %u 的名称","No name for ID %u"),outfitStatus.lookedUpId);
    if(outfitManual[0]&&!validManual)
        Note("请输入 1~4294967295 的装扮 ID。","Enter an outfit ID from 1 to 4294967295.");
    if(!outfitStatus.initialized) {
        if(!snapshot.runtimeReady)
            Note("等待游戏运行时连接后即可手动读取装扮列表。",
                "Waiting for the game runtime before the outfit list can be loaded.");
    } else if(outfitStatus.faulted)
        Note("装扮功能已停止：原生访问异常。","Outfit feature stopped after a native access fault.");
    else if(!outfitStatus.available)
        Note("本地装扮不可用，请查看 ཉིན་དེབ.log 的 [OUTFIT] 记录。","Local outfit is unavailable. See [OUTFIT] in ཉིན་དེབ.log.");
    else {
        if(outfitStatus.applied)
            Note("已在本地角色上应用；不会保存到账号。","Applied to the local player; not saved to the account.");
        else if(!outfitStatus.message.empty())
            ImGui::TextDisabled("%s",outfitStatus.message.c_str());
        if(!outfitStatus.worn.empty()) {
            ImGui::TextDisabled(T("游戏报告当前穿着 %zu 件。","Game reports %zu worn items"),outfitStatus.worn.size());
            std::string ids;
            for(size_t i=0;i<outfitStatus.worn.size();++i) {
                if(i) ids+=", ";
                ids+=std::to_string(outfitStatus.worn[i]);
            }
            ImGui::TextDisabled(T("当前穿着 ID：%s","Worn IDs: %s"),ids.c_str());
        }
        if(outfitStatus.wornHair||outfitStatus.wornEyes) {
            char styles[96]{};
            sprintf_s(styles,"%s %u   %s %u",T("发型","Hair"),outfitStatus.wornHair,T("瞳型","Eyes"),outfitStatus.wornEyes);
            ImGui::TextDisabled("%s",styles);
        }
        if(outfitStatus.originalCaptured)
            ImGui::TextDisabled(T("已记录原始装扮，可随时恢复。","Original outfit recorded; restore is available."));
        if(!canApply&&snapshot.runtimeReady)
            Note("进入游戏世界后可使用本地装扮。","Enter the game world to change the local outfit.");
    }
    Note("仅本机可见；切换场景、服务器外观同步或重新登录后可能恢复，可再次应用或点击恢复；请勿在游戏内保存外观。",
        "Local only. Scene changes, server appearance sync or relog may reset it; apply again or restore. Do not save the appearance in-game.");
    EndCard();
    Card("outfit-sets","装扮套组","Outfit sets");
    auto buildSet=[&]() {
        std::string csv;
        for(size_t i=0;i<outfitStatus.worn.size();++i) { if(i) csv+=','; csv+=std::to_string(outfitStatus.worn[i]); }
        csv+='|'; csv+=std::to_string(outfitStatus.wornHair);
        csv+='|'; csv+=std::to_string(outfitStatus.wornEyes);
        return csv;
    };
    // Hair / eyes are tracked from what this tool applied; no manual id entry needed.
    for(size_t slot=0;slot<preferences.outfitPresets.size();++slot) {
        auto& saved=preferences.outfitPresets[slot];
        ImGui::PushID(int(slot));
        if(saved.empty()) {
            ImGui::BeginDisabled(outfitStatus.worn.empty());
            char label[40]{};
            sprintf_s(label,"%s %zu",T("保存当前到套组","Save current to set"),slot+1);
            if(Button("set-save",label,label,false,ImVec2(-1,0))) { saved=buildSet(); SavePreferences(); }
            ImGui::EndDisabled();
        } else {
            ImGui::TextDisabled("%s %zu",T("套组","Set"),slot+1);
            // Fixed widths: a full-width button followed by SameLine pushed the
            // later buttons off the card, so 覆盖/清除 were invisible and unclickable.
            float slotWidth=(ImGui::GetContentRegionAvail().x-ImGui::GetStyle().ItemSpacing.x*2)/3.f;
            if(Button("set-apply","套用","Apply",true,ImVec2(slotWidth,0))) outfits.RequestSetApply(saved);
            ImGui::SameLine();
            if(Button("set-overwrite","覆盖","Overwrite",false,ImVec2(slotWidth,0))) { saved=buildSet(); SavePreferences(); }
            ImGui::SameLine();
            if(Button("set-clear","清除","Clear",false,ImVec2(slotWidth,0))) { saved.clear(); SavePreferences(); }
        }
        ImGui::PopID();
    }
    Hint("套用会把该套组的服装 + 发型 + 瞳型一起换上。","Apply puts on the set's clothes, hairstyle and eyes."); EndCard();
    Card("uid-display","UID 显示","UID display");
    char digits[21]{};
    preferences.uidDraft.copy(digits,sizeof(digits)-1);
    auto request=[&](bool enabled) {
        if(!uidDisplay.Request(enabled,digits)) return;
        auto next=uidDisplay.Settings();
        Remember(preferences.uid.enabled,next.enabled);
        Remember(preferences.uid.digits,next.digits);
    };
    auto settings=uidDisplay.Settings(); auto status=uidDisplay.Status(); bool enabled=settings.enabled;
    bool valid=ValidDisplayUid(digits);
    ImGui::BeginDisabled(!status.available||(!enabled&&!valid));
    if(Toggle("uid-enabled","自定义右下角 UID","Customize bottom-right UID",enabled)) request(enabled);
    ImGui::EndDisabled();
    ImGui::TextUnformatted(T("显示内容","Display value")); ImGui::SetNextItemWidth(-1);
    if(ImGui::InputText("##uid-value",digits,sizeof(digits),ImGuiInputTextFlags_CallbackCharFilter,
        [](ImGuiInputTextCallbackData* data) -> int { return data->EventChar<'0'||data->EventChar>'9'; }))
        Remember(preferences.uidDraft,std::string(digits));
    valid=ValidDisplayUid(digits);
    Hint("支持 1~10 位数字，保留前导零。","Use 1~10 digits. Leading zeros are preserved.");
    ImGui::Spacing(); ImGui::TextDisabled(T("预览","Preview"));
    ImGui::TextColored(Accent,"UID: %s",digits); ImGui::Spacing();
    float w=(ImGui::GetContentRegionAvail().x-10)/2;
    ImGui::BeginDisabled(!status.available||!valid);
    if(Button("apply-uid","应用","Apply",true,ImVec2(w,0))) request(true);
    ImGui::EndDisabled(); ImGui::SameLine();
    if(Button("restore-uid","恢复原始显示","Restore original",false,ImVec2(w,0))) request(false);
    if(!valid) Note("请输入 1~10 位数字。","Enter 1~10 digits.");
    else if(settings.enabled) Note(status.applied?"已应用到右下角显示。":"等待 UID 界面刷新。",status.applied?"Applied to the bottom-right label.":"Waiting for the UID display to refresh.");
    Note("仅修改本地显示。","Changes the local display only."); EndCard();
}
bool NavButton(const char* id,const char* label,bool selected,ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button,selected?NavigationSelected:ImVec4(0,0,0,0));
    ImGui::PushStyleColor(ImGuiCol_Text,selected?Accent:ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    auto pos=ImGui::GetCursorScreenPos(); bool clicked=ImGui::Button((std::string(label)+"###"+id).c_str(),size);
    if(selected) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(pos.x+12,pos.y+size.y-4),ImVec2(pos.x+size.x-12,pos.y+size.y-2),ImGui::GetColorU32(Accent),1);
    ImGui::PopStyleColor(2); return clicked;
}

void DrawChionBrand(ImDrawList& draw, ImVec2 origin) {
    const auto point = [origin](float x, float y) { return ImVec2(origin.x+x, origin.y+y); };
    if(ui::FrogTexture) {
        draw.AddImageRounded(ui::FrogTexture, point(0,0), point(40,40), ImVec2(0,0), ImVec2(1,1),
            IM_COL32_WHITE, 9.f);
        draw.AddRect(point(0,0), point(40,40), IM_COL32(252,219,92,180), 9.f, 0, 1.f);
    } else {
        draw.AddRectFilled(point(0,0), point(40,40), IM_COL32(252,219,92,255), 9);
        draw.AddCircleFilled(point(20,20), 12.f, IM_COL32(60,45,10,255), 16);
    }
    draw.AddText(ImGui::GetFont(), 24.f, point(50,8), IM_COL32(252,219,92,255), ui::BrandName);
}
} // anonymous namespace
void DrawPanel(const char* renderer) {
    if(!preferencesLoaded) LoadPreferences();
    UpdateAutomationHotkeys();
    UpdateFpsPreference();
    (void)renderer; DrawEsp(); DrawCardEsp();
    auto viewport=ImGui::GetMainViewport();
    const bool showAutomation=preferences.showAutomationIndicator&&
        (automationHotkey||farPickupEnabled||collection.Settings().enabled);
    if(preferences.showFpsIndicator||showAutomation) {
        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x+10,viewport->Pos.y+10),ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(.88f); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(10,7));
        constexpr ImGuiWindowFlags hudFlags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings|
            ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoFocusOnAppearing;
        if(ImGui::Begin("FPS##PetitPlanetHUD",nullptr,hudFlags)) {
            if(preferences.showFpsIndicator) {
                ImGui::TextColored(Accent,"%.1f FPS",ImGui::GetIO().Framerate);
                if(fpsUnlockActive) { ImGui::SameLine(); ImGui::TextDisabled("%s",T("已解锁","Unlocked")); }
            }
            if(showAutomation) {
                bool active=farPickupEnabled||collection.Settings().enabled;
                ImGui::TextColored(active?Connected:ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled),"%s: %s  [%s]",T("自动化","Automation"),
                    active?T("开启","On"):T("关闭","Off"),HotkeyName(automationHotkey.load()).c_str());
            }
        }
        ImGui::End(); ImGui::PopStyleVar();
    }
    if(!menuVisible) { SavePreferences(); return; }
    ImVec2 maxSize(std::max(320.f,viewport->Size.x-32),std::max(300.f,viewport->Size.y-24));
    ImVec2 minSize(std::min(580.f,maxSize.x),std::min(500.f,maxSize.y));
    ImVec2 restoredSize(std::clamp(preferences.menuWidth,minSize.x,maxSize.x),
        std::clamp(preferences.menuHeight,minSize.y,maxSize.y));
    ImGui::SetNextWindowSizeConstraints(minSize,maxSize);
    ImGui::SetNextWindowSize(restoredSize,ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x+std::max(8.f,std::min(24.f,viewport->Size.x-restoredSize.x-8.f)),
        viewport->Pos.y+std::max(8.f,std::min(58.f,viewport->Size.y-restoredSize.y-8.f))),ImGuiCond_FirstUseEver);
    if(ImGui::Begin(ui::MenuWindowName,nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollbar)) {
        auto size=ImGui::GetWindowSize(),position=ImGui::GetWindowPos();
        ImVec2 fittedPosition(
            std::clamp(position.x,viewport->Pos.x+8,viewport->Pos.x+std::max(8.f,viewport->Size.x-size.x-8)),
            std::clamp(position.y,viewport->Pos.y+8,viewport->Pos.y+std::max(8.f,viewport->Size.y-size.y-8)));
        if(position.x!=fittedPosition.x||position.y!=fittedPosition.y) ImGui::SetWindowPos(fittedPosition);
        // Commit on release instead of writing the settings file on every drag
        // frame. FirstUseEver also restores the size after renderer recreation.
        if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            Remember(preferences.menuWidth,size.x);
            Remember(preferences.menuHeight,size.y);
        }
        auto s=state.Read(); bool alive=s.heartbeat&&GetTickCount64()-s.heartbeat<2000;
        auto header=ImGui::GetCursorScreenPos(); float y=ImGui::GetCursorPosY(),right=ImGui::GetWindowContentRegionMax().x;
        auto draw=ImGui::GetWindowDrawList();
        for(float gx=position.x+14; gx<position.x+size.x-10; gx+=36)
            draw->AddLine(ImVec2(gx,position.y+52),ImVec2(gx,position.y+size.y-10),IM_COL32(252,219,92,10));
        for(float gy=position.y+54; gy<position.y+size.y-10; gy+=36)
            draw->AddLine(ImVec2(position.x+10,gy),ImVec2(position.x+size.x-10,gy),IM_COL32(252,219,92,10));
        draw->AddLine(ImVec2(position.x+18,position.y+48),ImVec2(position.x+size.x-18,position.y+48),IM_COL32(252,219,92,70));
        DrawChionBrand(*draw,header);
        ImGui::SetCursorPos(ImVec2(right-161,y+2));
        if(NavButton("lang-zh","中文",ui::language==ui::Language::Chinese,ImVec2(54,30))) {
            ui::language=ui::Language::Chinese; Remember(preferences.english,false);
        }
        ImGui::SameLine(0,3);
        if(NavButton("lang-en","EN",ui::language==ui::Language::English,ImVec2(49,30))) {
            ui::language=ui::Language::English; Remember(preferences.english,true);
        }
        ImGui::SameLine(0,8); if(Button("close-menu","×","×",false,ImVec2(37,30))) menuVisible=false;
        ImGui::SetCursorPosY(y+52);
        constexpr int pageCount=int(ui::Page::Count);
        float navWidth=(ImGui::GetContentRegionAvail().x-8*(pageCount-1))/pageCount;
        for(int i=0;i<int(ui::Page::Count);++i) {
            if(i) ImGui::SameLine(0,8); ImGui::PushID(i); auto page=static_cast<ui::Page>(i);
            if(NavButton("page",ui::PageName(page),ui::page==page,ImVec2(navWidth,38))) ui::page=page;
            ImGui::PopID();
        }
        ImGui::Spacing();
        ImGui::PushID(int(ui::page));
        ImGui::BeginChild("page-content",ImVec2(0,-30),ImGuiChildFlags_None);
        switch(ui::page) {
        case ui::Page::General:DrawGeneral(s,alive);break;
        case ui::Page::Esp:DrawEspPage();break;
        case ui::Page::Collection:DrawCollectionPage();break;
        case ui::Page::Misc:DrawMiscPage();break;
        default:DrawAppearancePage();break;
        }
        ImGui::EndChild(); ImGui::PopID();
        auto p=ImGui::GetCursorScreenPos(); bool connected=s.runtimeReady&&alive;
        draw->AddCircleFilled(ImVec2(p.x+4,p.y+10),3,ImGui::GetColorU32(connected&&!saveFailed?Connected:Attention),12);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX()+15);
        const char* status=connected?T("已连接","Connected"):T("等待游戏","Waiting for game");
        if(saveFailed) status=T("保存失败，正在重试","Save failed, retrying");
        ImGui::TextDisabled("%s",status);
        if(!s.error.empty()) { ImGui::SameLine(); if(Button("retry-runtime","重新连接","Reconnect")) state.Push({Action::Retry}); }
        const char* footer=T("Insert  显示 / 隐藏","Insert  Show / hide");
        ImGui::SameLine(); ImGui::SetCursorPosX(right-ImGui::CalcTextSize(footer).x); ImGui::TextDisabled("%s",footer);
    }
    ImGui::End();
    SavePreferences();
}
} // namespace gm
