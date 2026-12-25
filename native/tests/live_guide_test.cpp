#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/live_guide.hpp"
#include "sim/track.hpp"

#include "fingerprint.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <utility>

/// Against the web's, as tools/racing-line-reference.ts has it

namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(kRepository / "native/tests/racing_line_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

const lcd::Track& courseOf(const std::string& name) {
    static const lcd::Track pad(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    static const lcd::Track climb = [] {
        std::ifstream in(kRepository / "native/tests/hilly_track.json");
        Json data = Json::parse(in);
        data["metadata"]["pointToPoint"] = {{"finishS", 2100}, {"endS", 2500}, {"startS", 6000}};
        return lcd::Track(lcd::parseTrack(data.dump(), "hill_climb"));
    }();
    return name == "climb" ? climb : pad;
}

const lcd::CarData& carOf(const std::string& id) {
    static std::map<std::string, lcd::CarData> cars;
    if (const auto found = cars.find(id); found != cars.end())
        return found->second;
    lcd::CarData car = lcd::ownCar(id == "f1" ? "vw-scirocco-gtx" : id);
    if (id == "f1") {
        // One without a plan of its own
        car.planning.reset();
        car.autopilot.line = lcd::RacingLine::F1;
    }
    return cars.emplace(id, std::move(car)).first->second;
}

const lcd::BrakingGuide& guideOf(const std::string& course, const std::string& car, int share) {
    static std::map<std::pair<std::string, std::string>, lcd::CarGuides> made;
    const auto at = made.try_emplace({course, car}, carOf(car), courseOf(course).samples()).first;
    return at->second.at(share);
}

void check(const lcd::BrakingGuide& guide, const Json& hash) {
    Fingerprint seen;
    for (const auto* values : {&guide.plan.speed, &guide.plan.brakingLimit, &guide.zones})
        for (const double value : *values)
            seen.add(value);
    CHECK(seen.matches({"", hash[0], hash[1]}));
}

} // namespace

TEST_CASE("a guide for other grip and mass is the web version's") {
    for (const Json& entry : reference().at("rescaled")) {
        CAPTURE(entry.dump());
        const std::string course = entry.at("course");
        const std::string car = entry.at("car");
        const lcd::BrakingGuide& own = guideOf(course, car, entry.at("share"));
        lcd::BrakingGuide out;
        lcd::rescale(own, entry.at("grip"), entry.at("massRatio"), out);
        check(out, entry.at("hash"));
    }
}

TEST_CASE("the guide follows the car as the web version's") {
    for (const Json& drive : reference().at("followed")) {
        const std::string course = drive.at("course");
        CAPTURE(course);
        lcd::LiveGuide live;
        int frame = 0;
        for (const Json& f : drive.at("frames")) {
            CAPTURE(frame++);
            const std::string car = f[2] == 0 ? "vw-scirocco-gtx" : "nissan-r33-jgtc";
            const lcd::BrakingGuide& own = guideOf(course, car, f[0]);
            // JSON has no NaN
            const double grip =
                f[3].is_null() ? std::numeric_limits<double>::quiet_NaN() : f[3].get<double>();
            const lcd::BrakingGuide& shown = live.update(own, {.grip = grip, .mass = f[4]}, f[5], f[1] == 1);
            REQUIRE(live.solved() == f[6].get<std::uint64_t>());
            if (f.size() > 7)
                check(shown, {f[7], f[8]});
        }
    }
}

TEST_CASE("another car's guide is taken at once, however new the last") {
    const std::string course = "pad";
    const std::string car = "vw-scirocco-gtx";
    const lcd::BrakingGuide& first = guideOf(course, car, 20);
    lcd::LiveGuide live;
    live.update(first, {.grip = 0.8, .mass = first.car.mass}, 0.01, true);
    live.reset();
    // So near the planned car it is that car
    const lcd::BrakingGuide& shown = live.update(first, {.grip = 0.998, .mass = first.car.mass}, 0.01, true);
    CHECK(shown.plan.speed == first.plan.speed);
}

TEST_CASE("braking is as urgent as in the web version") {
    for (const Json& entry : reference().at("urgencies")) {
        const std::string course = entry.at("course");
        const std::string car = entry.at("car");
        CAPTURE(course);
        CAPTURE(car);
        const lcd::BrakingGuide& guide = guideOf(course, car, 20);
        for (const Json& a : entry.at("asked")) {
            CAPTURE(a.dump());
            CHECK(lcd::brakingUrgency(guide, courseOf(course).length(), a[0], a[1], a[2], a[3]) ==
                  a[4].get<double>());
        }
    }
}
