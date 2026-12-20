#pragma once

#include "app/frame_timings.hpp"
#include "app/render_window.hpp"

#include <QTimer>

#include <optional>

#include <set>
#include <utility>

namespace lcd {

/// `--self-test`: uses the interface, resizes the window, hides it and shows it again while it draws, then
/// ends the program. Its exit code is 0 when all of that happened and Vulkan's validation had nothing to say.
class SelfTest {
public:
    /// @param validationMessages counts up while the program runs
    SelfTest(RenderWindow& window, const int& validationMessages);

private:
    void frameShown();
    /// Clicks and types as a person would, from our window's events on
    /// @returns what didn't work, or nullptr
    const char* tryInput();
    void finish(const char* problem);
    /// F11 and Alt+Enter, `k` frames after the resizing ended
    /// @returns what didn't work, or nullptr
    const char* windowModeStep(int k);
    /// A bare X server (Xvfb): nobody to make a window fullscreen
    bool noWindowManager() const;

    RenderWindow& window_;
    const int& validationMessages_;
    QTimer deadline_;
    int frames_ = 0;
    FrameTimings timings_;
    const char* inputProblem_ = "the interface was never tried";
    /// Of the drive, before the car was left
    std::optional<lcd::DriveStats> driveStats_;
    std::set<std::pair<std::uint32_t, std::uint32_t>> sizes_;
    bool windowModeDone_ = false;
    int modeStageFrom_ = 0;
    int reopenedAt_ = -1;
    QSize windowedSize_;
};

} // namespace lcd
