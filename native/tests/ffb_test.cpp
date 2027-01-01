#include "fingerprint.hpp"
#include "sim/drive_force.hpp"
#include "sim/ffb_shaper.hpp"
#include "sim/ffb_toolbox.hpp"
#include "sim/force_meter.hpp"

#include "core/jsmath.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace {

#include "ffb_reference.inc"

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kToDegrees = 180.0 / std::numbers::pi;

/// tools/ffb-reference.ts's SHIFT_LIGHTS
constexpr std::array<double, 5> kShiftLights{7000.0, 7250.0, 12050.0, 6500.0, 12350.0};

/// Drawn in the order of tools/ffb-reference.ts: C++ doesn't say in which order it works out arguments
class Draw {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    Inputs in;
};

lcd::FfbSettings settings(Draw& d) {
    lcd::FfbSettings out;
    out.gain = d.chance(0.3) ? 1.0 : d.in.around(-0.2, 2.2);
    out.minForce = d.chance(0.3) ? 0.05 : d.chance(0.3) ? 0.0 : d.in.around(-0.05, 0.25);
    out.curve = d.chance(0.4) ? 1.0 : d.in.around(-0.2, 2.5);
    out.filter = d.chance(0.6) ? 0.0 : d.in.around(-0.01, 0.06);
    out.invert = d.chance(0.2);
    out.collisionGuard = d.chance(0.7);
    out.downforceComp = d.chance(0.5) ? 0.0 : d.in.around(-0.2, 1.3);
    out.damping = d.chance(0.3) ? 0.1 : d.in.around(-0.2, 1.2);
    out.kerb = d.in.around(-0.1, 1.1);
    out.abs = d.in.around(-0.1, 1.1);
    out.slip = d.chance(0.2) ? 0.0 : d.in.around(-0.1, 1.1);
    out.shift = d.chance(0.4) ? 0.0 : d.in.around(-0.1, 1.1);
    return out;
}

/// tools/ffb-reference.ts's MadeUpCar
struct MadeUpCar {
    double torque = 0.0;
    double speed = 0.0;
    double rim = 0.0;
    double rpm = 3000.0;
    double gear = 1.0;
    std::optional<double> impactAt;
    std::array<double, 4> slips{};
    std::array<double, 4> loads{3000.0, 3000.0, 2500.0, 2500.0};
    std::size_t car = 0;
    std::vector<double> samples;
    lcd::FfbTelemetry t;

    void next(Draw& d) {
        const bool jump = d.chance(0.01);
        torque = jump ? d.in.around(-1.5, 1.5) : torque + d.in.within(-0.02, 0.02);
        speed = jump ? d.in.around(-10.0, 330.0) : lcd::js::max(0.0, speed + d.in.within(-0.5, 0.5));
        rpm = jump ? d.in.around(0.0, 14000.0) : rpm + d.in.within(-40.0, 60.0);
        if (d.chance(0.003))
            gear = std::floor(d.in.within(-1.0, 8.0));
        if (d.chance(0.002))
            impactAt = d.chance(0.2) ? std::nullopt : std::optional(d.in.within(0.0, 1e6));
        if (d.chance(0.0005))
            car = static_cast<std::size_t>(std::floor(d.in.within(0.0, static_cast<double>(kShiftLights.size()))));
        for (std::size_t i = 0; i < 4; i++) {
            slips[i] = d.chance(0.01) ? d.in.around(0.0, 2.5) : lcd::js::max(0.0, slips[i] + d.in.within(-0.03, 0.03));
            loads[i] =
                d.chance(0.005) ? d.in.around(-100.0, 9000.0) : lcd::js::max(0.0, loads[i] + d.in.within(-60.0, 60.0));
        }
        const int count = d.chance(0.3) ? 0 : static_cast<int>(std::floor(d.in.within(1.0, 9.0)));
        samples.clear();
        for (int i = 0; i < count; i++)
            samples.push_back(d.chance(0.01) ? d.in.around(-1.5, 1.5) : torque + d.in.within(-0.05, 0.05));
        t.torque = torque;
        t.samples = samples;
        for (std::size_t i = 0; i < 4; i++)
            t.loads[i] = lcd::js::round(loads[i]);
        t.frontDownforce = d.chance(0.5) ? 0.0 : d.in.around(-100.0, 6000.0);
        t.speedKmh = speed;
        t.lateralG = d.chance(0.002) ? d.in.around(-30.0, 30.0) : d.in.within(-3.0, 3.0);
        t.longitudinalG = d.chance(0.002) ? d.in.around(-30.0, 30.0) : d.in.within(-3.0, 3.0);
        const bool grass = d.chance(0.1);
        d.chance(0.5); // Which side: the same here
        t.frontOnGrass = grass;
        const bool kerbed = d.chance(0.1);
        for (double& hit : t.frontKerbHits)
            hit = kerbed ? d.in.around(0.0, 1.0) : 0.0;
        for (double& rate : t.kerbHitRates)
            rate = kerbed ? d.in.around(0.0, 90.0) : 0.0;
        t.absActive = d.chance(0.1);
        t.tractionControlActive = d.chance(0.1);
        t.wallContact = d.chance(0.01);
        t.wallImpactAt = impactAt;
        t.shiftRpm = kShiftLights[car];
        t.throttle = d.chance(0.01) ? d.in.around(-0.2, 1.2) : d.in.within(0.0, 1.0);
        t.rpm = lcd::js::round(rpm);
        t.gear = gear;
        for (std::size_t i = 0; i < 4; i++) {
            t.slips[i].load = t.loads[i];
            t.slips[i].combined = slips[i];
        }
        for (lcd::WheelSlip& slip : t.slips)
            slip.angle = d.in.within(-10.0, 10.0) / kToDegrees;
        for (lcd::WheelSlip& slip : t.slips)
            slip.ratio = d.in.within(-0.3, 0.3);
    }

    std::optional<double> turn(Draw& d) {
        if (d.chance(0.05))
            return std::nullopt;
        rim = d.chance(0.01) ? d.in.around(-600.0, 600.0) : rim + d.in.within(-4.0, 4.0);
        return rim;
    }
};

using Function = std::function<std::vector<double>(Draw&, int)>;

std::map<std::string, Function> functions() {
    std::map<std::string, Function> out;
    const auto one = [](double v) { return std::vector{v}; };
    out["applyFfbCurve"] = [=](Draw& d, int) {
        const double force = d.chance(0.8) ? d.in.around(-1.5, 1.5) : d.in.around(-1e3, 1e3);
        const double curve = d.chance(0.2) ? kNaN : d.in.around(-0.5, 3.0);
        return one(lcd::applyFfbCurve(force, curve));
    };
    out["unapplyFfbCurve"] = [=](Draw& d, int) {
        const double force = d.in.around(-1.5, 1.5);
        const double curve = d.chance(0.2) ? kNaN : d.in.around(-0.5, 3.0);
        return one(lcd::unapplyFfbCurve(force, curve));
    };
    out["ffbCurveSliderValue"] = [=](Draw& d, int) { return one(lcd::ffbCurveSliderValue(d.in.around(-0.5, 4.0))); };
    out["ffbCurveFromSlider"] = [=](Draw& d, int) { return one(lcd::ffbCurveFromSlider(d.in.around(-80.0, 80.0))); };
    out["ffbKneeStart"] = [=](Draw& d, int) { return one(lcd::ffbKneeStart(d.in.around(-0.5, 3.0))); };
    out["applyFfbKnee"] = [=](Draw& d, int) {
        const double force = d.in.around(-3.0, 3.0);
        return one(lcd::applyFfbKnee(force, d.in.around(-0.5, 3.0)));
    };
    out["unapplyFfbKnee"] = [=](Draw& d, int) {
        const double force = d.in.around(-1.5, 1.5);
        return one(lcd::unapplyFfbKnee(force, d.in.around(-0.5, 3.0)));
    };
    out["shapeFfbForce"] = [=](Draw& d, int) {
        const double torque = d.in.around(-1.5, 1.5);
        const lcd::FfbSettings shape = settings(d);
        const std::optional<double> speed = d.chance(0.3) ? std::nullopt : std::optional(d.in.around(-5.0, 20.0));
        return one(lcd::shapeFfbForce(torque, shape, speed));
    };
    out["softLockAt"] = [=](Draw& d, int) {
        const double rim = d.in.around(-800.0, 800.0);
        return one(lcd::softLockAt(rim, d.in.around(-100.0, 1200.0)));
    };
    out["downforceCompMult"] = [=](Draw& d, int) {
        const double still = d.in.around(-500.0, 6000.0);
        const double now = d.in.around(-500.0, 9000.0);
        return one(lcd::downforceCompensation(still, now, d.in.around(-0.5, 1.5)));
    };
    out["clampEased"] = [=](Draw& d, int) {
        const double v = d.in.around(-2.0, 2.0);
        const double low = d.in.around(-1.0, 0.5);
        const double high = d.in.around(-0.5, 1.0);
        return one(lcd::clampEased(v, low, high, d.in.around(-0.2, 1.0)));
    };
    out["progressiveCue"] = [=](Draw& d, int) {
        const double x = d.in.around(0.0, 2.0);
        const double start = d.in.around(0.5, 1.2);
        const double end = d.in.around(0.8, 2.0);
        return one(d.chance(0.5) ? lcd::progressiveCue(x, start, end)
                                 : lcd::progressiveCue(x, start, end, d.in.around(0.0, 1.0)));
    };
    out["slipCue"] = [=](Draw& d, int) {
        const double front = d.in.around(0.0, 2.5);
        const double rear = d.in.around(0.0, 2.5);
        const double throttle = d.in.around(-0.1, 1.0);
        return one(lcd::slipCue(front, rear, throttle, d.chance(0.3)));
    };
    auto compensator = std::make_shared<lcd::DownforceCompensator>();
    out["downforceCompensator"] = [=](Draw& d, int i) {
        if (i == 0 || d.chance(0.001))
            *compensator = {};
        std::array<double, 4> loads{};
        loads[0] = d.in.around(-100.0, 9000.0);
        loads[1] = d.in.around(-100.0, 9000.0);
        const double front = d.in.around(-100.0, 6000.0);
        const double seconds = d.chance(0.9) ? 0.002 : d.in.around(-0.01, 0.2);
        const double k = d.chance(0.1) ? 0.0 : d.in.around(-0.2, 1.3);
        const double m = compensator->step(loads, front, seconds, k);
        return std::vector{m, compensator->front(), compensator->withoutAir()};
    };
    auto guard = std::make_shared<lcd::CollisionGuard>();
    out["collisionGuard"] = [=](Draw& d, int i) {
        if (i == 0)
            *guard = {};
        if (d.chance(0.001))
            guard->reset();
        if (d.chance(0.002))
            guard->trigger();
        if (d.chance(0.01))
            guard->sustain();
        const double x = d.in.around(-1.5, 1.5);
        const double seconds = d.chance(0.9) ? 0.002 : d.in.around(-0.01, 0.2);
        const double y = guard->step(x, seconds);
        return std::vector{y, guard->blend(), guard->active() ? 1.0 : 0.0};
    };
    auto shiftCue = std::make_shared<lcd::ShiftCue>();
    out["shiftCue"] = [=](Draw& d, int i) {
        if (i == 0)
            *shiftCue = {};
        if (d.chance(0.001))
            shiftCue->reset();
        const double rpm = d.chance(0.01) ? d.in.around(-100.0, 15000.0) : d.in.within(5000.0, 8000.0);
        const double gear = d.chance(0.01) ? d.in.around(-1.0, 8.0) : std::floor(d.in.within(1.0, 3.0));
        const double throttle = d.in.around(-0.1, 1.0);
        const double rear = d.in.around(0.0, 2.0);
        const double shift = d.chance(0.01) ? d.in.around(-100.0, 9000.0) : 7000.0;
        const double seconds = d.chance(0.9) ? 0.002 : d.in.around(-0.01, 0.2);
        return one(shiftCue->step(rpm, gear, throttle, rear, shift, seconds) ? 1.0 : 0.0);
    };
    struct Shaping {
        lcd::FfbShaper shaper;
        lcd::FfbSettings settings;
        MadeUpCar car;
        double lock = 900.0;
    };
    auto s = std::make_shared<Shaping>();
    out["shaper"] = [=](Draw& d, int i) {
        if (i == 0) {
            *s = {};
            s->settings = settings(d);
        }
        if (d.chance(0.001))
            s->settings = settings(d);
        if (d.chance(0.001))
            s->shaper.reset();
        if (d.chance(0.001))
            s->lock = d.in.around(-100.0, 1200.0);
        s->car.next(d);
        const std::optional<double> rim = s->car.turn(d);
        const double seconds = d.chance(0.5) ? 0.002 : d.chance(0.8) ? 1.0 / 60.0 : d.in.around(-0.01, 0.2);
        const lcd::FfbShaped got = s->shaper.shape(s->car.t, s->settings, seconds, rim, s->lock);
        std::vector<double> values{got.force, got.shaped};
        if (got.sampleCount == 0)
            values.push_back(kNaN);
        for (std::size_t k = 0; k < got.sampleCount; k++)
            values.push_back(got.samples[k]);
        for (const double v : {got.kerb, got.kerbHz, got.abs, got.rough, got.slide, got.shift, got.downforceMultiplier,
                               got.collisionGuard, got.gyroFactor})
            values.push_back(v);
        return values;
    };
    struct Metering {
        lcd::ForceMeter meter;
        double now = 5000.0;
        double before = 5000.0;
        double gain = 1.0;
        double curve = 1.0;
        double hard = 1.0;
    };
    auto m = std::make_shared<Metering>();
    out["meter"] = [=](Draw& d, int i) {
        if (i == 0) {
            *m = {};
            m->meter.add(0.0, 0.0, 1.0, 1.0, 0.0, m->now);
            m->meter.reset();
        }
        if (d.chance(0.0004))
            m->hard = d.in.within(0.0, 1.8);
        if (d.chance(0.0002))
            m->gain = d.chance(0.1) ? 0.0 : d.in.within(0.05, 2.0);
        if (d.chance(0.0002))
            m->curve = d.in.within(0.5, 2.0);
        if (d.chance(0.0001))
            m->meter.reset();
        m->now += d.chance(0.001) ? d.in.within(100.0, 3000.0) : d.in.within(5.0, 30.0);
        const double shaped = d.in.within(-m->hard, m->hard);
        const double force = shaped + d.in.within(-0.1, 0.1);
        // The web's own step between two frames
        const double seconds = std::min(0.1, (m->now - m->before) / 1000.0);
        m->before = m->now;
        m->meter.add(force, shaped, m->gain, m->curve, seconds, m->now);
        const lcd::ForceReading& got = m->meter.reading();
        return std::vector{got.force, got.clips ? 1.0 : 0.0, got.peak, got.suggested.value_or(kNaN)};
    };
    return out;
}

} // namespace

TEST_CASE("the wheel's force is the web version's") {
    const auto made = functions();
    CHECK(made.size() == std::size(kReferences));
    for (const Reference& reference : kReferences) {
        CAPTURE(reference.name);
        const auto found = made.find(reference.name);
        REQUIRE(found != made.end());
        Draw draw;
        Fingerprint print;
        for (int i = 0; i < kReferenceCount; i++)
            for (const double y : found->second(draw, i))
                print.add(y);
        CHECK(print.matches(reference));
    }
}

TEST_CASE("the force is the same with or without a reset between drives") {
    lcd::FfbShaper shaper;
    lcd::FfbTelemetry car;
    car.speedKmh = 100.0;
    car.torque = 0.4;
    const auto drive = [&] {
        std::vector<double> out;
        for (int i = 0; i < 50; i++)
            out.push_back(shaper.shape(car, {}, 0.002, 10.0 + i, 900.0).force);
        return out;
    };
    const std::vector<double> first = drive();
    shaper.reset();
    CHECK(drive() == first);
}

TEST_CASE("every kerb under a front tyre shakes the wheel, if asked") {
    lcd::FfbSettings settings;
    settings.kerb = 0.5;
    lcd::FfbTelemetry car;
    car.loads.fill(3000.0);
    car.frontOnKerb = true;
    const auto shaped = [&](double kmh) {
        car.speedKmh = kmh;
        return lcd::FfbShaper().shape(car, settings, 0.002, 0.0, 900.0);
    };
    // The web's way: a smooth kerb gives nothing
    CHECK(shaped(100.0).kerb == 0.0);
    settings.everyKerb = true;
    CHECK(shaped(100.0).kerb == doctest::Approx(0.4));
    CHECK(shaped(100.0).kerbHz == doctest::Approx(100.0 / 3.6));
    CHECK(shaped(300.0).kerbHz == 40.0);
    CHECK(shaped(17.5).kerb == doctest::Approx(0.2));
    CHECK(shaped(17.5).kerbHz == 12.0);
    CHECK(shaped(4.0).kerb == 0.0);
    // A hard one more, up to the whole
    car.frontKerbHits[1] = 1.0;
    CHECK(shaped(100.0).kerb == 0.5);
    car.frontKerbHits[1] = 0.1;
    CHECK(shaped(100.0).kerb == doctest::Approx(0.4));
    // Off the kerb the hits alone count
    car.frontOnKerb = false;
    CHECK(shaped(100.0).kerb == doctest::Approx(0.05));
    settings.kerb = 0.0;
    car.frontOnKerb = true;
    CHECK(shaped(100.0).kerb == 0.0);
}

TEST_CASE("the force stays within the wheel's for any torque, past the soft lock too") {
    lcd::FfbSettings strong;
    strong.gain = 2.0;
    for (double torque = -1.0; torque <= 1.0; torque += 0.01)
        CHECK(std::abs(lcd::shapeFfbForce(torque, strong, 100.0)) <= 1.0);
    // The soft lock pulls back towards the car's lock, at full force 12 degrees past it
    CHECK(lcd::softLockAt(450.0, 900.0) == 0.0);
    CHECK(lcd::softLockAt(456.0, 900.0) == doctest::Approx(-0.5));
    CHECK(lcd::softLockAt(-470.0, 900.0) == 1.0);
}

TEST_CASE("the rim between two readings") {
    lcd::RimPath path;
    CHECK_FALSE(path.at(0.0));
    path.add(10.0, 1.0);
    // With one reading it holds, before it as after
    CHECK(path.at(0.5) == 10.0);
    CHECK(path.at(5.0) == 10.0);
    path.add(20.0, 1.1);
    // A reading late: from the first to the second over as long as the second took
    CHECK(*path.at(1.1) == doctest::Approx(10.0));
    CHECK(*path.at(1.15) == doctest::Approx(15.0));
    CHECK(*path.at(1.3) == doctest::Approx(20.0));
    // The same moment again replaces it
    path.add(30.0, 1.1);
    CHECK(*path.at(1.2) == doctest::Approx(30.0));
    CHECK(*path.at(1.15) == doctest::Approx(20.0));
    // So does an earlier one
    path.add(40.0, 1.05);
    CHECK(*path.at(1.15) == doctest::Approx(25.0));
    path.reset();
    CHECK_FALSE(path.at(1.2));
}

TEST_CASE("the shift light comes on as early as the web version's on a steady rise") {
    // The frame the web version's ShiftCue first lights at, from 5000 rpm towards 7000 in second gear, flat out
    struct Rise {
        double rpmPerSecond;
        double seconds;
        int frame;
    };
    for (const Rise rise : {Rise{2000.0, 0.002, 351}, Rise{6000.0, 0.002, 61}, Rise{2000.0, 1.0 / 60.0, 43}}) {
        CAPTURE(rise.rpmPerSecond);
        CAPTURE(rise.seconds);
        lcd::ShiftCue cue;
        int on = -1;
        for (int i = 0; i < 2000 && on < 0; i++)
            if (cue.step(5000.0 + rise.rpmPerSecond * rise.seconds * i, 2.0, 1.0, 0.0, 7000.0, rise.seconds))
                on = i;
        CHECK(on == rise.frame);
    }
}

TEST_CASE("the force's meter suggests another strength from 0.05 away") {
    const auto suggested = [](double force, double gain) {
        lcd::ForceMeter meter;
        for (int i = 0; i < 700; i++)
            meter.add(force, force, gain, 1.0, 0.016, 5000.0 + i * 16.0);
        return meter.reading().suggested;
    };
    // At 0.545 of the wheel's strength both would be better at 0.15: 0.052 from the first, 0.048 from the
    // second
    CHECK(suggested(0.545, 0.098) == std::optional(0.15));
    CHECK_FALSE(suggested(0.545, 0.102));
    // Every force from twice the wheel's strength up counts as that
    CHECK(suggested(3.0, 0.5) == std::optional(0.2));
    CHECK(suggested(2.0, 0.5) == std::optional(0.2));
}
