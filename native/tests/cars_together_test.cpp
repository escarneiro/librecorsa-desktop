#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/car_contact.hpp"
#include "sim/car_wake.hpp"
#include "sim/cars_together.hpp"
#include "sim/day_clock.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// The air behind cars and what touching does to them, against the web's own code to the last bit
/// (tools/cars-together-reference.ts)
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

std::string text(const std::filesystem::path& file) {
    std::ifstream in(file);
    REQUIRE(in.is_open());
    return {std::istreambuf_iterator<char>(in), {}};
}

const Json& reference() {
    static const Json made = Json::parse(text(kRepository / "native/tests/cars_together_reference.json"));
    return made;
}

/// As `Hash` in the tool
class Hash {
public:
    void add(double value) {
        const std::uint64_t bits =
            std::isnan(value) ? 0x7ff8000000000000u : std::bit_cast<std::uint64_t>(value);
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

lcd::WakeCar wakeCar(const Json& row) {
    return {row[0], row[1], row[2]};
}

lcd::ContactBody body(const Json& row) {
    const auto at = [&](std::size_t i) { return row.at(i).get<double>(); };
    return {.at = {at(0), at(2)},
            .height = at(1),
            .forward = {at(3), at(4)},
            .velocity = {at(5), at(6)},
            .turning = at(7),
            .mass = at(8),
            .yawInertia = at(9),
            .box = {.halfLength = at(10), .halfWidth = at(11), .ahead = at(12)}};
}

struct Rider {
    std::unique_ptr<lcd::DrivenCar> car;
    std::optional<std::array<Course, 3>> given;
    /// Nobody can touch it between these times
    double away = 0.0;
    double back = 0.0;
};

void drive(const Json& d, const lcd::Track& track) {
    constexpr double kStep = 0.002;
    // What a knock is to a computer driver, and a hard one (the web's `ai-car-control.ts`)
    constexpr double kKnockTurn = 0.18;
    constexpr double kKnockAside = 0.9;
    std::vector<Rider> riders;
    for (const Json& row : d.at("cars")) {
        Rider& r = riders.emplace_back();
        r.car = std::make_unique<lcd::DrivenCar>(lcd::ownCar(row.at("car").get<std::string>()), track);
        if (row.contains("autopilot")) {
            r.car->autopilotDrives = true;
            r.car->autopilot().pace = row["autopilot"];
        } else {
            const Json& g = row.at("given");
            r.given = std::array{Course(g["throttle"]), Course(g["brake"]), Course(g["steer"])};
        }
        if (row.contains("away")) {
            r.away = row["away"][0];
            r.back = row["away"][1];
        }
        r.car->toGrid();
        const Json& at = row.at("at");
        r.car->toPlace(at[0], at[2], at[1]);
        if (d.contains("weather"))
            r.car->setWeather({track.length(),
                               {.kind = lcd::weatherOf(d["weather"].get<std::string>()).value(),
                                .hour = lcd::hourOf("midday").value(),
                                .pace = 1.0,
                                .seed = 3.0}});
    }

    lcd::CarsTogether together(track);
    const std::size_t chunk = reference().at("chunk");
    const Json& hashes = d.at("hashes");
    const double seconds = d.at("seconds");
    Hash hash;
    std::vector<lcd::DrivenCar*> all;
    for (const Rider& r : riders)
        all.push_back(r.car.get());
    for (std::size_t k = 0; static_cast<double>(k) * kStep < seconds; k++) {
        const double now = static_cast<double>(k) * kStep;
        together.stirAir(all);
        std::vector<lcd::DrivenCar*> touchable = all;
        for (std::size_t i = 0; i < riders.size(); i++) {
            Rider& r = riders[i];
            lcd::PlayerInput input;
            input.hasClutch = false;
            if (r.given) {
                input.throttle = (*r.given)[0].at(now);
                input.brake = (*r.given)[1].at(now);
                input.steer = (*r.given)[2].at(now);
            }
            r.car->drive(kStep, input);
            if (now >= r.away && now < r.back)
                touchable[i] = nullptr;
        }
        const auto touches = together.part(touchable, static_cast<double>(k + 1) * kStep);
        for (const lcd::CarTouch& t : touches) {
            if (t.speed <= 0.5)
                continue;
            // The web says first which was behind
            const std::size_t behind = t.first.ahead >= 0.0 ? 0 : 1;
            const std::size_t front = 1 - behind;
            for (const double y : {static_cast<double>(t.cars[behind]), static_cast<double>(t.cars[front]),
                                   t.speed, std::abs(t.first.ahead), t.first.lateral[behind],
                                   t.first.lateral[front], t.first.across[behind], t.first.across[front]})
                hash.add(y);
        }
        for (std::size_t i = 0; i < riders.size(); i++) {
            for (const lcd::CarTouch& t : touches)
                for (std::size_t side = 0; side < 2; side++) {
                    if (t.cars[side] != i)
                        continue;
                    const double turned = std::abs(t.sides[side].turned);
                    const double aside = t.sides[side].sideways;
                    if (turned > kKnockTurn || aside > kKnockAside || t.speed > 3.0)
                        hash.add(turned > 2.0 * kKnockTurn || aside > 2.0 * kKnockAside || t.speed > 4.0
                                     ? 1.0
                                     : 0.0);
                }
            for (const lcd::CarTouch& t : touches)
                for (std::size_t side = 0; side < 2; side++)
                    if (t.cars[side] == i && t.speed > 1.0)
                        for (const double y : {t.sides[side].left, t.sides[side].forward, t.speed})
                            hash.add(y);
            const lcd::DrivenCar& car = *riders[i].car;
            const lcd::VehicleState& state = car.vehicle().state();
            for (const lcd::Vector3& of : {state.position, state.velocity, state.turning})
                for (const double y : {of.x, of.y, of.z})
                    hash.add(y);
            for (const double y :
                 {state.orientation.x, state.orientation.y, state.orientation.z, state.orientation.w})
                hash.add(y);
            for (const lcd::VehicleWheel& w : state.wheels)
                for (const double y : {w.spin, w.load, w.heat.meanSurface})
                    hash.add(y);
            for (const lcd::VehicleWheel& w : state.wheels)
                hash.add(w.disc.surface);
            for (const double y : {car.place().s, car.place().lateral, car.place().forwards,
                                   car.place().sideways, car.place().turning, car.times().now,
                                   car.place().offTrack ? 1.0 : 0.0, car.vehicle().brakingLostToTow()})
                hash.add(y);
        }
        if ((k + 1) % chunk == 0)
            REQUIRE_MESSAGE(hash.text() == hashes.at((k + 1) / chunk - 1).get<std::string>(),
                            "in the steps to ", now, " s");
    }
}

} // namespace

TEST_CASE("cars together: the air behind others is the web's") {
    int number = 0;
    for (const Json& w : reference().at("wakes")) {
        CAPTURE(number);
        number++;
        std::vector<lcd::WakeCar> cars;
        for (const Json& c : w.at("cars"))
            cars.push_back(wakeCar(c));
        const lcd::Wake is = lcd::wakeAt(wakeCar(w.at("me")), cars, w.at("length"));
        const Json& should = w.at("is");
        CHECK(is.drag == should[0].get<double>());
        CHECK(is.frontDownforce == should[1].get<double>());
        CHECK(is.rearDownforce == should[2].get<double>());
        CHECK(lcd::sprayIn(is, w.at("wetness")) == should[3].get<double>());
    }
    CHECK(number > 500);
    CHECK(lcd::sprayIn({.spray = 1.0}, std::numeric_limits<double>::quiet_NaN()) == 0.0);
}

TEST_CASE("cars together: two boxes that touch part as in the web") {
    int hits = 0;
    int number = 0;
    for (const Json& c : reference().at("contacts")) {
        CAPTURE(number);
        number++;
        const lcd::ContactBody a = body(c.at("a"));
        const lcd::ContactBody b = body(c.at("b"));
        const auto is =
            c.contains("how") ? lcd::contactOf(a, b, c["how"][0], c["how"][1]) : lcd::contactOf(a, b);
        const Json& should = c.at("is");
        REQUIRE(is.has_value() == !should.is_null());
        if (!is)
            continue;
        hits++;
        const std::array<double, 16> ours{is->depth,
                                          is->normal.x,
                                          is->normal.z,
                                          is->speed,
                                          is->at.x,
                                          is->at.z,
                                          is->shoves[0].move.x,
                                          is->shoves[0].move.z,
                                          is->shoves[0].velocity.x,
                                          is->shoves[0].velocity.z,
                                          is->shoves[0].turning,
                                          is->shoves[1].move.x,
                                          is->shoves[1].move.z,
                                          is->shoves[1].velocity.x,
                                          is->shoves[1].velocity.z,
                                          is->shoves[1].turning};
        for (std::size_t i = 0; i < ours.size(); i++) {
            CAPTURE(i);
            CHECK(ours[i] == should.at(i).get<double>());
        }
    }
    CHECK(hits > 300);
    // A car that isn't anywhere touches nothing
    lcd::ContactBody nowhere = body(reference().at("contacts")[0].at("a"));
    const lcd::ContactBody there = nowhere;
    CHECK(lcd::contactOf(nowhere, there));
    nowhere.at.x = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(lcd::contactOf(nowhere, there));
}

TEST_CASE("cars together: one contact does no more to a car than in the web") {
    int cut = 0;
    for (const Json& h : reference().at("held")) {
        const auto hit = lcd::contactOf(body(h.at("a")), body(h.at("b")));
        REQUIRE(hit);
        for (std::size_t side = 0; side < 2; side++) {
            const lcd::Shove is = lcd::heldBack(hit->shoves[side], hit->speed);
            const Json& should = h.at("is").at(side);
            const std::array<double, 5> ours{is.move.x, is.move.z, is.velocity.x, is.velocity.z, is.turning};
            for (std::size_t i = 0; i < ours.size(); i++)
                CHECK(ours[i] == should.at(i).get<double>());
            cut += is.turning != hit->shoves[side].turning ? 1 : 0;
        }
    }
    CHECK(cut > 10);
}

TEST_CASE("cars together: each car's box is the web's") {
    const auto same = [](const lcd::ContactBox& box, const Json& should) {
        CHECK(box.halfLength == should[0].get<double>());
        CHECK(box.halfWidth == should[1].get<double>());
        CHECK(box.ahead == should[2].get<double>());
        CHECK(box.reach() == should[3].get<double>());
    };
    for (const Json& b : reference().at("boxes")) {
        lcd::CarData car = lcd::ownCar(b.at("car").get<std::string>());
        if (!b.at("plan").get<bool>())
            car.chassis.plan.clear();
        CAPTURE(b.at("car").get<std::string>());
        same(lcd::contactBoxOf(car, car.compounds[car.fitted[0]]), b.at("is"));
    }
    same(lcd::boxAround({}), reference().at("none"));
}

TEST_CASE("cars together: drives of cars that touch and tow each other are the web's to the step") {
    const lcd::Track track(
        lcd::parseTrack(text(kRepository / "test-content/tracks/test_pad/track_data.json"), "test_pad"));
    for (const Json& d : reference().at("drives")) {
        const std::string name = d.at("name");
        SUBCASE(name.c_str()) {
            drive(d, track);
        }
    }
}
