#pragma once
#include <atomic>
#include <mutex>
#include <string>

namespace gm {
// Ignore the little-planet entity load limit for planting / decoration / blueprint
// placement. Implemented by detouring the client-side limit checks.
// On by default: the detours only answer "no limit", and the card turns it off.
inline std::atomic<bool> ignoreLoadLimit{false};

struct LoadLimitStatus {
    bool attempted{};
    bool available{};     // every hook installed
    bool faulted{};
    unsigned hooks{};
    unsigned rewrites{};  // results forced back to success so far
    std::string status{"Not applied"};
    std::string error;
};

class SharedLoadLimit {
    std::mutex mutex_;
    LoadLimitStatus status_;
public:
    LoadLimitStatus Status() {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_;
    }
    void SetRuntime(bool attempted, bool available, bool faulted, unsigned hooks,
                    unsigned rewrites, std::string status, std::string error) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.attempted = attempted;
        status_.available = available;
        status_.faulted = faulted;
        status_.hooks = hooks;
        status_.rewrites = rewrites;
        status_.status = std::move(status);
        status_.error = std::move(error);
    }
    void AddRewrite() {
        std::lock_guard<std::mutex> lock(mutex_);
        ++status_.rewrites;
    }
};
inline SharedLoadLimit loadLimit;
}
