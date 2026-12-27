#include "fingerprint.hpp"

#include "core/jsmath.hpp"
#include "hud/hud_notices.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

#include "hud_notices_reference.inc"

using namespace lcd;

constexpr double kNone = -1e300;

double levelOf(std::optional<hud::LowFuel> level) {
    return level ? static_cast<double>(*level) : 0.0;
}

/// The tool's made-up drives, drawn in its order
struct Cases {
    Inputs in;

    bool chance(double share) { return in.within(0.0, 1.0) < share; }

    std::vector<double> goingWrongWay(std::uint32_t i) {
        std::optional<double> moved;
        if (!chance(0.1))
            moved = chance(0.3) ? in.at(i) : in.around(-5.0, 5.0);
        const bool onRoad = chance(0.8);
        return {hud::goingWrongWay(moved, onRoad, in.around(4.0, 7.0)) ? 1.0 : 0.0};
    }

    std::vector<double> fuelLaps(std::uint32_t i) {
        const double fuel = chance(0.2) ? in.at(i) : in.around(0.0, 5.0);
        std::optional<double> perLap;
        if (!chance(0.1))
            perLap = chance(0.2) ? in.around(-0.02, 0.03) : in.around(0.0, 4.0);
        const std::optional<double> laps = hud::fuelLaps(fuel, perLap);
        const double some = chance(0.2) ? 0.5 * std::floor(in.within(0.0, 5.0)) : in.around(0.0, 2.0);
        return {laps.value_or(kNone), levelOf(hud::lowFuelLevel(laps)), levelOf(hud::lowFuelLevel(some))};
    }

    std::vector<double> wrongWayDrive() {
        hud::WrongWayWatch watch;
        const double length = chance(0.05) ? in.around(-10.0, 10.0) : in.within(300.0, 6000.0);
        std::vector<double> out;
        double now = in.within(0.0, 1e6);
        double s = in.within(0.0, 1.0) * length;
        double speed = in.within(-60.0, 60.0);
        bool onRoad = true;
        bool active = true;
        std::uint64_t runId = 0;
        const int steps = static_cast<int>(std::floor(in.within(100.0, 1500.0)));
        for (int k = 0; k < steps; k++) {
            double dt = in.within(4.0, 50.0);
            if (chance(0.003))
                dt = in.within(900.0, 1100.0);
            if (chance(0.001))
                dt = -dt;
            now += dt;
            if (chance(0.006))
                speed = in.within(-60.0, 60.0);
            if (chance(0.004))
                speed = in.within(-8.0, 1.0);
            if (chance(onRoad ? 0.002 : 0.05))
                onRoad = !onRoad;
            if (chance(active ? 0.001 : 0.05))
                active = !active;
            if (chance(0.0005))
                runId++;
            s += (speed * dt) / 1000.0;
            if (chance(0.001))
                s += in.within(-300.0, 300.0);
            if (s >= length)
                s -= length;
            if (s < 0.0)
                s += length;
            const double shown = chance(0.0005) ? in.around(-10.0, length) : s;
            const double told = chance(0.5) ? speed : std::abs(speed);
            out.push_back(watch.update({now, shown, length, told, onRoad, active, runId}) ? 1.0 : 0.0);
        }
        return out;
    }

    std::vector<double> lowFuelDrive() {
        hud::LowFuelWatch watch;
        std::vector<double> out;
        double now = in.within(0.0, 1e6);
        std::optional<double> perLap;
        if (!chance(0.3))
            perLap = in.within(0.5, 4.0);
        double fuel = in.within(0.0, 3.0) * perLap.value_or(2.0);
        std::uint64_t runId = 0;
        std::optional<double> toGo;
        bool active = true;
        const int steps = static_cast<int>(std::floor(in.within(100.0, 1500.0)));
        for (int k = 0; k < steps; k++) {
            now += chance(0.002) ? in.around(-7000.0, 7000.0) : in.within(4.0, 200.0);
            fuel -= in.within(0.0, 0.01);
            if (chance(0.005))
                fuel += in.within(0.0, 4.0);
            if (chance(0.005)) {
                if (chance(0.2))
                    perLap.reset();
                else
                    perLap = chance(0.1) ? in.around(-0.02, 0.03) : in.within(0.5, 4.0);
            }
            if (chance(0.001))
                runId++;
            if (chance(0.01))
                toGo = chance(0.5) ? std::nullopt : std::optional(in.within(0.0, 2.0));
            if (chance(active ? 0.001 : 0.05))
                active = !active;
            const auto notice = watch.update(now, fuel, perLap, runId, toGo, active);
            out.push_back(notice ? static_cast<double>(notice->level) : 0.0);
            out.push_back(notice ? notice->lapsLeft : kNone);
        }
        return out;
    }

    std::vector<double> fuelUseDrive() {
        hud::FuelUse use;
        std::vector<double> out;
        std::uint64_t runId = 0;
        int lap = static_cast<int>(std::floor(in.within(0.0, 3.0)));
        double fuel = in.within(2.0, 40.0);
        const double burn = chance(0.1) ? 0.0 : in.within(0.0, 0.3);
        const int steps = static_cast<int>(std::floor(in.within(50.0, 400.0)));
        for (int k = 0; k < steps; k++) {
            fuel = std::max(0.0, fuel - burn * in.within(0.5, 1.5));
            if (chance(0.1))
                lap++;
            if (chance(0.005))
                lap += chance(0.5) ? 1 : -1;
            if (chance(0.01))
                fuel += in.within(0.0, 20.0);
            if (chance(0.01))
                fuel += in.within(0.4, 0.6);
            if (chance(0.01))
                runId++;
            use.update(runId, lap, js::round(fuel * 100.0) / 100.0);
            out.push_back(use.perLap().value_or(kNone));
        }
        return out;
    }
};

struct Function {
    std::string name;
    std::function<std::vector<double>(Cases&, std::uint32_t)> f;
};

} // namespace

TEST_CASE("the HUD's warnings do as the web version's") {
    const std::vector<Function> functions = {
        {"goingWrongWay", [](Cases& c, std::uint32_t i) { return c.goingWrongWay(i); }},
        {"fuelLaps", [](Cases& c, std::uint32_t i) { return c.fuelLaps(i); }},
        {"wrongWayWatch",
         [](Cases& c, std::uint32_t i) { return i % 100 == 0 ? c.wrongWayDrive() : std::vector<double>{}; }},
        {"lowFuelWatch",
         [](Cases& c, std::uint32_t i) { return i % 100 == 0 ? c.lowFuelDrive() : std::vector<double>{}; }},
        {"fuelUse",
         [](Cases& c, std::uint32_t i) { return i % 100 == 0 ? c.fuelUseDrive() : std::vector<double>{}; }},
    };
    REQUIRE(functions.size() == std::size(kReferences));
    for (std::size_t k = 0; k < functions.size(); k++) {
        CAPTURE(functions[k].name);
        REQUIRE(functions[k].name == kReferences[k].name);
        Cases cases;
        Fingerprint print;
        for (int i = 0; i < kReferenceCount; i++)
            for (const double y : functions[k].f(cases, static_cast<std::uint32_t>(i)))
                print.add(y);
        CHECK(print.matches(kReferences[k]));
    }
}

TEST_CASE("the wrong-way notice comes after two seconds and goes at once") {
    hud::WrongWayWatch watch;
    hud::WrongWayWatch::Frame f;
    f.lapLength = 1000.0;
    f.s = 20.0;
    // Backwards over the line at 72 km/h: a second to know it, two more to be sure
    f.speed = 20.0;
    double first = 0.0;
    for (int k = 0; k < 400 && first == 0.0; k++) {
        f.nowMs += 10.0;
        f.s = std::fmod(f.s - 0.2 + 1000.0, 1000.0);
        if (watch.update(f))
            first = f.nowMs;
    }
    CHECK(first == doctest::Approx(3010.0).epsilon(0.05));
    // Turned round
    for (int k = 0; k < 11; k++) {
        f.nowMs += 10.0;
        f.s += 0.2;
        watch.update(f);
    }
    CHECK(!watch.update(f));
}

TEST_CASE("a car put elsewhere, or nowhere, starts the wrong-way notice over") {
    // Backwards at 72 km/h, a reading each tenth of a second, until the notice is up
    const auto backwards = [](hud::WrongWayWatch& watch, hud::WrongWayWatch::Frame& f, int readings) {
        bool shown = false;
        for (int k = 0; k < readings; k++) {
            f.nowMs += 125.0;
            f.s -= 2.5;
            shown = watch.update(f);
        }
        return shown;
    };
    hud::WrongWayWatch::Frame f;
    f.lapLength = 5000.0;
    f.s = 4000.0;
    f.speed = -20.0;
    // Back by 23 m in an eighth of a second it may have driven, by 24 m it was put there (150 m/s, and 5 m)
    for (const double jump : {23.0, 24.0}) {
        CAPTURE(jump);
        hud::WrongWayWatch watch;
        REQUIRE(backwards(watch, f, 30));
        f.nowMs += 125.0;
        f.s -= jump;
        CHECK(watch.update(f) == (jump == 23.0));
    }
    // A place that is no number: three seconds again, not two
    hud::WrongWayWatch watch;
    REQUIRE(backwards(watch, f, 30));
    hud::WrongWayWatch::Frame broken = f;
    broken.s = std::numeric_limits<double>::quiet_NaN();
    CHECK(!watch.update(broken));
    CHECK(!backwards(watch, f, 22));
    CHECK(backwards(watch, f, 4));
}

TEST_CASE("low fuel is called once for each level") {
    hud::FuelUse use;
    // The lap out of the grid is no full one; then 2 kg a lap
    use.update(1, 1, 20.0);
    use.update(1, 2, 19.0);
    CHECK(!use.perLap());
    use.update(1, 3, 17.0);
    CHECK(use.perLap() == 2.0);
    use.update(1, 3, 30.0);
    CHECK(!use.perLap());

    hud::LowFuelWatch watch;
    CHECK(!watch.update(0.0, 3.0, 2.0, 1));
    const auto low = watch.update(100.0, 2.9, 2.0, 1);
    REQUIRE(low);
    CHECK(low->level == hud::LowFuel::Low);
    CHECK(watch.update(6099.0, 2.5, 2.0, 1)->lapsLeft == low->lapsLeft);
    CHECK(!watch.update(6100.0, 2.5, 2.0, 1));
    CHECK(watch.update(9000.0, 0.9, 2.0, 1)->level == hud::LowFuel::Critical);
    CHECK(!watch.update(16000.0, 0.8, 2.0, 1));
    // Nothing without a use
    CHECK(!watch.update(17000.0, 0.8, std::nullopt, 1));
}
