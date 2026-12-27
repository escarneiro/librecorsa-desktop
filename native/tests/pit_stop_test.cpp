#include "content/track_file.hpp"
#include "sim/car_recovery.hpp"
#include "sim/pit_guide.hpp"
#include "sim/pit_lane.hpp"
#include "sim/pit_stop.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

/// Against what the web's own code did (tools/pit-stop-reference.ts), to the last bit
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        // A circuit of one's own, as the tool's CIRCUIT= mode wrote it
        const char* own = std::getenv("LCD_PIT_STOP_REFERENCE");
        std::ifstream in(own ? std::filesystem::path(own) : kRepository / "native/tests/pit_stop_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

std::string text(const std::filesystem::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

lcd::TrackData circuitOf(const Json& entry) {
    if (entry.contains("circuitFile"))
        return lcd::parseTrack(text(entry["circuitFile"].get<std::string>()), "own");
    Json raw = Json::parse(text(kRepository / "test-content/tracks/test_pad/track_data.json"));
    raw["pitLane"] = entry["pitLane"];
    raw["metadata"]["mesh"] = entry["mesh"];
    if (entry.contains("pitboxes"))
        raw["metadata"]["pitboxes"] = entry["pitboxes"];
    return lcd::parseTrack(raw.dump(), "pad");
}

/// To the last bit; -0 is 0, as JSON has it
bool same(double a, const Json& b) {
    return std::bit_cast<std::uint64_t>(a + 0.0) == std::bit_cast<std::uint64_t>(b.get<double>() + 0.0);
}

bool same(const std::optional<lcd::PitSpot>& a, const Json& b) {
    if (!a || b.is_null())
        return !a == b.is_null();
    return same(a->laneM, b[0]) && same(a->offset, b[1]) && same(a->trackS, b[2]) && a->limited == b[3];
}

std::optional<lcd::PitSpot> spotOf(const Json& from) {
    if (from.is_null())
        return std::nullopt;
    return lcd::PitSpot{from[0].get<double>(), from[1].get<double>(), from[2].get<double>(), from[3].get<bool>()};
}

template <typename Check> void onEachCircuit(Check&& check) {
    for (const Json& entry : reference().at("circuits")) {
        const lcd::Track track(circuitOf(entry));
        const std::optional<lcd::PitLane> lane = 
            lcd::PitLane::build(*track.data().pitLane, track, track.data().pitBoxes);
        REQUIRE(lane);
        check(entry, track, *lane);
    }
}

bool ownCircuit() {
    return std::getenv("LCD_PIT_STOP_REFERENCE") != nullptr;
}

} // namespace

TEST_CASE("a car in and about the pit lane is where the web has it") {
    int turned = 0;
    onEachCircuit([&](const Json& entry, const lcd::Track&, const lcd::PitLane& lane) {
        CHECK(lcd::playersBox(lane) == entry.at("player").get<std::size_t>());
        for (const Json& p : entry.at("located")) {
            const double x = p[0].get<double>();
            const double z = p[1].get<double>();
            const double off = p[2].get<double>();
            const double s = p[4].get<double>();
            INFO("at " << x << ", " << z << ", " << off << " m off the road, staying " << p[3]);
            const auto spot = lane.locate(x, z, off, p[3].get<bool>());
            CHECK(same(spot, p[6]));
            const bool turns = spot && lane.turnsIn(*spot, off, s);
            turned += turns;
            CHECK(turns == p[7].get<bool>());
            CHECK(lane.onEntryRoad(x, z, s, p[5].get<double>()) == p[8].get<bool>());
        }
        for (const Json& p : entry.at("laps")) {
            const double s = p[0].get<double>();
            INFO("lap position " << s);
            CHECK(lane.besideLap(s, p[1].get<double>()) == p[2].get<bool>());
            CHECK(same(lane.toEntry(s), p[3]));
            CHECK(lane.nearEntry(s) == p[4].get<bool>());
        }
    });
    CHECK(turned > 0);
}

TEST_CASE("a car joins the pit lane and leaves it where it does in the web") {
    std::size_t in = 0;
    onEachCircuit([&](const Json& entry, const lcd::Track&, const lcd::PitLane& lane) {
        for (const Json& walk : entry.at("walks")) {
            lcd::PitLaneTracker tracker(lane);
            for (std::size_t i = 0; i < walk.size(); i++) {
                const Json& p = walk[i];
                INFO("step " << i);
                if (p[5].get<bool>())
                    tracker.reset();
                const auto& spot = tracker.update(p[0].get<double>(), p[1].get<double>(), p[2].get<double>(),
                                                  p[3].get<double>(), p[4].get<bool>());
                in += spot.has_value();
                REQUIRE(same(spot, p[6]));
            }
        }
    });
    CHECK(in > 0);
}

TEST_CASE("the way into the box is the web's") {
    std::size_t guides = 0;
    onEachCircuit([&](const Json& entry, const lcd::Track& track, const lcd::PitLane& lane) {
        for (const Json& g : entry.at("guides")) {
            const std::string line = g.at("line");
            const lcd::PitGuide ours = lcd::pitGuide(track, lane, lane.boxes.at(g.at("box").get<std::size_t>()),
                                                     line == "f1"    ? lcd::RacingLine::F1
                                                     : line == "gt3" ? lcd::RacingLine::Gt3
                                                                     : lcd::RacingLine::Road);
            INFO(line << " to box " << g.at("box"));
            CHECK(ours.join == g.at("join").get<std::size_t>());
            CHECK(ours.intoBox == g.at("intoBox").get<std::size_t>());
            const Json& points = g.at("points");
            REQUIRE(ours.points.size() * 3 == points.size());
            for (std::size_t i = 0; i < ours.points.size(); i++) {
                INFO("point " << i);
                CHECK(same(ours.points[i].x, points[3 * i]));
                CHECK(same(ours.points[i].y, points[3 * i + 1]));
                CHECK(same(ours.points[i].z, points[3 * i + 2]));
            }
            guides++;
        }
    });
    CHECK(guides > 0);
}

TEST_CASE("stops take the web's time to the step") {
    const std::array<std::string, 6> phases{"track", "approach", "lane", "box", "servicing", "released"};
    std::array<int, 6> seen{};
    int served = 0;
    int speeding = 0;
    onEachCircuit([&](const Json& entry, const lcd::Track&, const lcd::PitLane& lane) {
        for (const Json& stop : entry.at("stops")) {
            std::size_t next = 0;
            const Json& chances = stop.at("chances");
            lcd::PitStops stops(&lane, lcd::CompoundSlot::Medium, [&] { return chances.at(next++).get<double>(); });
            const Json& frames = stop.at("frames");
            for (std::size_t i = 0; i < frames.size(); i++) {
                const Json& f = frames[i];
                INFO("frame " << i);
                for (const Json& order : f[1]) {
                    const std::string what = order[0];
                    if (what == "order")
                        stops.order({static_cast<lcd::CompoundSlot>(order[1].get<int>()), order[2].get<bool>(),
                                     order[3].get<bool>()});
                    else if (what == "limiter")
                        stops.toggleLimiter();
                    else if (what == "reset")
                        stops.reset(static_cast<lcd::CompoundSlot>(order[1].get<int>()));
                    else if (what == "tow")
                        stops.towing(order[1].get<double>(), order[2].get<double>());
                    else
                        stops.endTow();
                }
                const double speed = f[4].get<double>();
                const lcd::PitStops::Step step = stops.update({.seconds = f[0].get<double>(),
                                                               .spot = spotOf(f[2]),
                                                               .s = f[3].get<double>(),
                                                               .speed = speed,
                                                               .damage = f[5].get<double>(),
                                                               .punctures = f[6].get<int>()});
                const lcd::PitReading& r = step.reading;
                const auto phase = static_cast<std::size_t>(r.phase);
                seen[phase]++;
                REQUIRE(phases[phase] == f[7].get<std::string>());
                CHECK(r.limiter == f[8].get<bool>());
                CHECK(same(r.limitKmh, f[9]));
                CHECK(r.overLimit == f[10].get<bool>());
                CHECK(r.speedingCalls == f[11].get<int>());
                CHECK(r.toBox.has_value() == !f[12].is_null());
                if (r.toBox && !f[12].is_null())
                    CHECK(same(*r.toBox, f[12]));
                CHECK(r.toEntry.has_value() == !f[13].is_null());
                if (r.toEntry && !f[13].is_null()) {
                    CHECK(same(*r.toEntry, f[13]));
                    CHECK(r.entryOnRight == (f[14] == "right"));
                }
                CHECK(r.box == f[15].get<std::size_t>());
                CHECK(same(r.left, f[16]));
                CHECK(same(r.total, f[17]));
                CHECK(same(r.repair, f[18]));
                CHECK(static_cast<int>(r.orders.compound) == f[19].get<int>());
                CHECK(r.orders.repair == f[20].get<bool>());
                CHECK(r.orders.boxing == f[21].get<bool>());
                CHECK(r.stops == f[22].get<int>());
                CHECK(step.speeding == f[23].get<bool>());
                speeding += step.speeding;
                REQUIRE(step.served.has_value() == !f[24].is_null());
                if (step.served) {
                    served++;
                    CHECK(static_cast<int>(step.served->compound) == f[24][0].get<int>());
                    CHECK(step.served->repair == f[24][1].get<bool>());
                }
                CHECK(stops.holdsCar() == f[25].get<bool>());
                CHECK(lcd::pitBoxShown(r) == f[26].get<bool>());
                CHECK(lcd::pitGuideShown(r) == f[27].get<bool>());
                lcd::PlayerInput input;
                input.throttle = f[28][0].get<double>();
                input.brake = f[28][1].get<double>();
                input.steer = 0.4;
                input.shiftUp = true;
                stops.hold(input, speed);
                CHECK(same(input.throttle, f[29][0]));
                CHECK(same(input.brake, f[29][1]));
                CHECK(input.steer.has_value() != stops.holdsCar());
                CHECK(input.shiftUp != stops.holdsCar());
            }
            CHECK(next == chances.size());
        }
    });
    CHECK(served > 0);
    if (!ownCircuit()) {
        for (const int times : seen)
            CHECK(times > 0);
        CHECK(speeding > 0);
    }
}

TEST_CASE("the limiter works without a pit lane, and nothing else does") {
    lcd::PitStops stops(nullptr, lcd::CompoundSlot::Soft, [] { return 0.5; });
    stops.order({.boxing = true});
    CHECK(stops.update({.seconds = 0.1, .spot = std::nullopt, .speed = 40.0}).reading.phase == lcd::PitPhase::Track);
    CHECK(!stops.limiter());
    stops.toggleLimiter();
    CHECK(*stops.limiter() == doctest::Approx(60.0 / 3.6));
    lcd::PlayerInput input;
    input.throttle = 1.0;
    stops.hold(input, 40.0);
    CHECK(input.throttle == 0.0);
    CHECK(input.brake == 0.5);
    CHECK(stops.box() == nullptr);

    // Before a rolling start's green flag
    stops.formation = {.pace = 15.0, .assisted = false};
    CHECK(*stops.limiter() == 15.0);
    stops.formation->pace = 20.0;
    CHECK(*stops.limiter() == doctest::Approx(60.0 / 3.6));
    stops.releaseLimiter();
    CHECK(!stops.limiterOn());
    CHECK(!stops.limiter());
    stops.formation->assisted = true;
    CHECK(*stops.limiter() == 20.0);
    CHECK(!stops.limiterOn());
}

TEST_CASE("a race says how many stops it asks for, and which box is the player's") {
    onEachCircuit([](const Json&, const lcd::Track&, const lcd::PitLane& lane) {
        lcd::PitStops stops(&lane, lcd::CompoundSlot::Soft, [] { return 0.5; });
        const auto read = [&stops] { return stops.update({.seconds = 0.1, .spot = std::nullopt}).reading; };
        CHECK(read().required == 0);
        CHECK(!read().twoCompounds);
        if (lane.boxes.size() > 2) {
            stops.inRace(lcd::PitStops::Asked{.required = 2, .twoCompounds = true, .box = 1});
            CHECK(stops.box() == &lane.boxes[1]);
            CHECK(read().required == 2);
            CHECK(read().twoCompounds == false);
            stops.inRace(lcd::PitStops::Asked{.required = 2, .box = 1, .tyres = lcd::CompoundSlot::Hard});
            CHECK(!read().twoCompounds);
            CHECK(stops.used().satisfied());
            stops.reset(lcd::CompoundSlot::Hard);
            CHECK(!stops.used().satisfied());
            stops.inRace(std::nullopt);
            CHECK(stops.box() == &lane.boxes[lcd::playersBox(lane)]);
        }
    });
    lcd::CompoundsUsed used;
    used.start(lcd::CompoundSlot::Medium);
    used.add(lcd::CompoundSlot::Medium);
    CHECK(!used.satisfied());
    used.add(lcd::CompoundSlot::Intermediate);
    CHECK(used.satisfied());
    used.start(lcd::CompoundSlot::Wet);
    CHECK(used.satisfied());
    // Not in a race's first lap or its last, or one in ten minutes
    CHECK(lcd::possibleStops(3, 5, 0) == 3);
    CHECK(lcd::possibleStops(3, 4, 0) == 2);
    CHECK(lcd::possibleStops(3, 1, 0) == 0);
    CHECK(lcd::possibleStops(3, 1, 25) == 2);
    CHECK(lcd::lapsIn(10, 100.0) == 7);
    CHECK(lcd::lapsIn(10, 0.0) == 1);
    CHECK(lcd::lapsIn(90, 1.0) == 99);
}

TEST_CASE("the crew's times are the web's") {
    if (ownCircuit())
        return;
    for (const Json& c : reference().at("chances")) {
        int n = 0;
        CHECK(same(lcd::tyreChangeSeconds([&] { return c[static_cast<std::size_t>(n++)].get<double>(); }), c[2]));
    }
    for (const Json& r : reference().at("repairs"))
        CHECK(same(lcd::repairSeconds(r[0].get<double>(), r[1].get<int>()), r[2]));
}

TEST_CASE("a car that can't go on is found out as in the web") {
    if (ownCircuit())
        return;
    const std::array<std::string, 4> causes{"stalled", "stuck", "off_road", "fuel"};
    std::array<int, 4> seen{};
    lcd::ImmobileWatch watch;
    const Json& frames = reference().at("immobile");
    for (std::size_t i = 0; i < frames.size(); i++) {
        const Json& f = frames[i];
        INFO("frame " << i);
        const auto found = watch.update({.seconds = f[0].get<double>(),
                                         .watched = f[1].get<bool>(),
                                         .kmh = f[2].get<double>(),
                                         .throttle = f[3].get<double>(),
                                         .brake = f[4].get<double>(),
                                         .handbrake = f[5].get<double>(),
                                         .clutch = f[6].get<double>(),
                                         .gear = f[7].get<int>(),
                                         .stalled = f[8].get<bool>(),
                                         .ranDry = f[11].get<bool>(),
                                         .offTrack = f[9].get<bool>()});
        REQUIRE(found.has_value() == !f[10].is_null());
        if (!found)
            continue;
        const auto why = static_cast<std::size_t>(found->why);
        seen[why]++;
        CHECK(causes[why] == f[10][0].get<std::string>());
        CHECK(found->offered == f[10][1].get<bool>());
    }
    for (const int times : seen)
        CHECK(times > 0);
}

TEST_CASE("a tow is asked for and takes its time as in the web") {
    if (ownCircuit())
        return;
    lcd::Tow tow;
    int done = 0;
    const Json& frames = reference().at("tows");
    for (std::size_t i = 0; i < frames.size(); i++) {
        const Json& f = frames[i];
        INFO("frame " << i);
        if (f[6].get<bool>())
            tow.cancel();
        const double takes = lcd::towSeconds(f[4].get<double>());
        CHECK(same(takes, f[5]));
        const lcd::Tow::Step step = tow.update({.seconds = f[0].get<double>(),
                                                .offered = f[1].get<bool>(),
                                                .held = f[2].get<bool>(),
                                                .asked = f[3].get<bool>(),
                                                .takes = takes / 5.0});
        CHECK(step.started == f[7].get<bool>());
        CHECK(step.done == f[8].get<bool>());
        CHECK(same(step.hold, f[9]));
        REQUIRE(tow.under() == !f[10].is_null());
        if (tow.under()) {
            CHECK(same(tow.left(), f[10][0]));
            CHECK(same(tow.total(), f[10][1]));
        }
        done += step.done;
    }
    CHECK(done > 0);
}
