// The radar, the names over the cars and the gaps to those next in the order against what the web version
// makes of the same made-up fields (tests/cars_about_reference.inc, from tools/cars-about-reference.ts)
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "fingerprint.hpp"
#include "hud/cars_about.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

using namespace lcd;
using namespace lcd::hud;

namespace {

#include "cars_about_reference.inc"

class Made {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    std::size_t pick(double n) { return static_cast<std::size_t>(in.within(0.0, n)); }
    Inputs in;
};

void addText(Fingerprint& print, const std::string& text) {
    print.add(static_cast<double>(text.size()));
    for (const char c : text)
        print.add(static_cast<unsigned char>(c));
}

std::string pointAt(const RadarArc& arc, double angle) {
    return js::toFixed(js::cos(angle) * arc.radius, 2) + " " + js::toFixed(-js::sin(angle) * arc.radius, 2);
}

} // namespace

TEST_CASE("the radar shows the cars that the web version's shows, as it does") {
    Made made;
    Fingerprint print;
    int beside = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        std::vector<RadarBlip> blips(made.pick(7.0));
        for (std::size_t n = 0; n < blips.size(); n++) {
            const double reach = made.chance(0.5) ? 9.0 : 32.0;
            blips[n].car = n;
            blips[n].x = made.chance(0.03) ? 0.0 : made.in.within(-reach, reach);
            blips[n].z = made.chance(0.03) ? 0.0 : made.in.within(-reach, reach);
        }
        if (blips.size() > 1 && made.chance(0.1)) {
            blips[1].x = blips[0].x;
            blips[1].z = blips[0].z * made.in.within(-1.2, 1.2);
        }
        const Radar radar = radarOf(blips);
        print.add(static_cast<double>(radar.cars.size()));
        print.add(radar.opacity);
        for (const Radar::Car& car : radar.cars)
            for (const double v : {static_cast<double>(car.blip.car), car.distance, car.opacity,
                                   static_cast<double>(car.overlap), static_cast<double>(car.side)})
                print.add(v);
        for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
            print.add(side ? static_cast<double>(*side) : -1.0);
            if (!side)
                continue;
            beside++;
            const RadarArc arc = radarArc(radar.cars[*side]);
            const std::string r = js::toFixed(arc.radius, 2);
            addText(print,
                    "M " + pointAt(arc, arc.from) + " A " + r + " " + r + " 0 0 0 " + pointAt(arc, arc.to));
        }
    }
    CHECK(print.matches(kReferences[0]));
    CHECK(beside > 1000);
}

TEST_CASE("the names over the cars are where the web version draws them") {
    Made made;
    Fingerprint print;
    CarNames names;
    std::vector<CarNames::Car> cars;
    RaceState race;
    std::size_t shown = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 50 == 0) {
            names.clear();
            const double spread = made.chance(0.5) ? 40.0 : 200.0;
            cars.assign(1 + made.pick(24.0), {});
            for (std::size_t n = 0; n < cars.size(); n++) {
                cars[n].car = n;
                const double longest = made.chance(0.2) ? 26.0 : 10.0;
                cars[n].label = std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ").substr(0, 1 + made.pick(longest)) +
                                std::to_string(n);
                cars[n].place.x = made.in.within(-spread, spread);
                cars[n].place.y = made.in.within(-2.0, 2.0);
                cars[n].place.z = made.in.within(-spread, spread);
            }
            race.order.assign(cars.size(), {});
            for (std::size_t n = 0; n < cars.size(); n++) {
                race.order[n].car = n;
                if (!made.chance(0.3))
                    race.order[n].best = 60000.0 + static_cast<double>(made.pick(8.0));
            }
            RaceState::Standing player;
            player.car = cars.size();
            const auto at = static_cast<std::ptrdiff_t>(made.pick(static_cast<double>(cars.size() + 1)));
            if (made.chance(0.5))
                player.best = 60000.0;
            race.order.insert(race.order.begin() + at, player);
        }
        for (CarNames::Car& car : cars) {
            car.place.x += made.in.within(-0.5, 0.5);
            car.place.z += made.in.within(-0.5, 0.5);
        }
        CarNames::View view;
        view.eye.x = made.in.within(-3.0, 3.0);
        view.eye.y = made.in.within(0.5, 4.0);
        view.eye.z = made.in.within(-3.0, 3.0);
        Vector3 to;
        to.x = made.in.within(-20.0, 20.0);
        to.y = made.in.within(-1.0, 2.0);
        to.z = made.in.within(8.0, 30.0);
        view.tangent = std::tan(made.in.within(25.0, 90.0) * std::numbers::pi / 360.0);
        view.width = 600.0 + static_cast<double>(made.pick(1400.0));
        view.height = 400.0 + static_cast<double>(made.pick(700.0));
        view.ahead = normalized(to - view.eye);
        view.right = normalized(cross(view.ahead, {0.0, 1.0, 0.0}));
        view.up = cross(view.right, view.ahead);
        const bool racing = made.chance(0.8);
        const std::vector<NameRank> ranks = nameRanks(race);
        for (CarNames::Car& car : cars) {
            car.rank = racing ? ranks[car.car].rank : 0;
            car.fastest = racing && ranks[car.car].fastest;
        }
        const std::vector<CarName> seen = names.look(cars, view);
        shown += seen.size();
        print.add(static_cast<double>(seen.size()));
        const auto rounded = [](double v) { return js::round(v * 1000.0) / 1000.0; };
        for (const CarName& name : seen)
            for (const double v :
                 {static_cast<double>(name.car), rounded(name.x), rounded(name.y), rounded(name.opacity),
                  static_cast<double>(name.rank), name.fastest ? 1.0 : 0.0})
                print.add(v);
    }
    CHECK(print.matches(kReferences[1]));
    CHECK(shown > 50000);
}

TEST_CASE("the gaps to those next in the order read as the web version's") {
    Made made;
    Fingerprint print;
    const auto side = [&]() -> std::optional<Split> {
        if (made.chance(0.1))
            return std::nullopt;
        Split split;
        split.gap = made.chance(0.8) ? made.in.within(0.0, 12.0) : made.in.within(0.0, 300.0);
        if (!made.chance(0.2)) {
            if (made.chance(0.3))
                split.grew = (static_cast<double>(made.pick(5.0)) - 2.0) * 0.05;
            else
                split.grew = made.in.within(-0.3, 0.3);
        }
        return split;
    };
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 10 != 0)
            continue;
        const std::optional<Split> ahead = side();
        const std::optional<Split> behind = side();
        print.add((ahead ? 1.0 : 0.0) + (behind ? 1.0 : 0.0));
        for (const bool first : {true, false}) {
            const std::optional<Split>& split = first ? ahead : behind;
            if (!split)
                continue;
            const SplitLine line = splitLine(*split, first);
            print.add(line.trend);
            addText(print, (first ? "Ahead|AAA|" : "Behind|BBB|") + line.gap +
                               (line.change.empty() ? "" : "|" + line.change));
        }
    }
    CHECK(print.matches(kReferences[2]));
}

TEST_CASE("the radar sees the others from the player's seat") {
    // The player looks along + x, a quarter turn to the left of + z
    const Quaternion turn = aroundAxis({0.0, 1.0, 0.0}, std::numbers::pi / 2.0);
    const Vector3 place{100.0, 5.0, 50.0};
    const auto blip = radarBlip(3, place + Vector3{4.0, 0.0, 2.0}, turn, place, turn);
    REQUIRE(blip);
    CHECK(blip->car == 3);
    CHECK(blip->z == doctest::Approx(4.0));
    CHECK(blip->x == doctest::Approx(2.0));
    CHECK(blip->yaw == doctest::Approx(0.0).scale(1.0));
    // One that points to the player's right
    const auto across = radarBlip(0, place, Quaternion{}, place, turn);
    REQUIRE(across);
    CHECK(across->yaw == doctest::Approx(std::numbers::pi / 2.0));
    CHECK(radarBlip(0, place + Vector3{30.0, 0.0, 0.0}, turn, place, turn));
    CHECK_FALSE(radarBlip(0, place + Vector3{30.01, 0.0, 0.0}, turn, place, turn));
}

TEST_CASE("the Racing line's radar has the cars within its ring") {
    const double far = kBesideRange + Radar::kCarLength / 2.0;
    CHECK(besideRange({.car = 0, .x = -9.4, .z = far - 0.1}));
    CHECK(besideRange({.car = 0, .x = 9.4, .z = 0.1 - far}));
    CHECK_FALSE(besideRange({.car = 0, .x = 9.6}));
    CHECK_FALSE(besideRange({.car = 0, .z = far + 0.1}));
    CHECK_FALSE(besideRange({.car = 0, .z = -far - 0.1}));
}

TEST_CASE("a name follows a picture that is moved aside") {
    CarNames names;
    CarNames::View view{.eye = {},
                        .right = {1.0, 0.0, 0.0},
                        .up = {0.0, 1.0, 0.0},
                        .ahead = {0.0, 0.0, -1.0},
                        .tangent = 0.5,
                        .width = 1600.0,
                        .height = 900.0};
    const std::vector<CarNames::Car> cars{{.car = 0, .place = {0.0, -1.55, -20.0}, .label = "ABC"}};
    REQUIRE(names.look(cars, view).size() == 1);
    CHECK(names.look(cars, view)[0].x == 800.0);
    CHECK(names.look(cars, view)[0].y == 450.0);
    view.shiftX = 0.1;
    view.shiftY = 0.2;
    CHECK(names.look(cars, view)[0].x == doctest::Approx(960.0));
    CHECK(names.look(cars, view)[0].y == doctest::Approx(270.0));
}

TEST_CASE("names: places of cars whose numbers are higher than there are cars") {
    RaceState race;
    race.order.resize(2);
    race.order[0].car = 63;
    race.order[0].best = 60'000.0;
    race.order[1].car = 5;
    const std::vector<NameRank> ranks = nameRanks(race);
    REQUIRE(ranks.size() == 64);
    CHECK(ranks[63].rank == 1);
    CHECK(ranks[63].fastest);
    CHECK(ranks[5].rank == 2);
    CHECK_FALSE(ranks[5].fastest);
    CHECK(ranks[1].rank == 0);
}
