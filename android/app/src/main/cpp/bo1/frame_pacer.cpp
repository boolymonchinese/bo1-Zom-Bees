#include "frame_pacer.h"

#include <ctime>

namespace bo1 {

int64_t FramePacer::systemNowNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

void FramePacer::systemSleepNs(int64_t ns) {
    if (ns <= 0) return;
    timespec ts;
    ts.tv_sec = static_cast<time_t>(ns / 1000000000LL);
    ts.tv_nsec = static_cast<long>(ns % 1000000000LL);
    nanosleep(&ts, nullptr);
}

FramePacer::FramePacer(NowFn now, SleepFn sleepFn)
    : now_(now ? now : &FramePacer::systemNowNs), sleep_(sleepFn ? sleepFn : &FramePacer::systemSleepNs) {}

void FramePacer::setTargetFps(int fps) {
    if (fps <= 0) {
        fps_ = 0;
        periodNs_ = 0;
    } else {
        fps_ = fps > 1000 ? 1000 : fps;
        periodNs_ = 1000000000LL / fps_;
    }
    reset();
}

void FramePacer::reset() {
    started_ = false;
    nextDeadline_ = 0;
}

int64_t FramePacer::endFrame() {
    int64_t t = now_();
    if (!started_) {
        started_ = true;
        lastEnd_ = t;
        nextDeadline_ = t + periodNs_;
        return 0;
    }

    int64_t frameNs = t - lastEnd_;

    if (periodNs_ > 0) {
        if (t > nextDeadline_ + periodNs_) {
            // More than a whole frame late: do not burst to catch up, start a fresh schedule.
            nextDeadline_ = t;
        } else if (t < nextDeadline_) {
            int64_t coarse = nextDeadline_ - spinMarginNs_ - t;
            if (coarse > 0) sleep_(coarse);
            while (now_() < nextDeadline_) {
                // spin for the last fraction of a millisecond
            }
        }
        nextDeadline_ += periodNs_;
        t = now_();
    }

    // Statistics measure the whole frame including the wait, which is what the player sees.
    int64_t measured = t - lastEnd_;
    lastEnd_ = t;
    double ms = static_cast<double>(measured) / 1.0e6;
    stats_.frames++;
    stats_.avgFrameMs += (ms - stats_.avgFrameMs) / static_cast<double>(stats_.frames);
    if (ms > stats_.worstFrameMs) stats_.worstFrameMs = ms;
    if (periodNs_ > 0 && measured > periodNs_ + periodNs_ / 2) stats_.slowFrames++;
    (void)frameNs;
    return measured;
}

}  // namespace bo1
