#pragma once
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace gm {

// A wearable entry from the game's BOutfitsCfg table. Only the fields needed to
// build a browsable local list are retained; no managed object is referenced.
struct OutfitEntry {
    uint32_t id{};
    uint32_t setId{};
    std::string name;
    uint8_t kind{};   // 0 = clothing, 1 = hairstyle/colour, 2 = eyes style/colour, 3 = other
};

struct OutfitRestorePlan {
    std::vector<uint32_t> takeOff;
    std::vector<uint32_t> putOn;
};

inline bool ValidOutfitId(uint32_t id) { return id != 0; }

// Editing draft: empty or up to 10 decimal digits (leading zeros allowed while
// typing). ParseOutfitId performs the stricter non-zero conversion.
inline bool OutfitIdText(const std::string& text) {
    if (text.size() > 10) return false;
    for (char c : text) if (c < '0' || c > '9') return false;
    return true;
}

// Saved outfit set: "id,id,id|hair|eyes" - digits and the two separators only.
inline bool OutfitPresetText(const std::string& text) {
    if (text.size() > 512) return false;
    for (char c : text)
        if (!((c >= '0' && c <= '9') || c == ',' || c == '|')) return false;
    return true;
}

// Manual input uses the same decimal form shown in the list. Zero and values
// above UInt32 are rejected instead of truncated.
inline bool ParseOutfitId(const std::string& text, uint32_t& id) {
    id = 0;
    if (text.empty() || text.size() > 10) return false;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + unsigned(c - '0');
        if (value > 0xFFFFFFFFull) return false;
    }
    if (!value) return false;
    id = static_cast<uint32_t>(value);
    return true;
}

// Search matches the displayed name and the decimal config id. UTF-8 names are
// compared byte-wise after ASCII case folding; Chinese text is unaffected.
inline bool OutfitMatches(const OutfitEntry& entry, const std::string& query) {
    if (query.empty()) return true;
    std::string lowerQuery = query;
    for (char& c : lowerQuery) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    std::string lowerName = entry.name;
    for (char& c : lowerName) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (lowerName.find(lowerQuery) != std::string::npos) return true;
    return std::to_string(entry.id).find(query) != std::string::npos;
}

inline bool WearingOutfit(const std::vector<uint32_t>& worn, uint32_t id) {
    return std::find(worn.begin(), worn.end(), id) != worn.end();
}

// Restore = remove every currently worn id that was not present in the captured
// original list, then put every original id back. The game's own PutOnCloth
// replaces conflicting parts, so putting the full original list back is safe.
inline OutfitRestorePlan BuildOutfitRestorePlan(const std::vector<uint32_t>& original,
    const std::vector<uint32_t>& current) {
    OutfitRestorePlan plan;
    for (uint32_t id : current) {
        if (!ValidOutfitId(id) || WearingOutfit(original, id) || WearingOutfit(plan.takeOff, id)) continue;
        plan.takeOff.push_back(id);
    }
    for (uint32_t id : original) {
        if (!ValidOutfitId(id) || WearingOutfit(plan.putOn, id)) continue;
        plan.putOn.push_back(id);
    }
    return plan;
}

inline std::string OutfitLabel(const OutfitEntry& entry) {
    if (entry.name.empty()) return "ID " + std::to_string(entry.id);
    return entry.name + " (" + std::to_string(entry.id) + ")";
}

// BOutfitsCfg.name is normally localized, but some rows use an internal key.
// Only then is the shared BIdCfg.name lookup attempted (one extra call per row).
inline bool OutfitNameLooksInternal(const std::string& name) {
    if (name.empty()) return true;
    if (name.find(' ') != std::string::npos) return false;
    bool digit = false;
    for (unsigned char c : name) {
        if (c >= 0x80) return false;
        if (c >= '0' && c <= '9') digit = true;
    }
    if (name.find('_') != std::string::npos) return true;
    return digit;
}

struct OutfitStatus {
    bool initialized{};     // outfit bindings were attempted on demand
    bool available{};       // outfit runtime resolved
    bool faulted{};         // native access fault; feature stopped
    bool catalogAvailable{};// local config table resolved
    bool catalogLoading{};
    bool catalogReady{};
    bool applied{};         // custom outfit confirmed as worn
    bool originalCaptured{};// original clothes snapshot retained this session
    uint32_t appliedId{};
    uint32_t catalogLoaded{};
    uint32_t catalogTotal{};
    uint32_t lookedUpId{};
    std::string lookedUpName;
    bool nameFound{};
    std::vector<uint32_t> worn;
    uint32_t wornHair{};    // currently equipped HairStyle style id
    uint32_t wornEyes{};    // currently equipped EyesStyle style id
    std::string message;
    std::string catalogError;
    uint64_t observed{};
};

// Cross-thread hand-off: the runtime publishes native state/catalog snapshots,
// the render thread copies them without touching managed memory.
class SharedOutfits {
    std::mutex mutex_;
    OutfitStatus status_;
    std::vector<OutfitEntry> catalog_;
    uint64_t catalogVersion_{};
    bool catalogRequested_{};
    std::string setApply_{};
public:
    OutfitStatus Status() {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_;
    }
    // The catalog is never read automatically. The render thread only posts a
    // request; the runtime thread performs the managed calls.
    void RequestCatalog() {
        std::lock_guard<std::mutex> lock(mutex_);
        catalogRequested_ = true;
    }
    bool TakeCatalogRequest() {
        std::lock_guard<std::mutex> lock(mutex_);
        bool requested = catalogRequested_;
        catalogRequested_ = false;
        return requested;
    }
    // Outfit presets: the render thread posts "id,id,id|hair|eyes" and the runtime
    // thread performs the managed calls, exactly like the catalog request.
    void RequestSetApply(std::string csv) {
        std::lock_guard<std::mutex> lock(mutex_);
        setApply_=std::move(csv);
    }
    bool TakeSetApply(std::string& csv) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(setApply_.empty()) return false;
        csv.swap(setApply_);
        setApply_.clear();
        return true;
    }
    void SetRuntime(bool initialized, bool available, bool faulted, bool applied,
        uint32_t appliedId, bool originalCaptured, std::vector<uint32_t> worn,
        uint32_t wornHair, uint32_t wornEyes,
        std::string message, uint64_t observed) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.initialized = initialized;
        status_.available = available;
        status_.faulted = faulted;
        status_.applied = applied;
        status_.appliedId = appliedId;
        status_.originalCaptured = originalCaptured;
        status_.worn = std::move(worn);
        status_.wornHair = wornHair;
        status_.wornEyes = wornEyes;
        status_.message = std::move(message);
        status_.observed = observed;
    }
    void SetCatalog(bool available, bool loading, bool ready, uint32_t loaded, uint32_t total,
        std::string error) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.catalogAvailable = available;
        status_.catalogLoading = loading;
        status_.catalogReady = ready;
        status_.catalogLoaded = loaded;
        status_.catalogTotal = total;
        status_.catalogError = std::move(error);
    }
    void PublishCatalog(std::vector<OutfitEntry> entries) {
        std::lock_guard<std::mutex> lock(mutex_);
        catalog_ = std::move(entries);
        ++catalogVersion_;
        status_.catalogAvailable = true;
        status_.catalogLoading = false;
        status_.catalogReady = true;
        status_.catalogLoaded = static_cast<uint32_t>(catalog_.size());
        status_.catalogTotal = status_.catalogLoaded;
        status_.catalogError.clear();
    }
    // Copies the immutable catalog only when it changed since the last call.
    bool CopyCatalog(uint64_t& seenVersion, std::vector<OutfitEntry>& out) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (catalogVersion_ == seenVersion) return false;
        out = catalog_;
        seenVersion = catalogVersion_;
        return true;
    }
    // By-id localized name lookup (uses the same Excel table, O(1) per row).
    void RequestNameLookup(uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        nameRequested_ = true;
        nameRequestId_ = id;
    }
    bool TakeNameLookup(uint32_t& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!nameRequested_) return false;
        id = nameRequestId_;
        nameRequested_ = false;
        return true;
    }
    void SetNameLookup(uint32_t id, std::string name, bool found) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.lookedUpId = id;
        status_.lookedUpName = std::move(name);
        status_.nameFound = found;
    }
private:
    bool nameRequested_{};
    uint32_t nameRequestId_{};
};

inline SharedOutfits outfits;

} // namespace gm
