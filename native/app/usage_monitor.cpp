#include "app/usage_monitor.hpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>

namespace lcd {
namespace {

using Clock = std::chrono::steady_clock;

/// The driver's busy share is of a short moment and jumps about: the mean of this many readings in a second is shown
constexpr int kGpuReadings = 10;
constexpr auto kBetweenReadings = std::chrono::milliseconds(1000 / kGpuReadings);

} // namespace

std::optional<std::string> UsageMonitor::frame(bool shown, std::optional<double> gpuMs,
                                               const std::string& pciAddress) {
    if (!shown) {
        if (watcher_.joinable()) {
            watcher_ = {};
            reading_.reset();
        }
        return std::nullopt;
    }
    if (!watcher_.joinable()) {
        frames_ = {};
        watcher_ = std::jthread([this, pciAddress](const std::stop_token& stop) { watch(stop, pciAddress); });
        return "Measuring…";
    }
    frames_.add(gpuMs);

    std::optional<SystemUsage> usage;
    {
        const std::lock_guard lock(mutex_);
        usage.swap(reading_);
    }
    if (!usage)
        return std::nullopt;
    usage->framesPerSecond = frames_.framesPerSecond();
    if (frames_.measured() > 0)
        usage->frameMs = frames_.gpuMeanMs();
    frames_ = {};
    return usageText(*usage);
}

void UsageMonitor::watch(const std::stop_token& stop, const std::string& pciAddress) {
    const std::filesystem::path card = std::filesystem::path("/sys/bus/pci/devices") / pciAddress;
    // Only for waiting with the stop token: nothing else signals it
    std::mutex waiting;
    std::condition_variable_any never;
    std::unique_lock lock(waiting);

    auto cpuBefore = readCpuTimes();
    auto programBefore = programCpuSeconds();
    Clock::time_point before = Clock::now();
    while (true) {
        SystemUsage usage;
        double busy = 0.0;
        int measured = 0;
        for (int i = 0; i < kGpuReadings; i++) {
            never.wait_for(lock, stop, kBetweenReadings, [] { return false; });
            if (stop.stop_requested())
                return;
            if (pciAddress.empty())
                continue;
            usage.gpu = readGpuCounters(card);
            if (usage.gpu.busy) {
                busy += *usage.gpu.busy;
                measured++;
            }
        }
        if (measured > 0)
            usage.gpu.busy = busy / measured;

        const auto cpu = readCpuTimes();
        const auto program = programCpuSeconds();
        const Clock::time_point now = Clock::now();
        usage.cpu = cpuLoad(cpuBefore, cpu);
        const unsigned processors = std::thread::hardware_concurrency();
        if (program && programBefore && processors > 0)
            usage.programCpu =
                (*program - *programBefore) / std::chrono::duration<double>(now - before).count() / processors;
        cpuBefore = cpu;
        programBefore = program;
        before = now;

        const std::lock_guard give(mutex_);
        reading_ = usage;
    }
}

} // namespace lcd
