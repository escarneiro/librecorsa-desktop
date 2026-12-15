#pragma once

#include "app/frame_timings.hpp"
#include "app/render_window.hpp"

#include <QTimer>

#include <set>
#include <utility>

namespace lcd {

/// `--self-test`: resizes the window, hides it and shows it again while it draws, then ends the program. Its
/// exit code is 0 when all of that happened and Vulkan's validation had nothing to say.
class SelfTest {
public:
    /// @param validationMessages counts up while the program runs
    SelfTest(RenderWindow& window, const int& validationMessages);

private:
    void frameShown();
    void finish(const char* problem);

    RenderWindow& window_;
    const int& validationMessages_;
    QTimer deadline_;
    int frames_ = 0;
    FrameTimings timings_;
    std::set<std::pair<std::uint32_t, std::uint32_t>> sizes_;
};

} // namespace lcd
