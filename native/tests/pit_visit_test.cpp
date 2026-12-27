#include "content/car_file.hpp"
#include "content/model.hpp"
#include "content/pit_road.hpp"
#include "content/track_file.hpp"
#include "sim/pit_crew.hpp"
#include "sim/pit_guide.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

/// Whole visits to the pits against the web's own session, to the last bit (tools/pit-visit-reference.ts): the way in,
/// the limiter, the stop, the new tyres and the way out, and tows
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        // A circuit of one's own, as the tool's CIRCUIT= MODEL= mode wrote it
        const char* own = std::getenv("LCD_PIT_VISIT_REFERENCE");
        std::ifstream in(own ? std::filesystem::path(own) : kRepository / "native/tests/pit_visit_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

std::string text(const std::filesystem::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

/// As `Hash` in the tool
class Hash {
public:
    void add(double value) {
        const std::uint64_t bits = std::isnan(value) ? 0x7ff8000000000000u : std::bit_cast<std::uint64_t>(value);
        for (const std::uint32_t word :
             {static_cast<std::uint32_t>(bits >> 32), static_cast<std::uint32_t>(bits)}) {
            a_ = (a_ ^ word) * 0x01000193u;
            a_ ^= a_ >> 15;
            b_ = (b_ ^ word) * 0x5bd1e995u;
            b_ ^= b_ >> 13;
        }
    }
    std::string text() const {
        std::array<char, 17> out{};
        std::snprintf(out.data(), out.size(), "%08x%08x", a_, b_);
        return out.data();
    }

private:
    std::uint32_t a_ = 0x811c9dc5u;
    std::uint32_t b_ = 0x1234567u;
};

/// Straight between the points, and level before and after them
class Course {
public:
    explicit Course(const Json& points) {
        for (const Json& p : points)
            points_.push_back({p[0], p[1]});
    }
    double at(double t) {
        while (next_ < points_.size() && points_[next_][0] <= t)
            next_++;
        if (next_ == 0)
            return points_.front()[1];
        if (next_ == points_.size())
            return points_.back()[1];
        const auto [a, x] = points_[next_ - 1];
        const auto [b, y] = points_[next_];
        return x + (y - x) * ((t - a) / (b - a));
    }

private:
    std::vector<std::array<double, 2>> points_;
    std::size_t next_ = 0;
};

lcd::CompoundSlot compoundOf(const Json& name) {
    const auto& names = lcd::kCompoundSlotNames;
    const auto found = std::ranges::find(names, name.get<std::string>());
    REQUIRE(found != names.end());
    return static_cast<lcd::CompoundSlot>(found - names.begin());
}

void visit(const Json& v, const lcd::Track& track, const lcd::CircuitColliders& colliders) {
    const double step = 0.002;
    lcd::DrivenCar car(lcd::ownCar("vw-scirocco-gtx"), track, colliders.ground.get(), colliders.walls.get());
    std::size_t rolled = 0;
    lcd::PitCrew crew(car, [&] { return v.at("chances").at(rolled++).get<double>(); });
    // As the tool: how far its wheels have turned tells where a flat spot is
    car.toGrid();
    const Json& placed = v.at("placed");
    car.toPlace(placed[0], placed[1], placed[2], true);

    Course throttle(v["given"]["throttle"]);
    Course brake(v["given"]["brake"]);
    Course steer(v["given"]["steer"]);
    const Json& orders = v.at("orders");
    const Json keys = v.value("limiter", Json::array());
    std::size_t nextOrder = 0;
    std::size_t nextKey = 0;
    double asked = v.value("askTow", std::numeric_limits<double>::infinity());
    const Json& marks = v.at("marks");
    const std::array<std::string, 6> phases{"track", "approach", "lane", "box", "servicing", "released"};
    std::size_t nextMark = 0;
    std::string phase;

    const std::size_t chunk = reference().at("chunk");
    const Json& hashes = v.at("hashes");
    Hash hash;
    const double seconds = v.at("seconds");
    const Json levels = v.value("damage", Json::array());
    const Json hits = v.value("hits", Json::array());
    std::size_t nextLevel = 0;
    std::size_t nextHit = 0;
    for (std::size_t k = 0; static_cast<double>(k) * step < seconds; k++) {
        const double now = static_cast<double>(k) * step;
        for (; nextLevel < levels.size() && levels[nextLevel]["at"].get<double>() <= now; nextLevel++)
            crew.damage().level = lcd::damageLevelNamed(levels[nextLevel]["level"].get<std::string>());
        for (; nextHit < hits.size() && hits[nextHit]["at"].get<double>() <= now; nextHit++) {
            const Json& h = hits[nextHit];
            crew.damage().hit({.left = h["x"], .forward = h["z"], .speed = h["speed"], .wall = h["wall"]});
        }
        if (crew.wrecked()) {
            crew.newRun();
            car.toFlyingStart();
        }
        for (; nextOrder < orders.size() && orders[nextOrder]["at"].get<double>() <= now; nextOrder++) {
            const Json& o = orders[nextOrder];
            crew.stops().order({compoundOf(o["compound"]), o["repair"], o["boxing"]});
        }
        for (; nextKey < keys.size() && keys[nextKey].get<double>() <= now; nextKey++)
            crew.stops().toggleLimiter();
        if (now >= asked) {
            crew.askTow();
            asked = std::numeric_limits<double>::infinity();
        }
        lcd::PlayerInput input;
        input.throttle = throttle.at(now);
        input.brake = brake.at(now);
        input.steer = steer.at(now);
        input.hasClutch = false;
        const bool towHeld = v.contains("tow") && now >= v["tow"][0].get<double>() && now < v["tow"][1].get<double>();
        crew.drive(step, input, towHeld);

        const std::optional<lcd::PitReading> pit = crew.pit();
        if (car.pitLane() != nullptr) {
            REQUIRE(pit);
            const std::string& is = phases[static_cast<std::size_t>(pit->phase)];
            if (is != phase) {
                phase = is;
                // When it changed, in the web's own words
                while (nextMark < marks.size() && std::ranges::find(phases, marks[nextMark][1].get<std::string>()) == phases.end())
                    nextMark++;
                REQUIRE(nextMark < marks.size());
                INFO(is << " after " << now << " s");
                CHECK(marks[nextMark][1] == is);
                CHECK(marks[nextMark][0].get<double>() == now);
                nextMark++;
            }
            for (const double y :
                 {static_cast<double>(pit->phase), pit->limiter ? 1.0 : 0.0, static_cast<double>(pit->speedingCalls),
                  pit->toBox.value_or(-1000.0), pit->toEntry.value_or(-1000.0), pit->left, pit->total,
                  static_cast<double>(pit->orders.compound), pit->orders.boxing ? 1.0 : 0.0,
                  static_cast<double>(pit->stops)})
                hash.add(y);
        }
        const std::optional<lcd::RecoveryReading> recovery = crew.recovery();
        const auto found = recovery ? recovery->found : std::nullopt;
        for (const double y : {found ? static_cast<double>(found->why) : -1.0, found && found->offered ? 1.0 : 0.0,
                               crew.towHold(), recovery && recovery->left ? *recovery->left : -1.0})
            hash.add(y);
        const lcd::VehicleState& state = car.vehicle().state();
        for (const double y : {state.position.x, state.position.y, state.position.z})
            hash.add(y);
        for (const lcd::VehicleWheel& w : state.wheels)
            for (const double y : {w.spin, w.heat.meanSurface, w.pressure, w.coldPressure})
                hash.add(y);
        if (!levels.empty()) {
            const std::optional<lcd::DamageReading>& is = crew.damaged();
            const auto one = [&](double x) { hash.add(is ? x : -1.0); };
            const lcd::DamageReading d = is.value_or(lcd::DamageReading{});
            for (const double x : {d.front, d.rear, d.left, d.right})
                one(x);
            if (is)
                for (const std::size_t w : lcd::kDamageOrder)
                    hash.add(d.suspension[w]);
            if (is)
                for (const std::size_t w : lcd::kDamageOrder)
                    hash.add(d.punctured[w] ? 1.0 : 0.0);
            one(d.overall);
            one(d.out ? 1.0 : 0.0);
            hash.add(d.pull == lcd::DamagePull::Left ? 0.0 : d.pull == lcd::DamagePull::Right ? 1.0 : -1.0);
        }
        for (const double y : {car.place().s, car.place().forwards, car.times().now, car.times().counts ? 0.0 : 1.0,
                               car.place().offTrack ? 1.0 : 0.0, static_cast<double>(car.compound())})
            hash.add(y);
        if ((k + 1) % chunk == 0)
            REQUIRE_MESSAGE(hash.text() == hashes.at((k + 1) / chunk - 1).get<std::string>(), "in the steps to ", now,
                            " s");
    }
    CHECK(rolled == v.at("chances").size());
}

} // namespace

TEST_CASE("visits to the pits are the web's to the step") {
    for (const Json& circuit : reference().at("circuits")) {
        const auto [track, file] = [&]() -> std::pair<lcd::TrackData, std::filesystem::path> {
            if (circuit.contains("circuitFile"))
                return {lcd::parseTrack(text(circuit["circuitFile"].get<std::string>()), "own"),
                        circuit["file"].get<std::string>()};
            Json raw = Json::parse(text(kRepository / "test-content/tracks/test_pad/track_data.json"));
            if (!circuit.contains("pits"))
                return {lcd::parseTrack(raw.dump(), "test_pad"), {}};
            const Json made = Json::parse(text(kRepository / "native/tests/pit_road_reference.json"))
                                  .at("circuits")
                                  .at(circuit["pits"].get<std::size_t>());
            raw["pitLane"] = made["pitLane"];
            raw["metadata"]["mesh"] = made["mesh"];
            return {lcd::parseTrack(raw.dump(), "pad"), kRepository / made["file"].get<std::string>()};
        }();
        const lcd::Track lap(track);
        const lcd::CircuitColliders colliders =
            file.empty() ? lcd::CircuitColliders{} : lcd::circuitColliders(lcd::loadModel(file), lap);
        for (const Json& v : circuit.at("visits")) {
            const std::string name =
                v.at("name").get<std::string>() + (circuit.contains("pits") ? " in lane " + circuit["pits"].dump() : "");
            SUBCASE(name.c_str()) {
                visit(v, lap, colliders);
            }
        }
    }
}
