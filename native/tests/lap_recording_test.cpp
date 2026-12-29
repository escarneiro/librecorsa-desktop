// Recorded laps against the web version's (tests/lap_recording_reference.inc, from
// tools/lap-recording-reference.ts): what is recorded, what can't have been driven, which best laps are
// shown; and laps from files, damaged ones too (tests/lap_file_reference.json, from
// tools/lap-file-reference.ts); then the folder of the laps and the delta to one

#include "content/car_file.hpp"
#include "content/lap_file.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "fingerprint.hpp"
#include "sim/lap_delta.hpp"
#include "sim/lap_plausibility.hpp"
#include "sim/lap_recorder.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

#include "lap_recording_reference.inc"

using namespace lcd;
using Json = nlohmann::json;
const std::filesystem::path kRepository = LCD_REPOSITORY;

struct Made {
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    int pick(double n) { return static_cast<int>(in.within(0.0, n)); }
    template <class T, std::size_t N> const T& of(const std::array<T, N>& list) {
        return list[static_cast<std::size_t>(pick(static_cast<double>(N)))];
    }
    Inputs in;
};

void addText(Fingerprint& print, std::string_view text) {
    print.add(static_cast<double>(text.size()));
    for (const char c : text)
        print.add(static_cast<unsigned char>(c));
}

const std::array<std::string, 4> kCars{"vw-scirocco-gtx", "nissan-r33-jgtc", "lc26", "lc-lmdh"};
const std::array<std::string, 4> kModCars{"", "", "mod:test.pack/car_1", "mod:Not One"};
const std::array<std::string, 3> kAssists{"pro", "semi_pro", "assisted"};
const std::array<std::string, 3> kRealism{"casual", "standard", "full"};
const std::array<std::string, 4> kCompounds{"soft", "hard", "intermediate", "wet"};
const std::array<std::string_view, 4> kInputs{"", "keyboard", "controller", "wheel"};

std::string contents(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

/// A folder of its own, gone afterwards
struct Folder {
    Folder()
        : path(std::filesystem::temp_directory_path() /
               ("lcd-laps-" + std::to_string(std::random_device{}()))) {}
    ~Folder() { std::filesystem::remove_all(path); }
    std::filesystem::path path;
};

/// Round a circle of `length` in `time` ms, a sample every 50 ms, slower in the lap's first half by `lag`
LapRecording lapOf(double time, double length = 2000.0, double lag = 0.0) {
    LapRecording lap;
    lap.trackId = "made_up";
    lap.vehicle = "vw-scirocco-gtx";
    lap.driverName = "Driver";
    lap.driverCode = "DRV";
    lap.time = time;
    lap.sectors = {time * 0.3, time * 0.3, time * 0.4};
    lap.recordedAt = 1.7e12;
    lap.conditions = LapConditions{};
    lap.conditions->revision = 9;
    lap.trackLength = length;
    for (double t = 0.02; t < time / 1000.0 + 0.05; t += 0.05) {
        const double share = t * 1000.0 / time;
        const double s =
            std::fmod(length * (share - lag * std::sin(std::numbers::pi * js::min(1.0, share))), length);
        const double a = 2.0 * std::numbers::pi * s / length;
        const double r = length / (2.0 * std::numbers::pi);
        lap.data.insert(lap.data.end(), {t, s, r * std::cos(a), 0.0, r * std::sin(a), 0.0, 0.0, 0.0, 1.0,
                                         length / time * 3600.0, 1.0, 0.0, 0.0, 3.0});
    }
    return lap;
}

} // namespace

TEST_CASE("laps: files to and from the web version") {
    const Json reference = Json::parse(contents(kRepository / "native/tests/lap_file_reference.json"));
    REQUIRE(reference.at("files").size() == 6);
    for (const Json& file : reference.at("files")) {
        LapRecording lap = lapOf(60000.0);
        lap.trackId = file.at("trackId");
        lap.vehicle = file.at("vehicle");
        lap.time = file.at("lapTimeMs");
        CHECK(ghostFileName(lap) == file.at("name").get<std::string>());
    }

    const Folder folder;
    const std::filesystem::path downloads = folder.path / "Downloads";
    const std::filesystem::path desk = folder.path / "Desktop";
    LapRecording lap = lapOf(83456.0);
    lap.trackId = "mod:a.b/c";
    const std::filesystem::path first = writeGhostFile(downloads, lap);
    CHECK(first == downloads / "ghost-mod-a-b-c-vw-scirocco-gtx-1.23.456.json");
    CHECK(readLapFile(first) == lap);
    CHECK_FALSE(readLapFile(downloads / "none.json"));

    // The newest first; another circuit's, and what isn't a lap's by its name, are left out
    lap.time = 80000.0;
    const std::filesystem::path second = writeGhostFile(desk, lap);
    LapRecording other = lap;
    other.trackId = "mod:a.b/cd";
    writeGhostFile(downloads, other);
    std::filesystem::copy_file(first, downloads / "ghost-mod-a-b-c-vw-scirocco-gtx-1.23.456 (1).json");
    std::filesystem::copy_file(first, downloads / "lap.json");
    std::filesystem::copy_file(first, downloads / "ghost-mod-a-b-c-x.txt");
    std::filesystem::create_directory(downloads / "ghost-mod-a-b-c-folder.json");
    const auto age = [](const std::filesystem::path& file, int hours) {
        std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now() -
                                                   std::chrono::hours(hours));
    };
    age(first, 3);
    age(second, 2);
    age(downloads / "ghost-mod-a-b-c-vw-scirocco-gtx-1.23.456 (1).json", 1);
    std::vector<std::string> named;
    for (const GhostFile& file : ghostFiles({downloads, folder.path / "none", desk}, "mod:a.b/c"))
        named.push_back(file.lap);
    CHECK(named == std::vector<std::string>{"vw-scirocco-gtx-1.23.456 (1)", "vw-scirocco-gtx-1.20.000",
                                            "vw-scirocco-gtx-1.23.456"});
    for (int i = 0; i < 45; i++)
        std::filesystem::copy_file(first, desk / ("ghost-mod-a-b-c-" + std::to_string(i) + ".json"));
    CHECK(ghostFiles({desk}, "mod:a.b/c").size() == 40);
    // The folder can't be made: a file has its name
    CHECK_THROWS_AS(writeGhostFile(first / "in it", lap), std::runtime_error);
}

TEST_CASE("laps: recorded as the web version records them") {
    Made made;
    Fingerprint print;
    std::optional<LapRecorder> recorder;
    LapRecorder::Frame frame;
    LapTimes& times = frame.times;
    double length = 0.0;
    int kept = 0;
    int walls = 0;
    int unread = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 10 == 0) {
            length = made.in.within(1500.0, 7000.0);
            LapRecorder::Owner owner;
            owner.trackId = made.chance(0.2) ? "mod:test.pack/ring" : "made_up";
            owner.vehicle = made.of(kCars);
            owner.modCar = made.of(kModCars);
            owner.driverName = "Driver";
            owner.driverCode = "DRV";
            if (made.chance(0.7))
                owner.geometry = "0123abcd";
            recorder.emplace(length, std::span<const Turn>{}, owner);
            times.lap = 1;
            times.now = 0.0;
            times.last.reset();
            frame.hardHits = 0;
        }
        if (made.chance(0.1))
            recorder->setBest(made.chance(0.5) ? std::optional(made.in.within(20000.0, 60000.0))
                                               : std::nullopt);
        const double lapTime = made.in.within(19000.0, 60000.0);
        frame.autopilot = made.chance(0.05);
        frame.conditions = LapConditions{};
        frame.input = made.of(kInputs);
        const bool changes = made.chance(0.5);
        const auto change = [&] {
            LapConditions now;
            now.assists = made.of(kAssists);
            now.compound = made.of(kCompounds);
            now.wet = made.chance(0.2);
            now.realism = made.of(kRealism);
            now.fixedSetup = made.chance(0.5);
            const int damage = made.pick(3.0);
            if (damage > 0)
                now.damage = damage == 1;
            frame.conditions = now;
            frame.input = made.of(kInputs);
        };
        if (changes)
            change();
        const auto step = [&] {
            frame.clock += 1000.0;
            if (changes && made.chance(0.02))
                change();
            if (made.chance(0.003)) {
                if (made.chance(0.3))
                    frame.hardHits.reset();
                else if (made.chance(0.3))
                    frame.hardHits = 0;
                else
                    frame.hardHits = frame.hardHits.value_or(0) + 1;
            }
            Inputs& in = made.in;
            frame.s = in.around(0.0, length);
            frame.speed = in.around(-5.0, 300.0);
            frame.throttle = in.around(0.0, 1.0);
            frame.brake = in.around(0.0, 1.0);
            frame.steering = in.around(-1.0, 1.0);
            frame.gear = made.pick(8.0);
            frame.position.x = in.around(-2000.0, 2000.0);
            frame.position.y = in.around(-50.0, 50.0);
            frame.position.z = in.around(-2000.0, 2000.0);
            frame.orientation.x = in.around(-1.0, 1.0);
            frame.orientation.y = in.around(-1.0, 1.0);
            frame.orientation.z = in.around(-1.0, 1.0);
            frame.orientation.w = in.around(-1.0, 1.0);
            const std::optional<LapRecorder::Lap> lap = recorder->update(frame);
            if (!lap)
                return;
            kept++;
            walls += lap->recording.wallHit ? 1 : 0;
            CHECK(lap->summary.wallHit == lap->recording.wallHit);
            print.add(lap->summary.toBest.value_or(-1e9));
            print.add(lap->summary.best ? 1.0 : 0.0);
            for (const double value : lap->recording.data)
                print.add(value);
            addText(print, lapModCar(lap->recording));
            addText(print, lapClass(*lap->recording.conditions));
            const std::string text = lapText(lap->recording);
            const std::optional<LapRecording> back = readLap(text);
            unread += back ? 0 : 1;
            addText(print, back ? lapText(*back) : "null");
        };
        times.sectors = {};
        while (times.now < lapTime) {
            step();
            times.now += made.in.within(20.0, 900.0);
        }
        times.now -= lapTime;
        if (made.chance(0.05))
            frame.runId++;
        times.lap++;
        times.last = lapTime;
        times.sectors = {lapTime * 0.3, lapTime * 0.3, lapTime * 0.4};
        step();
        times.now += made.in.within(20.0, 80.0);
    }
    CHECK(print.matches(kReferences[0]));
    CHECK(kept > 1000);
    CHECK(walls > 100);
    MESSAGE(kept << " laps, " << walls << " with a hard hit, " << unread << " refused when read");
}

TEST_CASE("laps: what can't have been driven") {
    Made made;
    Fingerprint print;
    std::array<int, 2> told{};
    for (int i = 0; i < kReferenceCount; i++) {
        const auto n = static_cast<std::size_t>(2 + made.pick(made.chance(0.1) ? 5.0 : 500.0));
        const bool open = made.chance(0.3);
        const double radius = made.in.within(100.0, 900.0);
        const int wrong = made.pick(8.0);
        const double step = made.chance(0.8) ? 0.05 : made.in.within(0.02, 0.4);
        const double swing = made.in.within(0.0, wrong == 1 ? 40.0 : 6.0);
        const double beat = made.in.within(0.2, 2.0);
        const double mean = made.in.within(wrong == 2 ? 90.0 : 20.0, wrong == 2 ? 130.0 : 80.0);
        std::vector<double> speeds(n);
        std::vector<double> ways(n);
        double way = 0.0;
        for (std::size_t k = 0; k < n; k++) {
            const auto at = static_cast<double>(k);
            speeds[k] = (open && wrong != 3 ? js::min(mean, at * step * 9.0) : mean) +
                        swing * js::sin(beat * at * step);
            way += k == 0 ? 0.0 : ((speeds[k] + speeds[k - 1]) / 2.0) * step;
            ways[k] = way;
        }
        constexpr double pi = std::numbers::pi;
        const double turn = wrong == 4 ? made.in.within(0.5, 1.0) : 1.0;
        const double longer = wrong == 6 ? made.in.within(1.0, 1.3) : 1.0;
        const double r = open ? radius * 5.0 : way / (2.0 * pi);
        std::vector<double> data;
        for (std::size_t k = 0; k < n; k++) {
            const double a = open ? ways[k] / r : (ways[k] / js::max(1e-9, way)) * 2.0 * pi * turn;
            const double shown = speeds[k] * 3.6 * (wrong == 5 ? 1.2 : 1.0) +
                                 (made.chance(0.02) ? made.in.within(-60.0, 60.0) : 0.0);
            const double y = made.in.within(0.0, 0.1);
            data.insert(data.end(), {static_cast<double>(k) * step, ways[k] * longer, r * js::cos(a), y,
                                     r * js::sin(a), 0.0, 0.0, 0.0, 1.0, shown, 1.0, 0.0, 0.0, 3.0});
        }
        const std::string vehicle = made.chance(0.7) ? made.of(kCars) : "";
        const std::string_view problem = lapProblem(data, {.open = open, .vehicle = vehicle});
        told[problem.empty() ? 0 : 1]++;
        addText(print, problem);
        print.add(sustainedGain(data));
    }
    CHECK(print.matches(kReferences[1]));
    CHECK(told[0] > 100);
    CHECK(told[1] > 100);
}

TEST_CASE("laps: the best ones shown for a circuit") {
    Made made;
    Fingerprint print;
    const auto flag = [&](bool on) { print.add(on ? 1.0 : 0.0); };
    for (int i = 0; i < kReferenceCount; i++) {
        std::vector<BestLap> laps(static_cast<std::size_t>(made.pick(9.0)));
        for (BestLap& lap : laps) {
            lap.car.vehicle = made.of(kCars);
            lap.car.modCar = made.of(kModCars);
            const int version = made.pick(3.0);
            lap.car.trackId = made.chance(0.7) ? "a" : "b";
            lap.time = 60000.0 + made.pick(5.0);
            lap.revision = version == 0 ? 0.0 : version == 1 ? lapRevision(lap.car.vehicle) : 3.0;
        }
        const std::string vehicle = made.chance(0.8) ? made.of(kCars) : "";
        const std::string modCar = made.of(kModCars);
        if (const auto best = bestLapFor(laps, "a", vehicle, modCar)) {
            print.add(best->time);
            addText(print, best->vehicle);
            flag(best->chosenCar);
            flag(best->olderPhysics);
        } else {
            print.add(-1.0);
        }
        for (const CircuitBest& one : bestLapsByCar(laps, "a")) {
            print.add(one.time);
            addText(print, one.vehicle);
            flag(one.olderPhysics);
        }
    }
    CHECK(print.matches(kReferences[2]));
}

TEST_CASE("laps: the best ones of mods, as this program shows them") {
    const auto lap = [](const char* modCar, double time, bool old = false, const char* track = "a") {
        BestLap out;
        out.car = {track, "lc26", modCar};
        out.time = time;
        out.revision = lapRevision("lc26") - (old ? 1.0 : 0.0);
        return out;
    };
    const std::vector<BestLap> laps{
        lap("one", 90.0),  lap("two", 80.0),  lap("two", 81.0), lap("three", 70.0, true),
        lap("four", 85.0), lap("five", 86.0), lap("", 95.0),    lap("six", 1.0, false, "b")};
    CHECK(bestLapsByCar(laps, "a").size() == 1);
    CHECK(bestLapFor(laps, "a", "lc26", "nobody")->time == 95.0);
    CHECK(bestLapFor(laps, "a", "lc26", "one", true)->time == 90.0);
    CHECK(bestLapFor(laps, "a", "lc26", "one", true)->chosenCar);
    const auto fastest = bestLapFor(laps, "a", "lc26", "nobody", true);
    CHECK(fastest->modCar == "two");
    CHECK(fastest->time == 80.0);
    CHECK_FALSE(fastest->chosenCar);

    const auto names = [&](const char* modCar) {
        std::string out;
        for (const CircuitBest& best : bestLapsShown(laps, "a", "lc26", modCar))
            out += best.modCar + (best.chosenCar ? "! " : " ");
        return out;
    };
    CHECK(names("nobody") == "two four five one ");
    CHECK(names("two") == "two! four five one ");
    CHECK(names("one") == "two four five one! ");
    CHECK(names("three") == "two four five three! ");
    CHECK(names("") == "two four five ! ");
    CHECK(bestLapsShown(laps, "c", "lc26", "one").empty());
    // One mod's id on another car is another car
    CHECK_FALSE(bestLapsShown(laps, "a", "lc25", "two").front().chosenCar);
}

TEST_CASE("laps: what help counts as") {
    Made made;
    Fingerprint print;
    // As the car leaves the factory, on "pro"
    const std::array<AidLevels, 3> factory{AidLevels{}, AidLevels{.traction = 0, .tractionCut = 0, .abs = 2},
                                           AidLevels{}};
    for (int i = 0; i < kReferenceCount; i++) {
        const AidLevels& own = made.of(factory);
        const std::string preset = made.of(kAssists);
        AidLevels now;
        now.traction = made.pick(3.0);
        now.abs = made.pick(3.0);
        addText(print, lapAssists(preset, now, own));
    }
    CHECK(print.matches(kReferences[3]));
}

TEST_CASE("laps: from a file, as the web version reads them") {
    const Json all = Json::parse(contents(kRepository / "native/tests/lap_file_reference.json"));
    int good = 0;
    int bad = 0;
    for (const Json& one : all.at("laps")) {
        const std::string name = one.at("name");
        CAPTURE(name);
        const std::optional<LapRecording> lap = readLap(one.at("input").get<std::string>());
        CHECK((lap ? lapText(*lap) : "null") == one.at("out").get<std::string>());
        lap ? good++ : bad++;
    }
    CHECK(good >= 25);
    CHECK(bad >= 45);
    for (const Json& one : all.at("shapes")) {
        const std::string track = one.at("track");
        CAPTURE(track);
        const Track read(parseTrack(contents(kRepository / track), one.at("id").get<std::string>()));
        CHECK(trackGeometryKey(read) == one.at("key").get<std::string>());
    }
    for (const Json& one : all.at("modCars"))
        CHECK_MESSAGE(isLapModCar(one.at("id").get<std::string>()) == one.at("is").get<bool>(), one.dump());
}

TEST_CASE("laps: kept in their folder") {
    const Folder folder;
    LapFiles laps(folder.path);
    const LapRecording first = lapOf(60000.0);
    const LapOwnerKey car{"made_up", "vw-scirocco-gtx", ""};
    const LapConditions& kind = *first.conditions;
    CHECK_FALSE(laps.best(car, kind));
    CHECK(laps.bests().empty());
    CHECK(laps.keepBest(first));
    // The program started again
    CHECK(LapFiles(folder.path).best(car, kind) == first);

    // Only a faster one, by circuit, car and class
    CHECK_FALSE(laps.keepBest(first));
    CHECK_FALSE(laps.keepBest(lapOf(60001.0)));
    CHECK(laps.best(car, kind)->time == 60000.0);
    CHECK(laps.keepBest(lapOf(59999.0)));
    CHECK(laps.best(car, kind)->time == 59999.0);
    LapRecording wet = lapOf(70000.0);
    wet.conditions->wet = true;
    CHECK(laps.keepBest(wet));
    LapRecording mods = lapOf(50000.0);
    mods.mod = true;
    mods.modCar = "mod:test.pack/car_1";
    CHECK(laps.keepBest(mods));
    LapRecording elsewhere = lapOf(40000.0);
    elsewhere.trackId = "mod:test.pack/ring";
    elsewhere.mod = true;
    CHECK(laps.keepBest(elsewhere));
    CHECK(laps.best(car, kind)->time == 59999.0);
    CHECK(laps.best(car, *wet.conditions)->time == 70000.0);
    CHECK(laps.best({"made_up", "vw-scirocco-gtx", mods.modCar}, kind)->time == 50000.0);
    CHECK(laps.best({elsewhere.trackId, "vw-scirocco-gtx", ""}, kind)->time == 40000.0);
    LapRecording unknown = lapOf(30000.0);
    unknown.conditions.reset();
    CHECK_FALSE(laps.keepBest(unknown));

    // The list, from the laps themselves and again from its own file
    for (int i = 0; i < 2; i++) {
        const std::vector<BestLap> list = LapFiles(folder.path).bests();
        REQUIRE(list.size() == 4);
        CHECK(list[0].time == 40000.0);
        CHECK(list[1].car.modCar == mods.modCar);
        CHECK(list[2] == BestLap{.car = car, .time = 59999.0, .revision = 9.0, .recordedAt = 1.7e12});
        CHECK(list[3].time == 70000.0);
        CHECK(std::filesystem::exists(folder.path / "summaries.json"));
    }
    // One damaged on the list's own file is found again
    std::ofstream(folder.path / "summaries.json") << "{\"x\": [";
    CHECK(laps.bests().size() == 4);

    // The car's fastest in any class: one of today's physics first, though an older one was faster
    CHECK(laps.carBest(car, laps.bests())->time == 59999.0);
    LapRecording casual = lapOf(58123.456789);
    casual.conditions->realism = "casual";
    casual.conditions->assists = "assisted";
    casual.conditions->wet = true;
    CHECK(laps.keepBest(casual));
    LapRecording older = lapOf(20000.0);
    older.conditions->revision = 8;
    CHECK(laps.keepBest(older));
    CHECK(laps.carBest(car, laps.bests()) == casual);
    CHECK(laps.carBest({"made_up", "vw-scirocco-gtx", mods.modCar}, laps.bests())->time == 50000.0);
    CHECK_FALSE(laps.carBest({"made_up", "nissan-r33-jgtc", ""}, laps.bests()));
    const LapRecording& onlyOlder = older;
    CHECK(laps.carBest(car, std::vector{BestLap{.car = car, .time = 20000.0, .revision = 8.0}}) == onlyOlder);
    // Its file is gone
    std::filesystem::remove(laps.bestFile(car, *casual.conditions));
    CHECK_FALSE(laps.carBest(car, std::vector{BestLap{.car = car, .time = 58123.456789, .revision = 9.0}}));

    // The last lap: each one, slower too
    laps.keepLatest(first);
    laps.keepLatest(lapOf(65000.0));
    CHECK(LapFiles(folder.path).latest(car)->time == 65000.0);
    CHECK_FALSE(laps.latest({"made_up", "nissan-r33-jgtc", ""}));

    // Cut short, or another car's put in its place: none, and the next lap takes its place
    const std::filesystem::path file = laps.bestFile(car, kind);
    const std::string whole = contents(file);
    for (const std::string& damaged :
         {whole.substr(0, whole.size() / 2), std::string(), std::string("[]"),
          contents(laps.bestFile(car, *wet.conditions)),
          contents(laps.bestFile({"made_up", "vw-scirocco-gtx", mods.modCar}, kind))}) {
        std::ofstream(file, std::ios::binary | std::ios::trunc) << damaged;
        CHECK_FALSE(laps.best(car, kind));
    }
    CHECK(laps.keepBest(lapOf(80000.0)));
    CHECK(laps.best(car, kind)->time == 80000.0);
    // No half-written file stays
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder.path))
        CHECK(entry.path().extension() != ".new");
    // Too big to be one
    std::ofstream(file, std::ios::app) << std::string(kLapFileMost, ' ');
    CHECK_FALSE(laps.best(car, kind));
    // Nowhere to write
    std::ofstream(folder.path / "file") << "x";
    CHECK_THROWS_AS(LapFiles(folder.path / "file").keepBest(first), std::runtime_error);
}

TEST_CASE("laps: the delta to one kept from another day") {
    LapDeltaTracker tracker(2000.0);
    LapSample now;
    now.lapCount = 1;
    CHECK_FALSE(tracker.delta(1000.0, 30000.0));
    const LapRecording kept = lapOf(60000.0);
    tracker.setReference(&kept);
    CHECK(tracker.referenceLap() == 60000.0);
    // At an even pace: 30 m a second
    for (const double s : {5.0, 10.0, 500.0, 1234.0, 1990.0}) {
        CAPTURE(s);
        REQUIRE(tracker.delta(s, 1000.0));
        CHECK(*tracker.delta(s, s / 2000.0 * 60000.0 + 250.0) ==
              doctest::Approx(0.25).epsilon(0.002).scale(0.0));
    }
    // On a circuit measured a little longer since
    LapDeltaTracker longer(2100.0);
    longer.setReference(&kept);
    CHECK(*longer.delta(1050.0, 30000.0) == doctest::Approx(0.0).epsilon(0.002));

    // One that doesn't say how long its circuit was; and one whose first and last samples lie across the line
    LapRecording plain = kept;
    plain.trackLength.reset();
    plain.data[kLapPlace] = 1999.5;
    LapDeltaTracker same(2000.0);
    same.setReference(&plain);
    CHECK(*same.delta(1000.0, 30000.0) == doctest::Approx(0.0).epsilon(0.002));
    CHECK(*same.delta(1995.0, 59850.0) == doctest::Approx(0.0).epsilon(0.002));
    CHECK(*same.delta(2.0, 1060.0) == doctest::Approx(1.0).epsilon(0.01));

    // A slower lap of the session leaves it, a faster one takes its place
    const auto drive = [&](double time) {
        for (double t = 10.0; t < time; t += 20.0) {
            now.trackDistanceM = t / time * 2000.0;
            now.currentLapTimeMs = t;
            tracker.update(now);
        }
        now.lapCount++;
        now.lastLapTimeMs = time;
        now.bestLapTimeMs = js::min(time, now.bestLapTimeMs.value_or(1e9));
        now.trackDistanceM = 1.0;
        now.currentLapTimeMs = 10.0;
        tracker.update(now);
    };
    drive(65000.0);
    CHECK(tracker.referenceLap() == 60000.0);
    CHECK(*tracker.delta(1000.0, 30000.0) == doctest::Approx(0.0).epsilon(0.002));
    drive(50000.0);
    CHECK_FALSE(tracker.referenceLap());
    CHECK(*tracker.delta(1000.0, 30000.0) == doctest::Approx(5.0).epsilon(0.01));
    tracker.setReference(nullptr);
    CHECK_FALSE(tracker.delta(1000.0, 30000.0));

    // One with a hole in it, or nothing, is no reference
    const auto part = [&](double share) {
        LapRecording some = kept;
        some.data.resize(static_cast<std::size_t>(share * static_cast<double>(some.samples())) * kLapStride);
        return some;
    };
    const LapRecording most = part(0.93);
    tracker.setReference(&most);
    CHECK(tracker.referenceLap());
    const LapRecording half = part(0.87);
    tracker.setReference(&half);
    CHECK_FALSE(tracker.referenceLap());
    CHECK_FALSE(tracker.delta(500.0, 30000.0));
    tracker.setReference(&kept);
    tracker.reset();
    CHECK_FALSE(tracker.referenceLap());
    CHECK_FALSE(tracker.delta(500.0, 30000.0));
}
