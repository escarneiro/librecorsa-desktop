#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <optional>

namespace lcd {

/// Adds up the times of the frames shown
class FrameTimings {
public:
    void add(std::optional<double> gpuMs) {
        frames_++;
        if (!gpuMs)
            return;
        measured_++;
        gpuTotalMs_ += *gpuMs;
        gpuWorstMs_ = std::max(gpuWorstMs_, *gpuMs);
    }
    double framesPerSecond() const { return frames_ / seconds(); }
    double seconds() const { return std::chrono::duration<double>(Clock::now() - since_).count(); }
    int measured() const { return measured_; }
    double gpuMeanMs() const { return measured_ > 0 ? gpuTotalMs_ / measured_ : 0.0; }
    double gpuWorstMs() const { return gpuWorstMs_; }

    void print() const {
        std::printf("%5.1f frames/s", framesPerSecond());
        if (measured_ > 0)
            std::printf(", graphics card %.3f ms a frame, %.3f at most\n", gpuMeanMs(), gpuWorstMs_);
        else
            std::printf(", this graphics card can't measure its time\n");
        std::fflush(stdout);
    }

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point since_ = Clock::now();
    int frames_ = 0;
    int measured_ = 0;
    double gpuTotalMs_ = 0.0;
    double gpuWorstMs_ = 0.0;
};

} // namespace lcd
