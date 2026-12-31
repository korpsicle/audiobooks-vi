// Playback speed: 0 to 3.0x in steps of 0.1, kept as whole tenths so no step is ever rounded away.
// 0 is a pause. It remembers the speed before it, and resuming goes back to that.
#pragma once

#include <algorithm>
#include <string>

namespace abvi {

class Speed {
public:
    static constexpr int kMin = 0, kMax = 30, kNormal = 10;

    int tenths() const { return now_; }
    int resume_tenths() const { return last_; } // what playing again goes back to, never 0
    bool paused() const { return now_ == 0; }

    void set(int tenths)
    {
        now_ = std::clamp(tenths, kMin, kMax);
        if (now_ > 0) last_ = now_;
    }
    void step(int by) { set(now_ + by); }
    void pause() { now_ = 0; }
    void resume() { now_ = last_; }

    std::string label() const { return std::to_string(now_ / 10) + "." + std::to_string(now_ % 10) + "x"; }

private:
    int now_ = kNormal, last_ = kNormal;
};

} // namespace abvi
