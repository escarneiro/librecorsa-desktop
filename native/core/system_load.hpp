#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// How long a processor (or all of them together) has worked, and how long there was, in the system's own ticks
struct CpuTimes {
    /// "cpu" for all together, "cpu0" and so on for each
    std::string name;
    std::uint64_t busy = 0;
    std::uint64_t total = 0;
};

/// The processors' times out of the text of Linux's /proc/stat; none from anything else
std::vector<CpuTimes> cpuTimesIn(std::string_view stat);

/// How much of the time between two readings the processors worked, 0 to 1
struct CpuLoad {
    double all = 0.0;
    /// The processor that worked most: near 1, a single thread may be what holds the game back
    double busiest = 0.0;
};
/// @returns nothing when the readings don't tell: none, or no time between them
std::optional<CpuLoad> cpuLoad(const std::vector<CpuTimes>& before, const std::vector<CpuTimes>& after);

/// The counters of a graphics card's driver; each only if it has it (Linux's amdgpu has them all)
struct GpuCounters {
    /// The share of the time the card works, for every program together, 0 to 1
    std::optional<double> busy;
    std::optional<std::uint64_t> memoryUsed;
    std::optional<std::uint64_t> memoryTotal;
};
/// @param card the card's folder in Linux's /sys/bus/pci/devices
GpuCounters readGpuCounters(const std::filesystem::path& card);

/// The processors' times now; none where the system doesn't give them this way
std::vector<CpuTimes> readCpuTimes();
/// The processors' time this program has used since its start, of all its threads, in seconds
std::optional<double> programCpuSeconds();

/// What the usage overlay shows
struct SystemUsage {
    double framesPerSecond = 0.0;
    std::optional<CpuLoad> cpu;
    /// This program's share of all the processors, 0 to 1
    std::optional<double> programCpu;
    GpuCounters gpu;
    /// The card's time for one of our frames
    std::optional<double> frameMs;
};
/// Three lines: frames, processors, graphics card. What isn't known is left out.
std::string usageText(const SystemUsage& usage);

} // namespace lcd
