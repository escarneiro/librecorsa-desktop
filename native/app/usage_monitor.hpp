#pragma once

#include "app/frame_timings.hpp"
#include "core/system_load.hpp"

#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace lcd {

/// What the usage overlay says, renewed every second. The system's counters are read on a thread of their own, as a
/// graphics driver may take its time to answer; there is none while the overlay is hidden.
class UsageMonitor {
public:
    /// To be called once a frame
    /// @param shown whether the overlay is on the screen
    /// @param gpuMs the card's time for the latest frame, if known
    /// @param pciAddress the card's (Device::pciAddress)
    /// @returns the overlay's text, when it has changed
    std::optional<std::string> frame(bool shown, std::optional<double> gpuMs, const std::string& pciAddress);

private:
    void watch(const std::stop_token& stop, const std::string& pciAddress);

    FrameTimings frames_;
    std::mutex mutex_;
    /// A reading not shown yet; its frames are filled in when it is
    std::optional<SystemUsage> reading_;
    /// Last, so that it ends before what it uses goes
    std::jthread watcher_;
};

} // namespace lcd
