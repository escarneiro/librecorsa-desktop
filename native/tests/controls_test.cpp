#include "fingerprint.hpp"
#include "input/driving.hpp"
#include "input/wheel.hpp"
#include "sim/steering_assist.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

#include "controls_reference.inc"

using lcd::AssistTuning;
using lcd::CarSlip;
using lcd::KeyboardSteer;

/// Drawn in the order of tools/controls-reference.ts: C++ doesn't say in which order it works out arguments
class Draw {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }

    AssistTuning sliders() {
        AssistTuning out;
        out.selfSteer = in.around(-0.2, 1.2);
        out.damping = in.around(-0.2, 1.2);
        out.calm = in.around(-0.2, 1.2);
        out.gripMargin = in.around(-0.3, 0.3);
        out.mostSelfSteer = in.around(0.0, 40.0);
        return out;
    }

    KeyboardSteer profile() {
        if (chance(0.2))
            return {1.0, 1.0, 1.0};
        KeyboardSteer out;
        out.slow = in.around(0.5, 1.6);
        out.fast = in.around(0.5, 1.6);
        out.back = in.around(0.5, 1.6);
        return out;
    }

    CarSlip slip() {
        CarSlip out;
        out.frontAngleDegrees = in.around(0.0, 15.0);
        out.front = in.around(0.0, 2.0);
        out.rear = in.around(0.0, 2.0);
        out.all = in.around(0.0, 2.0);
        out.braking = in.around(0.0, 2.0);
        out.frontRatio = chance(0.7) ? in.within(0.0, 0.03) : in.around(0.0, 0.3);
        out.frontOnRoad = chance(0.9);
        out.frontGrounded = chance(0.9);
        return out;
    }

    lcd::SteeringAssistSettings settings() {
        const AssistTuning stick = sliders();
        const double rate = in.around(0.2, 0.9);
        const AssistTuning keys = sliders();
        const double rise = in.around(-0.1, 0.7);
        const double back = in.around(-0.1, 0.5);
        const double sensitivity = chance(0.3) ? 1.0 : in.around(0.3, 1.7);
        return lcd::steeringAssistSettings(stick, rate, keys, rise, back, sensitivity);
    }

    Inputs in;
};

/// The tool's made-up car
class MadeUpCar {
public:
    lcd::AssistedCar next(Draw& draw) {
        const bool jump = draw.chance(0.02);
        vx_ = jump ? draw.in.around(-15.0, 90.0) : vx_ + draw.in.within(-0.3, 0.3);
        vy_ = jump ? draw.in.around(-12.0, 12.0) : vy_ * 0.98 + draw.in.within(-0.2, 0.2);
        yaw_ = jump ? draw.in.around(-2.0, 2.0) : yaw_ * 0.98 + draw.in.within(-0.05, 0.05);
        const double wheelbase = draw.in.within(2.2, 3.6);
        const double front = draw.in.within(0.35, 0.6);
        lcd::AssistedCar out;
        out.forwards = vx_;
        out.sideways = vy_;
        out.turning = yaw_;
        out.toFront = wheelbase * (1.0 - front);
        out.toRear = wheelbase * front;
        out.wheelbase = wheelbase;
        out.lock = draw.in.within(0.2, 0.7);
        out.frontPeak = draw.in.around(0.06, 0.2);
        out.mostSideways = draw.in.around(5.0, 40.0);
        out.slip = draw.slip();
        out.frontFlex = draw.in.around(-0.02, 0.02);
        out.keyboard = draw.chance(0.3) ? KeyboardSteer{} : draw.profile();
        return out;
    }

private:
    double vx_ = 0.0;
    double vy_ = 0.0;
    double yaw_ = 0.0;
};

/// The cars of tools/controls-reference.ts, by their lock in the web version's table: none, the Scirocco, the
/// KA100, the Liana, the 2007 F1 car and one it doesn't know
constexpr std::array kVehicleLocks{0.0, 900.0, 140.0, 1080.0, 450.0, 0.0};

std::size_t vehicle(Draw& d) {
    const double at = std::floor(d.in.within(0.0, static_cast<double>(kVehicleLocks.size())));
    return std::min(kVehicleLocks.size() - 1, static_cast<std::size_t>(at));
}

lcd::PedalAxis pedalAxis(Draw& d) {
    lcd::PedalAxis out;
    out.idle = d.chance(0.7) ? 1.0 : d.in.around(-1.2, 1.2);
    out.full = d.chance(0.7) ? -1.0 : d.in.around(-1.2, 1.2);
    return out;
}

lcd::SteeringAxis steeringAxis(Draw& d) {
    lcd::SteeringAxis out;
    out.center = d.chance(0.7) ? 0.0 : d.in.around(-0.3, 0.3);
    out.invert = d.chance(0.2);
    return out;
}

lcd::WheelTuning wheelSettings(Draw& d, lcd::WheelReading& axes) {
    lcd::WheelTuning out;
    out.rotation = d.chance(0.5) ? 900.0 : d.in.around(-100.0, 1500.0);
    out.deadzone = d.chance(0.5) ? 0.01 : d.in.around(-0.05, 0.2);
    out.smoothing = d.chance(0.3) ? 0.0 : d.chance(0.5) ? 0.025 : d.in.around(-0.02, 0.2);
    out.brakeGamma = d.chance(0.5) ? 2.4 : d.in.around(0.2, 4.0);
    axes.steerAxis = steeringAxis(d);
    axes.throttleAxis = pedalAxis(d);
    axes.brakeAxis = pedalAxis(d);
    return out;
}

std::map<std::string, std::function<std::vector<double>(Draw&, int)>> functions() {
    std::map<std::string, std::function<std::vector<double>(Draw&, int)>> out;
    out["shapeStick"] = [](Draw& d, int) {
        const double x = d.in.around(-1.3, 1.3);
        const double deadzone = d.in.around(0.0, 0.3);
        const double outer = d.in.around(0.0, 0.3);
        const double linearity = d.in.around(0.3, 3.0);
        return std::vector{lcd::shapeStick(x, deadzone, outer, linearity)};
    };
    out["rampKeyPedal"] = [](Draw& d, int) {
        const double value = d.in.around(0.0, 1.0);
        const double target = d.chance(0.3) ? 0.0 : d.chance(0.5) ? 1.0 : d.in.within(0.0, 1.0);
        const double seconds = d.in.around(0.0, 0.05);
        const double rise = d.in.around(0.0, 0.5);
        const double fall = d.in.around(0.0, 0.2);
        return std::vector{lcd::rampKeyPedal(value, target, seconds, rise, fall)};
    };
    auto help = std::make_shared<lcd::KeyPedalHelp>();
    out["keyBrakeHelp"] = [help](Draw& d, int i) {
        if (i == 0)
            *help = {};
        const bool held = d.chance(0.7);
        const double pedal = d.chance(0.2) ? 0.0 : d.in.within(0.0, 1.0);
        const double slip = d.in.around(0.0, 2.0);
        const double seconds = d.in.around(0.0, 0.04);
        const bool active = d.chance(0.95);
        const double strength = d.in.around(-0.2, 1.2);
        return std::vector{help->brake(held, pedal, slip, seconds, active, strength)};
    };
    out["keyThrottleHelp"] = [help](Draw& d, int i) {
        if (i == 0)
            *help = {};
        const bool held = d.chance(0.7);
        const double pedal = d.chance(0.2) ? 0.0 : d.in.within(0.0, 1.0);
        const double slip = d.in.around(0.0, 2.0);
        const double speed = d.in.around(0.0, 80.0);
        const double seconds = d.in.around(0.0, 0.04);
        const bool active = d.chance(0.95);
        const double strength = d.in.around(-0.2, 1.2);
        return std::vector{help->throttle(held, pedal, slip, speed, seconds, active, strength)};
    };
    out["keyboardSteerSpeedRate"] = [](Draw& d, int) {
        const KeyboardSteer car = d.profile();
        return std::vector{lcd::keySteerRate(car, d.in.around(-5.0, 80.0))};
    };
    out["keyboardRampScales"] = [](Draw& d, int) {
        const double rise = d.in.around(-0.2, 1.0);
        const double back = d.in.around(-0.2, 1.0);
        const lcd::SteeringAssistSettings s =
            lcd::steeringAssistSettings({}, 0.5, {}, rise, back, d.in.around(0.3, 1.7));
        return std::vector{s.keyRise, s.keyReturn, s.keySensitivity};
    };
    out["deviceAssistTuning"] = [](Draw& d, int) {
        const AssistTuning sliders = d.sliders();
        const lcd::DeviceAssist t = lcd::deviceAssist(sliders, d.chance(0.5));
        return std::vector{t.rateWithSpeed,    t.selfSteerResponse,    t.damping,   t.mostSelfSteer,
                           t.mostLimitCut, t.countersteerResponse, t.targetSlip};
    };
    out["steeringRateMult"] = [](Draw& d, int) {
        const double speed = d.in.around(-5.0, 100.0);
        const double lock = d.in.around(3.0, 45.0);
        const double rate = d.in.around(0.2, 1.0);
        const double withSpeed = d.in.around(-0.6, 0.4);
        return std::vector{lcd::steeringRate(speed, lock, rate, withSpeed)};
    };
    out["selfSteerDeg"] = [](Draw& d, int) {
        const double rear = d.in.around(-120.0, 120.0);
        const lcd::DeviceAssist tuning = lcd::deviceAssist(d.sliders(), false);
        return std::vector{lcd::selfSteer(rear, tuning, d.in.around(5.0, 40.0))};
    };
    auto peak = std::make_shared<lcd::PeakSlip>();
    out["peakSlip"] = [peak](Draw& d, int i) {
        if (i == 0)
            *peak = {};
        const double base = d.chance(0.995) ? 7.0 : d.in.around(3.0, 12.0);
        CarSlip slip;
        // None: it learns nothing
        slip.front = std::numeric_limits<double>::quiet_NaN();
        if (d.chance(0.95))
            slip = d.slip();
        const double steering = d.in.around(-1.0, 1.0);
        const double forwards = d.in.around(0.0, 60.0);
        return std::vector{peak->update(base, slip, steering, forwards, d.in.around(0.0, 0.01))};
    };
    struct Steering {
        lcd::SteeringAssist assist;
        MadeUpCar car;
        double keys = 0.0;
    };
    auto steering = std::make_shared<Steering>();
    out["steeringAssist"] = [steering](Draw& d, int i) {
        Steering& s = *steering;
        if (i == 0)
            s = {};
        if (d.chance(0.0005))
            s.assist.reset();
        if (d.chance(0.0005))
            s.assist.settings = d.settings();
        if (d.chance(0.01))
            s.keys = d.chance(0.4) ? 0.0 : d.chance(0.5) ? 1.0 : -1.0;
        const bool withKeys = !d.chance(0.05);
        const bool withStick = d.chance(0.6);
        const bool withWheel = d.chance(0.03);
        lcd::SteeringInput input;
        input.brake = d.chance(0.7) ? 0.0 : d.in.around(0.0, 1.0);
        if (withKeys)
            input.keys = s.keys;
        if (withStick)
            input.stick = d.chance(0.3) ? d.in.within(-0.05, 0.05) : d.in.around(-1.0, 1.0);
        if (withWheel)
            input.direct = d.in.around(-1.0, 1.0);
        const bool stickAssist = d.chance(0.9);
        lcd::AssistedCar car = s.car.next(d);
        const double seconds = d.chance(0.9) ? 0.002 : d.in.around(0.0, 0.02);
        const double steer = s.assist.steer(
            input, stickAssist,
            [&car](double brake) {
                car.brake = brake;
                return car;
            },
            seconds);
        return std::vector{steer, static_cast<double>(static_cast<int>(*s.assist.source()))};
    };
    out["carWheelLockDeg"] = [](Draw& d, int) {
        const std::size_t car = vehicle(d);
        std::optional<double> own;
        if (!d.chance(0.5))
            own = d.chance(0.5) ? d.in.around(100.0, 1200.0) : d.in.around(-100.0, 2000.0);
        // Without a car, no player's lock for it
        return std::vector{lcd::carWheelLock(kVehicleLocks[car], car == 0 ? std::nullopt : own)};
    };
    out["wheelSteerValue"] = [](Draw& d, int) {
        const double raw = d.in.around(-1.3, 1.3);
        const lcd::SteeringAxis axis = steeringAxis(d);
        const double rotation = d.chance(0.3) ? 900.0 : d.in.around(-100.0, 1500.0);
        const double deadzone = d.chance(0.3) ? 0.0 : d.in.around(-0.05, 0.2);
        const double lock = d.chance(0.3) ? 900.0 : d.in.around(-100.0, 1500.0);
        return std::vector{lcd::wheelSteerValue(raw, axis, rotation, deadzone, lock)};
    };
    out["wheelRimAngleDeg"] = [](Draw& d, int) {
        const double raw = d.in.around(-1.3, 1.3);
        const lcd::SteeringAxis axis = steeringAxis(d);
        return std::vector{lcd::wheelRimAngle(raw, axis, d.in.around(-100.0, 1500.0))};
    };
    out["pedalValue"] = [](Draw& d, int) {
        const double raw = d.in.around(-1.3, 1.3);
        const lcd::PedalAxis axis = pedalAxis(d);
        const double gamma = d.chance(0.4) ? 1.0 : d.chance(0.3) ? 2.4 : d.in.around(0.2, 4.0);
        return std::vector{lcd::pedalValue(raw, axis, gamma)};
    };
    struct Rim {
        lcd::WheelControls controls;
        std::size_t car = 1;
        lcd::WheelReading reading;
    };
    const auto rim = std::make_shared<Rim>();
    out["wheelFrame"] = [rim](Draw& d, int i) {
        Rim& s = *rim;
        if (i == 0) {
            s = Rim{};
            s.controls.tuning = wheelSettings(d, s.reading);
        }
        if (d.chance(0.001))
            s.controls.tuning = wheelSettings(d, s.reading);
        if (d.chance(0.001))
            s.car = vehicle(d);
        lcd::WheelReading& wheel = s.reading;
        wheel.steer = d.chance(0.02) ? d.in.around(-1.2, 1.2) : wheel.steer + d.in.within(-0.03, 0.03);
        if (d.chance(0.05))
            wheel.throttle = d.in.around(-1.2, 1.2);
        if (d.chance(0.05))
            wheel.brake = d.in.around(-1.2, 1.2);
        const double seconds = d.chance(0.9) ? 1.0 / 60.0 : d.in.around(-0.01, 0.3);
        const lcd::WheelFrame frame = s.controls.frame(wheel, lcd::carWheelLock(kVehicleLocks[s.car]), seconds);
        return std::vector{frame.steer, frame.throttle, frame.brake};
    };
    return out;
}

} // namespace

TEST_CASE("the stick's curve, the keys' pedals, the steering assist and the wheel are the web version's") {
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
