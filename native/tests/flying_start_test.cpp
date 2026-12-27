#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "sim/driven_car.hpp"
#include "sim/flying_start.hpp"
#include "sim/own_pace.hpp"
#include "sim/race_start.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

/// Where a flying lap starts and how fast, against the web's own code to the last bit
/// (tools/flying-start-reference.ts)
namespace {

using Json = nlohmann::json;

Json read(const std::filesystem::path& file) {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / file);
    REQUIRE(in.is_open());
    return Json::parse(in);
}

/// As the tool's: one of the two test circuits begun at another sample, larger or smaller
lcd::Track madeTrack(const Json& circuit) {
    static const Json pad = read("test-content/tracks/test_pad/track_data.json");
    static const Json hilly = read("native/tests/hilly_track.json");
    Json raw = circuit["base"] == "pad" ? pad : hilly;
    for (const char* key : {"pitLane", "sectors", "checkpoints", "boundaries"})
        raw.erase(key);
    for (const char* key : {"turns", "drsZones", "cameras", "spawnGrid"})
        raw[key] = Json::array();
    const double scale = circuit["scale"];
    const std::size_t first = circuit["first"];
    const double length = raw["metadata"]["lengthMeters"];
    const Json old = raw["samples"];
    const double from = old[first]["s"];
    for (std::size_t i = 0; i < old.size(); i++) {
        Json sample = old[(first + i) % old.size()];
        const double s = sample["s"];
        sample["s"] = (s - from + (s < from ? length : 0.0)) * scale;
        for (Json& x : sample["p"])
            x = x.get<double>() * scale;
        raw["samples"][i] = sample;
    }
    raw["metadata"]["lengthMeters"] = length * scale;
    return lcd::Track(lcd::parseTrack(raw.dump(), "made"));
}

/// Road without end, with round spots of something else
class Spotted : public lcd::Ground {
public:
    explicit Spotted(const Json& spots) : spots_(spots) {}
    bool at(lcd::GroundPoint place, double /*from*/, lcd::GroundHit& hit) override {
        hit.surface = lcd::Surface::Road;
        for (const Json& spot : spots_) {
            const double x = place.x - spot[0].get<double>();
            const double z = place.z - spot[1].get<double>();
            if (!(x * x + z * z < spot[2].get<double>() * spot[2].get<double>()))
                continue;
            hit.surface = spot[3] == 1 ? lcd::Surface::Kerb : lcd::Surface::Grass;
            return spot[3] != 2;
        }
        return true;
    }

private:
    Json spots_;
};

std::optional<lcd::Walls> wallsOf(const Json& walls) {
    std::vector<lcd::Vector3> corners;
    for (const Json& w : walls) {
        const lcd::Vector3 a{w[0], w[4], w[1]};
        const lcd::Vector3 b{w[2], w[4], w[3]};
        const lcd::Vector3 aboveA{w[0], w[5], w[1]};
        const lcd::Vector3 aboveB{w[2], w[5], w[3]};
        for (const lcd::Vector3& corner : {a, b, aboveB, a, aboveB, aboveA})
            corners.push_back(corner);
    }
    if (corners.empty())
        return std::nullopt;
    return lcd::Walls(corners);
}

} // namespace

TEST_CASE("flying laps start where and as fast as in the web") {
    static const Json made = read("native/tests/flying_start_reference.json");
    std::size_t moved = 0;
    for (const Json& circuit : made.at("circuits")) {
        CAPTURE(circuit["base"].get<std::string>());
        CAPTURE(circuit["first"].get<int>());
        CAPTURE(circuit["scale"].get<double>());
        const lcd::Track track = madeTrack(circuit);
        const lcd::FlyingStart start = lcd::flyingStart(track);
        REQUIRE(Json{start.s, start.fastest.value_or(-1.0)} == circuit["start"]);

        const auto paceIs = [&](const lcd::OwnPace& pace, const Json& expected) {
            Json is = Json::array();
            for (std::size_t i = 0; i < expected.size(); i++)
                is.push_back(pace.at(static_cast<double>(i) * track.length() / 11.7));
            CHECK(is == expected);
        };
        paceIs(lcd::OwnPace(track, lcd::RacingLine::Gt3, std::nullopt), circuit["nobody"]);
        for (const Json& put : circuit["put"]) {
            CAPTURE(put["car"].get<std::string>());
            const lcd::CarData car = lcd::ownCar(put["car"].get<std::string>());
            paceIs(lcd::OwnPace(track, lcd::drivenLine(car), car.autopilot.paceLimits), put["pace"]);
            lcd::DrivenCar driven(car, track);
            driven.toFlyingStart();
            CHECK(Json{driven.place().s, driven.place().lateral, driven.place().forwards} == put["at"]);
        }

        for (const Json& p : circuit["poses"]) {
            CAPTURE(p.dump());
            Spotted ground(p["spots"]);
            const std::optional<lcd::Walls> walls = wallsOf(p["walls"]);
            const double s = p["s"];
            const lcd::StartPlace at = lcd::startPlace(
                track, p["model"].get<bool>() ? &ground : nullptr, walls ? &*walls : nullptr, s,
                {.footprint = {p["footprint"][0], p["footprint"][1], p["footprint"][2]},
                 .line = [&](double there) { return p["line"][there == s ? 0 : 1].get<double>(); },
                 .low = p["low"],
                 .high = p["high"],
                 .speed = p["speed"]});
            CHECK(Json{at.at.x, at.at.z, at.heading} == p["at"]);
            moved += p["moved"].get<bool>() ? 1 : 0;
        }
    }
    CHECK(moved > 50);
    REQUIRE(made.at("starts").size() == 300);
    std::size_t slowed = 0;
    int k = 0;
    for (const Json& circuit : made.at("starts")) {
        CAPTURE(circuit.dump());
        const lcd::Track track = madeTrack(circuit);
        const lcd::FlyingStart start = lcd::flyingStart(track);
        CHECK(Json{start.s, start.fastest.value_or(-1.0)} == circuit["start"]);
        // A race's rolling start, of a car with a made-up speed of its own
        const Json& rolling = circuit["rolling"];
        const auto own = [k](double s) { return 12.0 + 30.0 * std::abs(lcd::js::sin(s / 90.0 + k)); };
        lcd::RollingStart from = lcd::rollingStart(track, 12);
        CHECK(from.corner.value_or(-1.0) == rolling["corner"].get<double>());
        CHECK(Json(from.places) == rolling["places"]);
        const double all = lcd::rollingSpeed(track, from, own);
        CHECK(all == rolling["speeds"][2].get<double>());
        from.places.resize(3);
        CHECK(lcd::rollingSpeed(track, from, own) == rolling["speeds"][1].get<double>());
        from.places.resize(1);
        CHECK(lcd::rollingSpeed(track, from, own) == rolling["speeds"][0].get<double>());
        slowed += all < lcd::formationLimit(std::nullopt) ? 1 : 0;
        k++;
    }
    CHECK(slowed > 100);
    CHECK(slowed < 300);
}
