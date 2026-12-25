#pragma once
#include <stdexcept>

namespace gm {
struct FrameLimits { int target{}, vsync{}; };

// Main-thread only. Keep the original settings until restoration succeeds,
// including when only one setter succeeds or the game rewrites its settings.
class FpsUnlocker {
    bool requested_{}, captured_{};
    FrameLimits original_{};
public:
    void Request(bool enabled) { requested_=enabled; }
    bool Requested() const { return requested_; }
    bool Restoring() const { return !requested_&&captured_; }
    template<class Read,class SetTarget,class SetVSync>
    FrameLimits Update(Read read,SetTarget target,SetVSync vsync) {
        FrameLimits current=read();
        if(requested_&&!captured_) { original_=current; captured_=true; }
        if(!captured_) return current;
        const FrameLimits desired=requested_?FrameLimits{-1,0}:original_;
        bool changed=false;
        if(current.vsync!=desired.vsync) { vsync(desired.vsync); changed=true; }
        if(current.target!=desired.target) { target(desired.target); changed=true; }
        if(changed) current=read();
        if(current.target!=desired.target||current.vsync!=desired.vsync)
            throw std::runtime_error("FPS settings readback mismatch; retrying on main thread");
        if(!requested_) captured_=false;
        return current;
    }
};
}
