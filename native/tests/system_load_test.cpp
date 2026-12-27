#include "core/system_load.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace lcd;

namespace {

/// A folder for one test's files, gone after it
struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "lcd-system-load-test";
    Folder() {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~Folder() { std::filesystem::remove_all(path); }
    void write(const char* name, const std::string& text) const { std::ofstream(path / name) << text; }
};

} // namespace

TEST_CASE("the processors' times are read out of /proc/stat") {
    // user nice system idle iowait irq softirq steal guest guest_nice
    const auto times = cpuTimesIn("cpu  100 10 50 1000 40 3 2 1 30 5\n"
                                  "cpu0 60 5 25 500 20 2 1 0 30 5\n"
                                  "cpu1 40 5 25 500 20\n"
                                  "intr 12345 1 2 3 4 5 6 7 8\n"
                                  "cpu11 1 2 3 4 5 6 7 8 0 0");
    REQUIRE(times.size() == 3);
    CHECK(times[0].name == "cpu");
    // The guests' 35 are in the user's and nice times already
    CHECK(times[0].busy == 166);
    CHECK(times[0].total == 1206);
    CHECK(times[1].name == "cpu0");
    CHECK(times[1].busy == 93);
    CHECK(times[2].name == "cpu11");
    CHECK(times[2].total == 36);
    CHECK(cpuTimesIn("").empty());
    CHECK(cpuTimesIn("cpu a b c d e f g h\n").empty());
}

TEST_CASE("the processors' load is what they worked between two readings") {
    const std::vector<CpuTimes> before{{"cpu", 100, 1000}, {"cpu0", 50, 500}, {"cpu1", 50, 500}};
    const std::vector<CpuTimes> after{{"cpu", 150, 1200}, {"cpu0", 60, 600}, {"cpu1", 90, 600}, {"cpu2", 99, 100}};
    const auto load = cpuLoad(before, after);
    REQUIRE(load);
    CHECK(load->all == doctest::Approx(0.25));
    // cpu2 was off at first: nothing to compare it with
    CHECK(load->busiest == doctest::Approx(0.4));
    CHECK_FALSE(cpuLoad(before, before));
    CHECK_FALSE(cpuLoad({}, after));
    // Idle times that went back a little
    CHECK(cpuLoad({{"cpu", 100, 1000}}, {{"cpu", 98, 1001}})->all == 0.0);
}

TEST_CASE("a graphics card's counters are read where its driver has them") {
    const Folder folder;
    const GpuCounters none = readGpuCounters(folder.path);
    CHECK_FALSE(none.busy);
    CHECK_FALSE(none.memoryUsed);
    folder.write("gpu_busy_percent", "47\n");
    folder.write("mem_info_vram_used", "2147483648\n");
    folder.write("mem_info_vram_total", "nonsense\n");
    const GpuCounters some = readGpuCounters(folder.path);
    CHECK(some.busy == 0.47);
    CHECK(some.memoryUsed == 2147483648U);
    CHECK_FALSE(some.memoryTotal);
}

TEST_CASE("the usage overlay leaves out what isn't known") {
    SystemUsage usage;
    usage.framesPerSecond = 60.0;
    CHECK(usageText(usage) == " 60 frames/s");
    usage.frameMs = 1.25;
    usage.programCpu = 0.06;
    CHECK(usageText(usage) == " 60 frames/s\nCPU  game   6 %\nGPU  game   8 %   1.2 ms a frame");
    usage.cpu = CpuLoad{0.14, 1.0};
    usage.gpu = {0.47, std::uint64_t{2} << 30U, std::uint64_t{8} << 30U};
    CHECK(usageText(usage) == " 60 frames/s\n"
                              "CPU  14 %  game   6 %  busiest core 100 %\n"
                              "GPU  47 %  game   8 %   1.2 ms a frame  memory 2.0 of 8.0 GiB");
}

#if defined(__linux__) || defined(_WIN32)
TEST_CASE("this computer's own times can be read") {
    const auto before = readCpuTimes();
    REQUIRE(before.size() > 1);
    CHECK(before.front().name == "cpu");
    for (const CpuTimes& times : before)
        CHECK(times.busy <= times.total);
    const auto was = programCpuSeconds();
    REQUIRE(was);
    // Longer than the clocks' steps, which are 10 to 16 ms
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
    volatile double work = 0.0;
    while (std::chrono::steady_clock::now() < end)
        work = work + 1.0;
    CHECK(*programCpuSeconds() > *was);
    const auto load = cpuLoad(before, readCpuTimes());
    REQUIRE(load);
    CHECK(load->all > 0.0);
    CHECK(load->busiest >= load->all);
    CHECK(load->busiest <= 1.0);
}
#endif
