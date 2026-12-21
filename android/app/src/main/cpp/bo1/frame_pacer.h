// Frame limiter / pacer for the Android platform layer.
//
// Deadline based: each frame gets a slot of 1/fps seconds measured from the previous deadline (not from "now"),
// so a long frame is followed by a short wait instead of drifting. If the app falls more than one whole frame
// behind, the schedule is reset instead of "catching up" with a burst of unthrottled frames.
// The clock and the sleep function are injectable so the logic can be unit-tested on a host machine.
#pragma once

#include <cstdint>

namespace bo1 {

class FramePacer {
public:
    using NowFn = int64_t (*)();            // monotonic nanoseconds
    using SleepFn = void (*)(int64_t ns);   // sleep for at least ns (may overshoot)

    explicit FramePacer(NowFn now = nullptr, SleepFn sleepFn = nullptr);

    // 0 (or less) = unlimited. Values above 1000 are clamped.
    void setTargetFps(int fps);
    int targetFps() const { return fps_; }

    // Time (ns) before a deadline at which sleeping stops and the pacer spins, to avoid oversleeping.
    void setSpinMarginNs(int64_t ns) { spinMarginNs_ = ns < 0 ? 0 : ns; }

    // Call once per frame, right after presenting. Blocks until the next frame slot.
    // Returns the duration in ns of the frame that just finished (since the previous call).
    int64_t endFrame();

    // Forget the schedule (call after a pause/resume or a loading screen).
    void reset();

    struct Stats {
        int64_t frames = 0;
        double avgFrameMs = 0.0;   // average over all measured frames
        double worstFrameMs = 0.0;
        int64_t slowFrames = 0;    // frames that took more than 1.5x the target period
    };
    Stats stats() const { return stats_; }

    static int64_t systemNowNs();
    static void systemSleepNs(int64_t ns);

private:
    NowFn now_;
    SleepFn sleep_;
    int fps_ = 0;
    int64_t periodNs_ = 0;
    int64_t spinMarginNs_ = 300000;  // 0.3 ms
    int64_t lastEnd_ = 0;
    int64_t nextDeadline_ = 0;
    bool started_ = false;
    Stats stats_;
};

}  // namespace bo1
