#include "core/system_load.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

#if defined(__unix__) || defined(__APPLE__)
#include <time.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winternl.h>
#endif

namespace lcd {
namespace {

/// The text up to the next blank, taken off the front of `line`
std::string_view nextWord(std::string_view& line) {
    line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
    const std::string_view word = line.substr(0, line.find(' '));
    line.remove_prefix(word.size());
    return word;
}

std::optional<std::uint64_t> wholeNumber(std::string_view text) {
    std::uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size())
        return std::nullopt;
    return value;
}

std::optional<std::uint64_t> numberIn(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::string word;
    if (!(in >> word))
        return std::nullopt;
    return wholeNumber(word);
}

/// How much of the time between two readings of one processor it worked
std::optional<double> shareBusy(const CpuTimes& before, const CpuTimes& after) {
    if (after.total <= before.total)
        return std::nullopt;
    // Linux's idle times may go back a little, and the busy ones with them
    const double busy = after.busy > before.busy ? static_cast<double>(after.busy - before.busy) : 0.0;
    return std::min(1.0, busy / static_cast<double>(after.total - before.total));
}

/// As wide for 5 % as for 100 %, so that the line doesn't move about
std::string percent(double share) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%3.0f %%", std::clamp(share, 0.0, 9.99) * 100.0);
    return text.data();
}

std::string withDecimals(const char* format, double value) {
    std::array<char, 64> text{};
    std::snprintf(text.data(), text.size(), format, value);
    return text.data();
}

#ifdef _WIN32
std::uint64_t ticksOf(const FILETIME& time) {
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32U) | time.dwLowDateTime;
}
#endif

} // namespace

std::vector<CpuTimes> cpuTimesIn(std::string_view stat) {
    std::vector<CpuTimes> found;
    while (!stat.empty()) {
        std::string_view line = stat.substr(0, stat.find('\n'));
        stat.remove_prefix(std::min(line.size() + 1, stat.size()));
        const std::string_view name = nextWord(line);
        if (!name.starts_with("cpu"))
            continue;
        // user, nice, system, idle, iowait, irq, softirq, steal. The guests' times that follow are in the first two
        // already.
        constexpr int kTimes = 8;
        constexpr int kIdle = 3;
        constexpr int kWaiting = 4;
        CpuTimes times{std::string(name), 0, 0};
        int read = 0;
        for (; read < kTimes; read++) {
            const auto ticks = wholeNumber(nextWord(line));
            if (!ticks)
                break;
            times.total += *ticks;
            if (read != kIdle && read != kWaiting)
                times.busy += *ticks;
        }
        if (read == kTimes)
            found.push_back(std::move(times));
    }
    return found;
}

std::optional<CpuLoad> cpuLoad(const std::vector<CpuTimes>& before, const std::vector<CpuTimes>& after) {
    std::optional<double> all;
    double busiest = 0.0;
    for (const CpuTimes& now : after) {
        // By name: a processor may be switched off or on in between
        const auto was = std::ranges::find(before, now.name, &CpuTimes::name);
        if (was == before.end())
            continue;
        const auto share = shareBusy(*was, now);
        if (!share)
            continue;
        if (now.name == "cpu")
            all = share;
        else
            busiest = std::max(busiest, *share);
    }
    if (!all)
        return std::nullopt;
    return CpuLoad{*all, busiest};
}

GpuCounters readGpuCounters(const std::filesystem::path& card) {
    GpuCounters counters;
    if (const auto percentBusy = numberIn(card / "gpu_busy_percent"))
        counters.busy = std::min(1.0, static_cast<double>(*percentBusy) / 100.0);
    counters.memoryUsed = numberIn(card / "mem_info_vram_used");
    counters.memoryTotal = numberIn(card / "mem_info_vram_total");
    return counters;
}

std::vector<CpuTimes> readCpuTimes() {
#ifdef _WIN32
    // Windows' documented calls give all processors together only. This one gives each of the program's processor
    // group, which is all of them up to 64.
    constexpr std::size_t kMostInGroup = 64;
    std::array<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION, kMostInGroup> each{};
    ULONG bytes = 0;
    if (NtQuerySystemInformation(SystemProcessorPerformanceInformation, each.data(), sizeof(each), &bytes) < 0)
        return {};
    const std::size_t count = std::min<std::size_t>(bytes / sizeof(each[0]), each.size());
    if (count == 0)
        return {};
    std::vector<CpuTimes> times{{"cpu", 0, 0}};
    for (std::size_t i = 0; i < count; i++) {
        // The kernel's time has the idle time in it
        const auto total = static_cast<std::uint64_t>(each[i].KernelTime.QuadPart + each[i].UserTime.QuadPart);
        const auto idle = static_cast<std::uint64_t>(each[i].IdleTime.QuadPart);
        const std::uint64_t busy = total > idle ? total - idle : 0;
        times.push_back({"cpu" + std::to_string(i), busy, total});
        times.front().busy += busy;
        times.front().total += total;
    }
    return times;
#else
    std::ifstream in("/proc/stat");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return cpuTimesIn(text);
#endif
}

std::optional<double> programCpuSeconds() {
#if defined(__unix__) || defined(__APPLE__)
    timespec used{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &used) == 0)
        return static_cast<double>(used.tv_sec) + static_cast<double>(used.tv_nsec) / 1e9;
#elif defined(_WIN32)
    FILETIME started{};
    FILETIME ended{};
    FILETIME kernel{};
    FILETIME user{};
    constexpr double kTicksPerSecond = 1e7;
    if (GetProcessTimes(GetCurrentProcess(), &started, &ended, &kernel, &user) != 0)
        return static_cast<double>(ticksOf(kernel) + ticksOf(user)) / kTicksPerSecond;
#endif
    return std::nullopt;
}

std::string usageText(const SystemUsage& usage) {
    std::string text = withDecimals("%3.0f frames/s", usage.framesPerSecond);

    if (usage.cpu || usage.programCpu) {
        text += "\nCPU";
        if (usage.cpu)
            text += " " + percent(usage.cpu->all);
        if (usage.programCpu)
            text += "  game " + percent(*usage.programCpu);
        if (usage.cpu)
            text += "  busiest core " + percent(usage.cpu->busiest);
    }

    const bool memory = usage.gpu.memoryUsed && usage.gpu.memoryTotal;
    if (usage.gpu.busy || usage.frameMs || memory) {
        text += "\nGPU";
        if (usage.gpu.busy)
            text += " " + percent(*usage.gpu.busy);
        if (usage.frameMs) {
            constexpr double kMsPerSecond = 1000.0;
            text += "  game " + percent(*usage.frameMs * usage.framesPerSecond / kMsPerSecond) +
                    withDecimals("  %4.1f ms a frame", *usage.frameMs);
        }
        if (memory) {
            constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
            text += withDecimals("  memory %.1f", static_cast<double>(*usage.gpu.memoryUsed) / kGiB) +
                    withDecimals(" of %.1f GiB", static_cast<double>(*usage.gpu.memoryTotal) / kGiB);
        }
    }
    return text;
}

} // namespace lcd
