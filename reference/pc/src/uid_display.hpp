#pragma once
#include <string>
#include <mutex>
#include <cstdint>
namespace gm {
inline bool ValidDisplayUid(const std::string& value) {
    if(value.empty()||value.size()>20) return false;
    for(char c:value) if(c<'0'||c>'9') return false;
    return true;
}
inline std::u16string DisplayUidText(const std::string& value) {
    std::u16string text=u"UID: ";
    for(char c:value) text.push_back(static_cast<char16_t>(c));
    return text;
}
struct UidDisplaySettings { bool enabled{}; std::string digits{"100000001"}; };
struct UidDisplayStatus {
    bool available{},applied{}; uint64_t observed{}; unsigned writes{},restores{};
    std::string message{"Waiting for UID display bindings"};
};
class SharedUidDisplay {
    std::mutex mutex_; UidDisplaySettings settings_; UidDisplayStatus status_;
public:
    UidDisplaySettings Settings() { std::lock_guard<std::mutex> lock(mutex_); return settings_; }
    UidDisplayStatus Status() { std::lock_guard<std::mutex> lock(mutex_); return status_; }
    bool Request(bool enabled,const std::string& digits) {
        if(enabled&&!ValidDisplayUid(digits)) return false;
        std::lock_guard<std::mutex> lock(mutex_); settings_.enabled=enabled;
        if(ValidDisplayUid(digits)) settings_.digits=digits;
        return true;
    }
    void Report(const UidDisplayStatus& status) { std::lock_guard<std::mutex> lock(mutex_); status_=status; }
};
inline SharedUidDisplay uidDisplay;
struct UidDisplayRecord { bool restorePending{}; uint64_t retryAt{}; };
enum class UidDisplayResult { Idle,Applied,Restored,Failed,Invalid };
template<class Write,class Restore>
UidDisplayResult DriveUidDisplay(UidDisplayRecord& record,uint64_t now,const UidDisplaySettings& settings,
    const std::u16string& current,Write write,Restore restore) {
    if(now<record.retryAt) return UidDisplayResult::Idle;
    if(!settings.enabled) {
        if(!record.restorePending) return UidDisplayResult::Idle;
        if(!restore()) { record.retryAt=now+1000; return UidDisplayResult::Failed; }
        record={}; return UidDisplayResult::Restored;
    }
    if(!ValidDisplayUid(settings.digits)) return UidDisplayResult::Invalid;
    auto desired=DisplayUidText(settings.digits);
    if(desired==current) return UidDisplayResult::Idle;
    // A setter can mutate before failing; retain responsibility to restore.
    record.restorePending=true;
    if(!write(desired)) { record.retryAt=now+1000; return UidDisplayResult::Failed; }
    record.retryAt=0; return UidDisplayResult::Applied;
}
}
