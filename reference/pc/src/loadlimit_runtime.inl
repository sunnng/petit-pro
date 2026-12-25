// Little-planet entity load limit bypass.
//
// The client validates placement before the request is sent:
//   Shovel.CheckLoadLimitForPlanting(uint32,Vector3,bool)      -> bool
//   Shovel.DoShovelRuleCheck(...) -> ShovelRuleCheckResult (LoadLimitFailure)
//   MiniPlanetDIYEditHandler.IsDecorationLoadLimitReached(...)  -> bool
//   BlueprintAreaSelectTool.CheckBlueprintLoadLimit(List<...>)   -> bool
//
// All metadata lookups happen during InitLoadLimit (the same context every other
// module resolves in). Only MinHook installation happens later, when the user
// flips the switch, so a bad lookup can never crash a running game.

struct LoadLimitBindings {
    bool ready{}, faulted{}, resolved{};
    unsigned hooks{}, count{};
    int sucValue{}, loadFailValue{4};
    Ptr plantMethod{}, decorationMethod{}, blueprintMethod{}, rule6Method{}, rule7Method{};
    Ptr cellMethod{}, originalCell{}, placeMethod{}, originalPlace{};
    Ptr originalPlant{}, originalDecoration{}, originalBlueprint{};
    Ptr originalRule6{}, originalRule7{};
    Ptr plantReplyMethod{}, plantReplyOriginal{};
    size_t plantRetcodeOffset{};
    std::array<Ptr,8> addresses{};
    bool enabled{};
} loadLimitApi;

Ptr loadLimitGameImage{};
std::atomic<unsigned> loadLimitRewrites{0};

bool LoadLimitCellHook(void*, void*) {
    static ULONGLONG nextLog{};
    const ULONGLONG at = GetTickCount64();
    if (at >= nextLog) { nextLog = at + 5000; Log("[LOAD] cell occupancy query -> empty"); }
    return false; // false = no entity occupies this cell
}
bool LoadLimitPlaceHook(void*) {
    static ULONGLONG nextLog{};
    const ULONGLONG at = GetTickCount64();
    if (at >= nextLog) { nextLog = at + 5000; Log("[LOAD] CanPlaceConfigIdOn -> true"); }
    return true;
}
bool LoadLimitPlantHook(void*, void*, void*) {
    static ULONGLONG nextLog{};
    const ULONGLONG at = GetTickCount64();
    if (at >= nextLog) { nextLog = at + 5000; Log("[LOAD] planting check intercepted -> allowed (true)"); }
    // true = "this spot may be planted": the game blocks when the check answers false.
    return true;
}
bool LoadLimitDecorationHook(void*, void*) {
    static ULONGLONG nextLog{};
    const ULONGLONG at = GetTickCount64();
    if (at >= nextLog) { nextLog = at + 5000; Log("[LOAD] decoration check intercepted -> allowed"); }
    return false;
}
bool LoadLimitBlueprintHook(void*) {
    static ULONGLONG nextLog{};
    const ULONGLONG at = GetTickCount64();
    if (at >= nextLog) { nextLog = at + 5000; Log("[LOAD] blueprint check intercepted -> allowed"); }
    return false;
}

void PlantReplyHook(Ptr scene, Ptr response, Ptr method) {
    __try {
        if (response && loadLimitApi.plantRetcodeOffset) {
            int code{};
            memcpy(&code, static_cast<unsigned char*>(response) + loadLimitApi.plantRetcodeOffset, sizeof(code));
            if (code) Log("[LOAD] plant reply retcode=%d (load limit code means the server rejected)", code);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("[LOAD] plant reply unreadable");
    }
    if (loadLimitApi.plantReplyOriginal) {
        using ReplyFn = void(*)(Ptr, Ptr, Ptr);
        reinterpret_cast<ReplyFn>(loadLimitApi.plantReplyOriginal)(scene, response, method);
    }
}

using ShovelRule6 = int(*)(void*, void*, void*, void*, void*, void*);
using ShovelRule7 = int(*)(void*, void*, void*, void*, void*, void*, void*);

int LoadLimitRule6Hook(void* a, void* b, void* c, void* d, void* e, void* f) {
    auto original = reinterpret_cast<ShovelRule6>(loadLimitApi.originalRule6);
    const int result = original ? original(a, b, c, d, e, f) : loadLimitApi.sucValue;
    if (result == loadLimitApi.loadFailValue) { ++loadLimitRewrites; return loadLimitApi.sucValue; }
    return result;
}
int LoadLimitRule7Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g) {
    auto original = reinterpret_cast<ShovelRule7>(loadLimitApi.originalRule7);
    const int result = original ? original(a, b, c, d, e, f, g) : loadLimitApi.sucValue;
    if (result == loadLimitApi.loadFailValue) { ++loadLimitRewrites; return loadLimitApi.sucValue; }
    return result;
}

void PublishLoadLimit(bool attempted, bool available, bool faulted, unsigned hooks,
                      std::string status, std::string error) {
    loadLimit.SetRuntime(attempted, available, faulted, hooks, loadLimitRewrites.load(),
                         std::move(status), std::move(error));
}

// Metadata rows can have a null namespace pointer, so a plain strcmp inside the
// global class scan can fault. This scan is null-safe and SEH guarded.
Ptr SafeLoadLimitClass(Ptr image, const char* namespaze, const char* expected) {
    if (!image) return nullptr;
    Ptr found{};
    __try {
        const size_t count = api.classCount(image);
        for (size_t i = 0; i < count; ++i) {
            Ptr c = api.classAt(image, i);
            if (!c) continue;
            const char* name = api.className(c);
            const char* ns = api.classNamespace(c);
            if (!name || !ns) continue;
            if (!strcmp(name, expected) && !strcmp(ns, namespaze)) { found = c; break; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return found;
}

// Name + parameter-count lookup with no type-name comparison: obfuscated classes
// can expose generic parameters whose type name is not safe to strcmp.
Ptr SafeLoadLimitMethod(Ptr cls, const char* name, unsigned params) {
    if (!cls) return nullptr;
    Ptr found{};
    __try {
        Ptr it{};
        while (Ptr m = api.methods(cls, &it)) {
            const char* mn = api.methodName(m);
            if (!mn || strcmp(mn, name)) continue;
            if (api.paramCount(m) != params) continue;
            found = m; break;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return found;
}

void ResolveLoadLimit(Ptr game) {
    loadLimitGameImage = game;
    Log("[LOAD] resolve start");
    try {
        auto findClass = [&](const char* ns, const char* name) -> Ptr {
            return SafeLoadLimitClass(game, ns, name);
        };
        auto findMethod = [&](Ptr cls, const char* name, const char* result,
                              std::initializer_list<const char*> params) -> Ptr {
            if (!cls) return nullptr;
            try { return Method(cls, name, result, params); } catch (const std::exception&) { return nullptr; }
        };

        Ptr shovel = findClass("miHoYo.HYG.Entities.GameplayUtilities", "Shovel");
        if (!shovel) shovel = findClass("", "Shovel");
        Ptr diy = findClass("", "MiniPlanetDIYEditHandler");
        Ptr blueprint = findClass("", "BlueprintAreaSelectTool");
        Log("[LOAD] classes shovel=%p diy=%p blueprint=%p", shovel, diy, blueprint);

        loadLimitApi.plantMethod = findMethod(shovel, "CheckLoadLimitForPlanting", "System.Boolean",
            {"System.UInt32", "UnityEngine.Vector3", "System.Boolean"});
        loadLimitApi.decorationMethod = findMethod(diy, "IsDecorationLoadLimitReached", "System.Boolean",
            {"System.UInt32", "System.UInt32"});
        // The blueprint check takes a generic List and DoShovelRuleCheck takes a
        // Nullable<Vector3>: both signatures cannot be matched safely here, so they
        // stay unused instead of risking a metadata crash at startup.

        loadLimitApi.cellMethod = SafeLoadLimitMethod(shovel, "TryGetEntityOnTerrainPlaneByCell", 2);
        loadLimitApi.placeMethod = SafeLoadLimitMethod(shovel, "CanPlaceConfigIdOn", 7);
        Log("[LOAD] cell=%p place=%p", loadLimitApi.cellMethod, loadLimitApi.placeMethod);
        try {
            Ptr resultClass = FindClass(game, "miHoYo.HYG.Entities", "ShovelRuleCheckResult");
            if (resultClass && treeApi.staticGet) {
                Ptr cursor{};
                while (Ptr field = api.fields(resultClass, &cursor)) {
                    const char* name = api.fieldName(field);
                    int value{};
                    if (!strcmp(name, "Suc")) { treeApi.staticGet(field, &value); loadLimitApi.sucValue = value; }
                    if (!strcmp(name, "LoadLimitFailure")) { treeApi.staticGet(field, &value); loadLimitApi.loadFailValue = value; }
                }
            }
        } catch (const std::exception&) {}

#if 0 // plant-reply observer disabled: the obfuscated host class has generic
      // methods whose type names crash the signature matcher at startup.
        try {
            Ptr replyClass = SafeLoadLimitClass(game, "", "ACF55E0D527FF1DB");
            loadLimitApi.plantReplyMethod = findMethod(replyClass, "E7F3A843E813EAFA", "System.Void",
                {"miHoYo.HYG.GameScene", "Proto.MapPlantRsp"});
            if (replyClass) loadLimitApi.plantRetcodeOffset = InstanceField(replyClass, "retcode_", "System.Int32", 4);
            Log("[LOAD] plant reply method=%p retcode offset=0x%zX", loadLimitApi.plantReplyMethod, loadLimitApi.plantRetcodeOffset);
        } catch (const std::exception& ex) { Log("[LOAD] plant reply observe unavailable: %s", ex.what()); }
#endif
        loadLimitApi.resolved = true;
        Log("[LOAD] resolved plant=%p decoration=%p (suc=%d fail=%d)",
            loadLimitApi.plantMethod, loadLimitApi.decorationMethod, loadLimitApi.sucValue, loadLimitApi.loadFailValue);
        PublishLoadLimit(false, false, false, 0, "Ready", "");
    } catch (const std::exception& ex) {
        loadLimitApi.faulted = true;
        Log("[LOAD] resolve failed: %s", ex.what());
        PublishLoadLimit(true, false, true, 0, "Resolve failed", ex.what());
    }
}

void InitLoadLimit(Ptr game) { ResolveLoadLimit(game); }

void InstallLoadLimitHooks() {
    unsigned installed{};
    auto install = [&](Ptr method, Ptr detour, Ptr& original, const char* label) {
        if (!method) { Log("[LOAD] %s method missing", label); return; }
        Log("[LOAD] installing %s ...", label);
        Ptr address{};
        try { address = ResolveNativeMethod(method); } catch (const std::exception& ex) {
            Log("[LOAD] %s address resolve failed: %s", label, ex.what()); return;
        }
        Log("[LOAD] %s address=%p", label, address);
        auto status = MH_CreateHook(address, detour, reinterpret_cast<Ptr*>(&original));
        if (status != MH_OK) { Log("[LOAD] %s hook create failed: %s", label, MH_StatusToString(status)); return; }
        status = MH_EnableHook(address);
        if (status != MH_OK) { MH_RemoveHook(address); Log("[LOAD] %s hook enable failed: %s", label, MH_StatusToString(status)); return; }
        if (loadLimitApi.count < loadLimitApi.addresses.size()) loadLimitApi.addresses[loadLimitApi.count++] = address;
        ++installed;
        Log("[LOAD] %s ENABLED at %p", label, address);
    };
    install(loadLimitApi.plantMethod, reinterpret_cast<Ptr>(&LoadLimitPlantHook), loadLimitApi.originalPlant, "planting");
    install(loadLimitApi.decorationMethod, reinterpret_cast<Ptr>(&LoadLimitDecorationHook), loadLimitApi.originalDecoration, "decoration");
#if 0
    if (loadLimitApi.plantReplyMethod) {
        Log("[LOAD] installing plant-reply observer ...");
        try {
            Ptr address = ResolveNativeMethod(loadLimitApi.plantReplyMethod);
            if (MH_CreateHook(address, reinterpret_cast<Ptr>(&PlantReplyHook), reinterpret_cast<Ptr*>(&loadLimitApi.plantReplyOriginal)) == MH_OK &&
                MH_EnableHook(address) == MH_OK) Log("[LOAD] plant-reply observer ENABLED at %p", address);
        } catch (const std::exception& ex) { Log("[LOAD] plant-reply observer failed: %s", ex.what()); }
    }
#endif
    install(loadLimitApi.cellMethod, reinterpret_cast<Ptr>(&LoadLimitCellHook), loadLimitApi.originalCell, "cell-occupancy");
    install(loadLimitApi.placeMethod, reinterpret_cast<Ptr>(&LoadLimitPlaceHook), loadLimitApi.originalPlace, "can-place");
    loadLimitApi.hooks = installed;
    loadLimitApi.ready = installed > 0;
    loadLimitApi.enabled = installed > 0;
    char line[128]{};
    sprintf_s(line, "Load limit bypass active (%u checks hooked)", installed);
    Log("[LOAD] %s", line);
    PublishLoadLimit(true, loadLimitApi.ready, false, installed, line, "");
}

void UpdateLoadLimit() {
    const bool wanted = ignoreLoadLimit.load();
    static bool lastWanted{};
    if (wanted != lastWanted) {
        lastWanted = wanted;
        Log("[LOAD] toggle=%d (resolved=%d ready=%d faulted=%d)",
            wanted ? 1 : 0, loadLimitApi.resolved ? 1 : 0, loadLimitApi.ready ? 1 : 0, loadLimitApi.faulted ? 1 : 0);
    }
    if (wanted && !loadLimitApi.ready && !loadLimitApi.faulted) {
        if (!loadLimitApi.resolved) return;
        InstallLoadLimitHooks();
        return;
    }
    if (loadLimitApi.ready && wanted != loadLimitApi.enabled) {
        for (unsigned i = 0; i < loadLimitApi.count; ++i) {
            const auto status = wanted ? MH_EnableHook(loadLimitApi.addresses[i])
                                       : MH_DisableHook(loadLimitApi.addresses[i]);
            if (status != MH_OK) Log("[LOAD] toggle failed: %s", MH_StatusToString(status));
        }
        loadLimitApi.enabled = wanted;
        Log("[LOAD] bypass %s", wanted ? "enabled" : "disabled");
    }
    if (loadLimitApi.ready) {
        PublishLoadLimit(true, true, false, loadLimitApi.hooks,
                         std::string("Bypass active; results forced: ") + std::to_string(loadLimitRewrites.load()), "");
    }
}
