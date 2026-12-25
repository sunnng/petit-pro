#pragma once
#include "common.hpp"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace gm::ui {

struct MenuPreferences {
    bool english{}, unlockFps{};
    bool showFpsIndicator{true};
    bool showAutomationIndicator{true};
    float menuWidth{700.f}, menuHeight{650.f};
    float scale{1.f};
    Vec3 target{};
    EspSettings esp{};
    bool collecting{}, switchTools{}, eatFood{};
    unsigned collectionMode{};
    CollectSettings nearby{};
    float areaRadius{30.f};
    unsigned areaMask{FarMaterialMask | FarFlowerMask | FarTreeMask};
    bool fishing{}, instantCatch{true};
    bool zeroGravity{}, flight{};
    bool autoDialogue{}, skipDialogue{};
    bool unlimitedBuildZoom{};
    bool cardEsp{};
    CookSettings cook{};
    unsigned biteDelay{100};
    std::string uidDraft{"100000001"};
    UidDisplaySettings uid{};
    uint32_t outfitId{};
    std::string outfitManual{};
    // Saved outfit sets: "id,id,id|hair|eyes" (max 4 slots).
    std::array<std::string,4> outfitPresets{};
    // Menu toggle hotkey: a Win32 virtual-key code (default VK_INSERT).
    unsigned menuHotkey{0x2D};
    unsigned automationHotkey{VK_F6}; // 0 disables the binding.
    unsigned autoDropHotkey{};
    unsigned autoDropIntervalMs{AutoDropIntervalMinMs};
    // Manual correction for the saved set's hair / eye style ids (0 = use the read value).
    unsigned presetHair{}, presetEyes{};
    // Persisted so the bypass survives a restart.
    bool ignoreLoadLimit{true};

    template<class Preferences, class Field>
    static void Fields(Preferences& p, Field field) {
        field("language_english", p.english, false, true);
        field("menu_hotkey", p.menuHotkey, 1u, 255u);
        field("automation_hotkey", p.automationHotkey, 0u, 254u);
        field("auto_drop_hotkey", p.autoDropHotkey, 0u, 254u);
        field("auto_drop_interval_ms", p.autoDropIntervalMs, AutoDropIntervalMinMs, AutoDropIntervalMaxMs);
        field("preset_hair", p.presetHair, 0u, 0xFFFFFFFFu);
        field("preset_eyes", p.presetEyes, 0u, 0xFFFFFFFFu);
        field("ignore_load_limit", p.ignoreLoadLimit, false, true);
        field("unlock_fps", p.unlockFps, false, true);
        field("show_fps_indicator", p.showFpsIndicator, false, true);
        field("show_automation_indicator", p.showAutomationIndicator, false, true);
        field("menu_width", p.menuWidth, 320.f, 16384.f);
        field("menu_height", p.menuHeight, 300.f, 16384.f);
        field("time_scale", p.scale, 0.f, 10.f);
        field("target_x", p.target.x, -1000000.f, 1000000.f);
        field("target_y", p.target.y, -1000000.f, 1000000.f);
        field("target_z", p.target.z, -1000000.f, 1000000.f);
        field("esp_mask", p.esp.mask, 0u, EspAll);
        field("esp_distance", p.esp.maxDistance, 25.f, 1000.f);
        field("esp_height", p.esp.anchorHeight, -2.f, 3.f);
        field("esp_names", p.esp.names, false, true);
        field("esp_distances", p.esp.distances, false, true);
        field("collection_enabled", p.collecting, false, true);
        field("collection_mode", p.collectionMode, 0u, 1u);
        field("collection_interval", p.nearby.intervalMs, 0u, 3000u);
        field("nearby_radius", p.nearby.radius, 1.f, NearbyAutomationMaxRadius);
        field("nearby_mask", p.nearby.mask, 0u, CollectAll);
        field("area_radius", p.areaRadius, 1.f, AreaAutomationMaxRadius);
        field("area_mask", p.areaMask, 0u, CollectAll);
        field("switch_tools", p.switchTools, false, true);
        field("eat_food", p.eatFood, false, true);
        field("fishing_enabled", p.fishing, false, true);
        field("zero_gravity", p.zeroGravity, false, true);
        field("flight_enabled", p.flight, false, true);
        field("auto_dialogue", p.autoDialogue, false, true);
        field("skip_dialogue", p.skipDialogue, false, true);
        field("unlimited_build_zoom", p.unlimitedBuildZoom, false, true);
        field("card_esp_enabled", p.cardEsp, false, true);
        field("cook_ingredient_1", p.cook.ingredient1, 0u, 0xFFFFFFFFu);
        field("cook_ingredient_2", p.cook.ingredient2, 0u, 0xFFFFFFFFu);
        field("cook_ware", p.cook.ware, 0u, 0xFFFFFFFFu);
        field("cook_target", p.cook.target, 1u, 9999u);
        field("cook_recipe", p.cook.recipe, 0u, 0xFFFFFFFFu);
        field("instant_catch", p.instantCatch, false, true);
        field("bite_delay", p.biteDelay, 0u, 500u);
        field("uid_enabled", p.uid.enabled, false, true);
        field("outfit_id", p.outfitId, 0u, 0xFFFFFFFFu);
    }
};

inline std::filesystem::path MenuPreferencesPath() {
    wchar_t local[32768]{};
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)));
    if (!length || length >= std::size(local)) return {};
    return std::filesystem::path(local) / L"ཁྱོད་ཀྱི་སྲུང་སྐྱོབ" / L"menu-settings.ini";
}

inline bool ReadMenuPreferences(const std::filesystem::path& path, MenuPreferences& preferences) {
    std::error_code error;
    if (std::filesystem::file_size(path, error) > 16384 || error) return false;
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file, line) || line != "[ཁྱོད་ཀྱི་སྲུང་སྐྱོབ v1]") return false;
    auto loaded = preferences;
    while (std::getline(file, line)) {
        const auto equal = line.find('=');
        if (equal == std::string::npos) continue;
        const auto key = line.substr(0, equal);
        const auto value = line.substr(equal + 1);
        if (key == "uid_draft" && (value.empty() || ValidDisplayUid(value))) loaded.uidDraft = value;
        if (key == "uid_value" && ValidDisplayUid(value)) loaded.uid.digits = value;
        if (key == "outfit_manual" && OutfitIdText(value)) loaded.outfitManual = value;
        if (key.rfind("outfit_preset", 0) == 0 && key.size() == 14) {
            const int slot = key[13] - '1';
            if (slot >= 0 && slot < 4 && OutfitPresetText(value)) loaded.outfitPresets[size_t(slot)] = value;
        }
        MenuPreferences::Fields(loaded, [&](const char* name, auto& destination, auto minimum, auto maximum) {
            if (key != name) return;
            std::istringstream input(value);
            input.imbue(std::locale::classic());
            decltype(minimum) number{};
            if (input >> number && input.eof() && number >= minimum && number <= maximum) destination = number;
        });
    }
    if (!file.eof()) return false;
    preferences = std::move(loaded);
    return true;
}

inline bool WriteMenuPreferences(const std::filesystem::path& path, const MenuPreferences& preferences) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    auto temporary = path;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    file.imbue(std::locale::classic());
    file << "[ཁྱོད་ཀྱི་སྲུང་སྐྱོབ v1]\n" << std::setprecision(std::numeric_limits<float>::max_digits10);
    MenuPreferences::Fields(preferences, [&](const char* name, auto value, auto, auto) {
        file << name << '=' << value << '\n';
    });
    file << "uid_draft=" << preferences.uidDraft << "\nuid_value=" << preferences.uid.digits << '\n';
    file << "outfit_manual=" << preferences.outfitManual << '\n';
    for (size_t slot = 0; slot < preferences.outfitPresets.size(); ++slot)
        file << "outfit_preset" << (slot + 1) << '=' << preferences.outfitPresets[slot] << '\n';
    file.close();
    if (file && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    std::filesystem::remove(temporary, error);
    return false;
}

} // namespace gm::ui
