#include "core/jsmath.hpp"
#include "fingerprint.hpp"
#include "sim/aero_frame.hpp"
#include "sim/brake_disc.hpp"
#include "sim/brake_pressure.hpp"
#include "sim/slip_control.hpp"
#include "sim/steering_torque.hpp"
#include "sim/suspension.hpp"
#include "sim/suspension_flex.hpp"

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace {

struct ReferenceSuspension {
    const char* name;
    lcd::SuspensionPoints points;
    double rackTravel;
};
struct ReferenceSideAir {
    const char* name;
    lcd::SideAirData data;
    /// Area, forwards and up
    std::array<double, 3> made;
};

#include "chassis_reference.inc"

using lcd::Vector3;
using Results = std::vector<double>;

const std::vector<lcd::Suspension>& suspensions() {
    static const std::vector<lcd::Suspension> made = [] {
        std::vector<lcd::Suspension> all;
        for (const ReferenceSuspension& r : kSuspensions)
            all.emplace_back(r.points);
        return all;
    }();
    return made;
}

bool same(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// ---- The same inputs as in tools/chassis-reference.ts. Braces and statements take them in order: a
// function's arguments may come in any.

Results poseOf(const lcd::Suspension& s, Inputs& in, std::uint32_t i) {
    const double travel = i % 2 == 0 ? in.around(-0.09, 0.09) : in.around(-0.2, 0.2);
    const double steer = i % 3 == 0 ? 0.0 : in.around(-0.6, 0.6);
    const lcd::WheelStance p = s.at(travel, steer, i % 4 < 2, in.around(0.1, 0.4));
    return {p.inclination, p.caster,         p.camber,           p.steer,        p.scrub,
            p.trail,       p.springLeverage, p.steeringLeverage, p.patchInwards, p.patchForwards,
            p.hubInwards,  p.hubForwards,    p.steeringDrop};
}

lcd::Suspension moved(Inputs& in, std::uint32_t i) {
    const double far = in.within(0, 1) < 0.7 ? 0.03 : 0.3;
    lcd::SuspensionPoints p = kSuspensions[i % std::size(kSuspensions)].points;
    for (Vector3* point : {&p.upperFront, &p.upperRear, &p.lowerFront, &p.lowerRear, &p.upperBall,
                           &p.lowerBall, &p.rackEnd, &p.steeringArm})
        *point += Vector3{in.within(-far, far), in.within(-far, far), in.within(-far, far)};
    p.strut = in.within(0, 1) < 0.5;
    p.leverageGrowth = in.within(-1, 4);
    return lcd::Suspension(p);
}

lcd::BrakeKind brakes(std::uint32_t i) {
    return {.material = static_cast<lcd::DiscMaterial>(i % 3),
            .pads = i % 2 == 0 ? lcd::CurvePoints{} : kPads[i % kPads.size()]};
}

Vector3 direction(const Vector3& v) {
    return lcd::normalized(v);
}
struct Frame {
    Vector3 x, y, z;
};
Frame frame(Inputs& in, double lean) {
    Frame f;
    f.y = direction({in.within(-lean, lean), 1.0, in.within(-lean, lean)});
    const double turn = in.within(-3, 3);
    f.x = direction({lcd::js::cos(turn), 0.0, lcd::js::sin(turn)});
    f.z = lcd::normalized(lcd::cross(f.x, f.y));
    f.x = lcd::cross(f.y, f.z);
    return f;
}

lcd::WheelGround wheel(Inputs& in, std::uint32_t i) {
    lcd::WheelGround w;
    if (i % 3 != 0)
        w.normal = direction({in.within(-0.5, 0.5), 1.0, in.within(-0.5, 0.5)});
    w.grounded = in.within(0, 1) < 0.8;
    w.mount = {in.around(-50, 50), 0.0, in.around(-50, 50)};
    w.height = in.around(-5, 5);
    return w;
}

const std::map<std::string, std::function<Results(Inputs&, std::uint32_t)>> kFunctions = {
    {"wheelPose",
     [](Inputs& in, std::uint32_t i) { return poseOf(suspensions()[i % suspensions().size()], in, i); }},
    {"madeUpWheelPose",
     [](Inputs& in, std::uint32_t i) {
         static std::optional<lcd::Suspension> made;
         if (i % 100 == 0)
             made = moved(in, i / 100);
         Results all = poseOf(*made, in, i);
         all.insert(all.begin(), made->rackTravel());
         return all;
     }},
    {"suspensionFlex",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{i % 5 == 0 ? 0.0 : in.around(0, 0.3), i % 7 == 0 ? 0.0 : in.around(0, 0.1),
                            i % 7 == 0 ? 0.0 : in.around(0, 0.1)};
         const lcd::SuspensionFlex flex = lcd::suspensionFlex(v[0], v[1], v[2], i % 3 == 0);
         lcd::FlexedWheel flexed{in.around(-0.02, 0.02), in.around(-0.02, 0.02)};
         const std::array f{in.around(-9000, 9000), in.around(-9000, 9000), in.around(0, 0.02)};
         lcd::stepFlex(flexed, flex, i % 2 == 0, f[0], f[1], f[2]);
         return {flex.camber, flex.toeSideways, flex.toeAlong, flexed.camber, flexed.steer};
     }},

    {"padGrip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(-20, 1300), in.around(-0.2, 1.2)};
         return {lcd::padGrip(brakes(i), v[0], v[1])};
     }},
    {"stepBrakeDisc",
     [](Inputs& in, std::uint32_t i) -> Results {
         const lcd::BrakeKind kind = brakes(i);
         lcd::BrakeDisc disc =
             lcd::newBrakeDisc(kind, in.around(-20, 1300), lcd::usualDiscThickness(kind.material, i % 4 < 2));
         const double started = disc.grip;
         disc.core = in.around(-20, 1300);
         disc.glazing = in.around(0, 1);
         disc.thickness = in.around(15, 38);
         lcd::DiscInput input;
         input.torque = in.around(-100, 6000);
         input.spin = in.around(-300, 300);
         input.speed = in.around(-10, 95);
         input.air = in.around(-10, 45);
         input.step = in.around(0, 0.05);
         input.cooling = in.around(0, 2);
         input.wetness = in.around(-0.2, 1.2);
         lcd::stepBrakeDisc(disc, kind, input);
         return {started,   disc.surface,   disc.core,        disc.glazing,
                 disc.grip, disc.thickness, disc.newThickness};
     }},
    {"frontBrakeShare",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(0.4, 0.7), in.around(-0.1, 1.1), in.around(0, 0.1),
                            i % 2 == 0 ? 0.0 : in.around(0, 1)};
         return {lcd::frontBrakeShare(
             v[0], v[1], {.most = v[2], .from = v[3], .exponent = std::array{1.0, 1.5, 2.0}[i % 3]})};
     }},
    {"stepBrakePressure",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array lags{lcd::brakeLags(true, 9000), lcd::brakeLags(true, 1000),
                               lcd::brakeLags(false, 2399), lcd::brakeLags(false, 2400)};
         const std::array v{in.around(0, 1), i % 5 == 0 ? 0.0 : in.around(-0.1, 1.1),
                            in.around(-0.001, 0.02)};
         return {lcd::stepBrakePressure(v[0], v[1], i % 2 == 0, lags[i % 4], v[2])};
     }},

    {"lowGripCaution",
     [](Inputs& in, std::uint32_t) -> Results { return {lcd::lowGripCaution(in.around(-0.1, 1.2))}; }},
    {"absSlip",
     [](Inputs& in, std::uint32_t i) -> Results {
         lcd::AbsAim aim;
         aim.peak = in.around(0, 0.3);
         aim.dryPeak = in.around(0, 0.3);
         aim.grip = in.around(0, 1.1);
         aim.cornering = in.around(0, 1);
         if (i % 3 == 0)
             aim.peakShare = in.around(0.5, 1.2);
         aim.drySlip = in.around(0, 0.3);
         return {lcd::absSlip(aim)};
     }},
    {"stepAbs",
     [](Inputs& in, std::uint32_t i) -> Results {
         lcd::AbsChannel channel{.pressure = i % 4 == 0 ? 1.0 : in.around(0, 1)};
         lcd::AbsInput input;
         input.slip = in.around(0, 0.4);
         input.wantedSlip = in.around(0.01, 0.25);
         input.wheelAcceleration = in.around(-120, 120);
         input.carDeceleration = in.around(0, 60);
         input.radius = in.around(0.1, 0.4);
         input.speed = in.around(0, 95);
         input.grip = in.around(0, 1.1);
         input.step = in.around(0, 0.01);
         lcd::AbsSettings settings;
         settings.rate = in.around(5, 60);
         settings.releaseShare = in.around(0.2, 2);
         settings.buildShare = in.around(0.1, 1);
         settings.buildScale = in.around(0.5, 1.5);
         settings.gain = in.around(0, 20);
         settings.least = in.within(0, 1) < 0.8 ? in.within(0, 0.5) : 1.0;
         settings.lookahead = in.around(0, 0.1);
         lcd::stepAbs(channel, input, settings);
         return {channel.pressure, static_cast<double>(channel.valve)};
     }},
    {"tractionAim",
     [](Inputs& in, std::uint32_t i) -> Results {
         const double drySlip = in.around(0, 0.3);
         lcd::DrivenWheel left{in.around(0, 0.4), in.around(0, 0.4), in.around(0, 1.1), in.around(0, 0.3)};
         left.peakAngle *= i % 4 == 0 ? 0.0 : 1.0;
         const lcd::DrivenWheel right{in.around(0, 0.4), in.around(0, 0.4), in.around(0, 1.1),
                                      in.around(0, 0.3)};
         const lcd::TractionAim aim = lcd::tractionAim(drySlip, left, right, in.around(0, 0.3));
         return {aim.scale, aim.peak, aim.peakAngle};
     }},

    {"patchHalfLength",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0.1, 0.4), in.around(-0.01, 0.06)};
         return {lcd::patchHalfLength(v[0], v[1])};
     }},
    {"steeringTrail",
     [](Inputs& in, std::uint32_t) -> Results { return {lcd::steeringTrail(in.around(-0.2, 1.4))}; }},
    {"spinFrictionArm",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-0.01, 0.15), in.around(-0.01, 0.2)};
         return {lcd::spinFrictionArm(v[0], v[1])};
     }},
    {"twistStiffness",
     [](Inputs& in, std::uint32_t) -> Results {
         return {lcd::twistStiffness({.corneringStiffness = in.around(-100, 300000),
                                      .slipStiffness = in.around(-100, 400000),
                                      .relaxationY = in.around(0, 0.6),
                                      .relaxationX = in.around(0, 0.6),
                                      .halfLength = in.around(0, 0.15),
                                      .halfWidth = in.around(0, 0.2)})};
     }},
    {"stepTwist",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-0.3, 0.3), in.around(-0.1, 0.1), in.around(0, 0.3), in.around(0, 0.15),
                            in.around(0, 0.3)};
         return {lcd::stepTwist(v[0], v[1], v[2], v[3], v[4])};
     }},
    {"kingpinMoment",
     [](Inputs& in, std::uint32_t i) -> Results {
         const Frame body = frame(in, 0.3);
         const Frame tyre = frame(in, 0.3);
         return {lcd::kingpinMoment({.left = body.x,
                                     .up = body.y,
                                     .forward = body.z,
                                     .normal = tyre.y,
                                     .wheelForward = tyre.z,
                                     .wheelLeft = tyre.x,
                                     .leftWheel = i % 2 == 0,
                                     .steer = in.around(-0.6, 0.6),
                                     .radius = in.around(0.1, 0.4),
                                     .inclination = in.around(-0.1, 0.3),
                                     .caster = in.around(-0.1, 0.3),
                                     .trail = in.around(-0.02, 0.05),
                                     .scrub = in.around(-0.05, 0.1),
                                     .along = in.around(-9000, 9000),
                                     .sideways = in.around(-9000, 9000),
                                     .load = in.around(0, 12000),
                                     .aligning = in.around(-300, 300),
                                     .tipping = in.around(-900, 900)})};
     }},
    {"driversTorque",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(-1500, 1500), in.around(-5, 60)};
         return {lcd::driversTorque(v[0], v[1], kPowerSteering[i % std::size(kPowerSteering)])};
     }},

    {"axleClearance",
     [](Inputs& in, std::uint32_t i) -> Results {
         const lcd::WheelGround left = wheel(in, i);
         const lcd::WheelGround right = wheel(in, i);
         const Vector3 point{in.around(-50, 50), in.around(-5, 5), in.around(-50, 50)};
         const lcd::AxleClearance c = lcd::axleClearance(point, left, right);
         return {c.size, c.normal.x, c.normal.y, c.normal.z};
     }},
    {"roadRoll",
     [](Inputs& in, std::uint32_t i) -> Results {
         const auto road = [&] {
             return i % 3 == 0 ? Vector3{0.0, 1.0, 0.0}
                               : Vector3{in.around(-0.5, 0.5), in.around(0.5, 1), in.around(-0.5, 0.5)};
         };
         const Vector3 left{in.around(-1, 1), in.around(-1.1, 1.1), in.around(-1, 1)};
         const Vector3 front = road();
         return {lcd::roadRoll(left, front, road())};
     }},
    {"rollDownforce",
     [](Inputs& in, std::uint32_t) -> Results { return {lcd::rollDownforce(in.around(-0.3, 0.3))}; }},
    {"strutScale",
     [](Inputs& in, std::uint32_t i) -> Results {
         const lcd::WheelGround ground = wheel(in, i);
         const Vector3 up{in.around(-0.5, 0.5), in.around(0.1, 1), in.around(-0.5, 0.5)};
         return {lcd::strutScale(ground, up)};
     }},
    {"sidePush",
     [](Inputs& in, std::uint32_t i) -> Results {
         lcd::AirFlow flow;
         flow.speed = {in.around(-60, 60), in.around(-3, 3), in.around(-60, 60)};
         flow.turning = {in.around(-1, 1), in.around(-3, 3), in.around(-1, 1)};
         const Frame body = frame(in, 0.3);
         flow.left = body.x;
         flow.up = body.y;
         flow.forward = body.z;
         flow.density = in.around(1, 1.3);
         if (i % 7 == 0)
             flow.speed = {0.3, 0.0, 0.3};
         lcd::SideAir side = lcd::sideAir(kSideAir[i % std::size(kSideAir)].data);
         if (i % 50 == 0) {
             side = lcd::sideAir(kSideAir[0].data);
             side.area = 0.0;
         }
         return {lcd::sidePush(side, flow)};
     }},
    {"airLagShare",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-0.001, 0.02), in.around(1, 4), in.around(0, 110)};
         return {lcd::airLagShare(v[0], v[1], v[2])};
     }},
    {"wingResponse",
     [](Inputs& in, std::uint32_t i) -> Results {
         const double wanted = in.around(-1, 6);
         return {lcd::wingResponse(wanted, i % 5 == 0 ? wanted : in.around(-1, 6))};
     }},
};

} // namespace

TEST_CASE("suspensions and side air come out of cars' data as in the web version") {
    for (std::size_t i = 0; i < std::size(kSuspensions); i++) {
        CAPTURE(std::string(kSuspensions[i].name));
        CHECK(same(suspensions()[i].rackTravel(), kSuspensions[i].rackTravel));
    }
    for (const ReferenceSideAir& r : kSideAir) {
        CAPTURE(std::string(r.name));
        const lcd::SideAir side = lcd::sideAir(r.data);
        CHECK(same(side.area, r.made[0]));
        CHECK(same(side.forwards, r.made[1]));
        CHECK(same(side.up, r.made[2]));
    }
}

TEST_CASE("the chassis functions give the web version's results to the last bit") {
    CHECK(std::size(kReferences) == kFunctions.size());
    for (const Reference& reference : kReferences) {
        CAPTURE(std::string(reference.name));
        const auto& function = kFunctions.at(reference.name);
        Inputs in;
        Fingerprint fingerprint;
        for (std::uint32_t i = 0; i < kReferenceCount; i++)
            for (const double result : function(in, i))
                fingerprint.add(result);
        CHECK(fingerprint.matches(reference));
    }
}

TEST_CASE("at rest a wheel stands as its data says") {
    for (const lcd::Suspension& suspension : suspensions()) {
        const lcd::WheelStance pose = suspension.at(0.0, 0.0, true, 0.33);
        CHECK(pose.camber == doctest::Approx(0.0));
        CHECK(pose.steer == doctest::Approx(0.0));
        CHECK(pose.springLeverage == 1.0);
        CHECK(pose.steeringLeverage == doctest::Approx(1.0));
        // To the left when asked to
        CHECK(suspension.at(0.0, 0.05, true, 0.33).steer == doctest::Approx(0.05).epsilon(0.05).scale(0.0));
        CHECK(suspension.at(0.0, 0.05, false, 0.33).steer == doctest::Approx(0.05).epsilon(0.05).scale(0.0));
    }
}

TEST_CASE("pads with a single point in their curve have the same grip at any temperature") {
    const lcd::BrakeKind kart{.material = lcd::DiscMaterial::Steel, .pads = {{0, 0.9}}};
    for (const double temperature : {-20.0, 0.0, 900.0, std::numeric_limits<double>::quiet_NaN()})
        CHECK(lcd::padGrip(kart, temperature, 0.0) == 0.9);
}
