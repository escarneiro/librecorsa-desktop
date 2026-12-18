#include "core/jsmath.hpp"
#include "fingerprint.hpp"
#include "sim/contact_patch.hpp"
#include "sim/tyre.hpp"
#include "sim/tyre_heat.hpp"
#include "sim/tyre_load.hpp"
#include "sim/tyre_pressure.hpp"
#include "sim/tyre_slip.hpp"
#include "sim/tyre_wear.hpp"
#include "sim/wet_tyre.hpp"

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <vector>

namespace {

using P = lcd::CurvePoint;
constexpr double kInfinity = std::numeric_limits<double>::infinity();

struct ReferenceTyre {
    const char* name;
    lcd::TyreData data;
    double size;
    /// What the web version makes of it, in the order of `madeOf`
    std::array<double, 23> made;
};

#include "tyre_reference.inc"

std::array<double, 23> madeOf(const lcd::Tyre& t) {
    return {t.peakSlip,
            t.peakForce,
            t.peakBraking,
            t.peakDriving,
            t.magicB,
            t.magicC,
            t.largestCamber,
            t.peakTemperatures[0],
            t.peakTemperatures[1],
            t.grainsBelow,
            t.healsTo,
            t.blistersAbove,
            t.overheating,
            t.wornOutAt,
            t.wearCliff,
            t.data.heat.heatHistory,
            t.bulkCapacity,
            t.surfaceToBulk,
            t.bulkToCarcass,
            t.data.heat.rim.stretch,
            lcd::usualColdPressure(t.data),
            lcd::usesBlankets(t.data.pressure) ? 1.0 : 0.0,
            lcd::blanketTemperature(t.data)};
}

const std::vector<lcd::Tyre>& tyres() {
    static const std::vector<lcd::Tyre> made = [] {
        std::vector<lcd::Tyre> all;
        for (const ReferenceTyre& r : kTyres)
            all.emplace_back(r.data, r.size);
        return all;
    }();
    return made;
}

// ---- The same inputs as in tools/tyre-reference.ts. Braces take them in order: a function's arguments may
// come in any.

const lcd::Tyre& tyreOf(std::uint32_t i) {
    return tyres()[i % tyres().size()];
}
lcd::WetTraits traitsOf(std::uint32_t i) {
    return tyreOf(i).data.wet.value_or(lcd::WetTraits{});
}
const lcd::BrushTyre& brushOf(std::uint32_t i) {
    return tyres()[i % 13].brush.value();
}

double load(Inputs& in) {
    return in.around(0, 12000);
}
lcd::Strips strips(Inputs& in, double low, double high) {
    return {in.around(low, high), in.around(low, high), in.around(low, high)};
}
lcd::Strips shares(Inputs& in) {
    return {in.within(0.05, 0.6), in.within(0.05, 0.6), in.within(0.05, 0.6)};
}

/// Slopes with steps and holes
class MadeUpGround : public lcd::Ground {
public:
    MadeUpGround(Inputs& in, std::uint32_t i)
        : slopeX_(in.within(-0.15, 0.15)), slopeZ_(in.within(-0.15, 0.15)),
          step_(i % 3 == 0 ? 0.0 : in.within(0, i % 3 == 1 ? 0.004 : 0.06)), cells_(in.within(2, 9)),
          holes_(i % 5 == 0), smooth_(i % 16 == 0) {}

    bool at(lcd::GroundPoint place, double from, lcd::GroundHit& hit) override {
        const double cell = std::floor(place.x * cells_) + 2.0 * std::floor(place.z * cells_);
        if (holes_ && std::fmod(cell, 5.0) == 0.0)
            return false;
        const double height =
            slopeX_ * place.x + slopeZ_ * place.z + (std::fmod(cell, 2.0) == 0.0 ? 0.0 : step_);
        if (height > from)
            return false;
        const double up = 1.0 / std::sqrt(1.0 + slopeX_ * slopeX_ + slopeZ_ * slopeZ_);
        hit = {.height = height,
               .normal = {-slopeX_ * up, up, -slopeZ_ * up},
               .surface = lcd::Surface::Road,
               .grip = cell};
        return true;
    }
    bool smooth() const override { return smooth_; }

private:
    double slopeX_, slopeZ_, step_, cells_;
    bool holes_, smooth_;
};

std::array<float, 16> treadWear(Inputs& in) {
    std::array<float, 16> wear{};
    const double even = in.within(0, 0.5);
    for (float& part : wear)
        part = static_cast<float>(even + in.within(0, 0.001));
    const auto add = [&](std::size_t at, double more) {
        wear[at] = static_cast<float>(static_cast<double>(wear[at]) + more);
    };
    const auto at = static_cast<std::size_t>(in.within(0, 16));
    add(at, in.within(0, 0.08));
    add((at + 1) % 16, in.within(0, 0.04));
    return wear;
}

lcd::WheelSlip wheel(Inputs& in) {
    return {in.around(-100, 9000), in.around(-0.5, 0.5), in.around(0, 3), in.around(-1, 1),
            in.within(0, 1) < 0.8};
}

using Results = std::vector<double>;
const std::map<std::string, std::function<Results(Inputs&, std::uint32_t)>> kFunctions = {
    {"curve",
     [](Inputs& in, std::uint32_t) -> Results {
         static const lcd::Curve table({{3, 1}, {-2, 4}, {0, 0.5}, {0, 7}, {9, -3}, {4.5, 2}});
         return {table.at(in.around(-4, 11)), table.highest()};
     }},

    {"pressureAtTemperature",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 40), in.around(0, 100), in.around(0, 150)};
         return {lcd::pressureAtTemperature(v[0], v[1], v[2])};
     }},
    {"hotPressure",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 40), in.around(0, 100), in.around(0, 150), in.around(0, 0.004)};
         return {lcd::hotPressure(v[0], v[1], v[2], v[3])};
     }},
    {"coldPressure",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 40), in.around(0, 100), in.around(0, 150), in.around(0, 0.004)};
         return {lcd::coldPressure(v[0], v[1], v[2], v[3])};
     }},

    {"wetness", [](Inputs& in, std::uint32_t) -> Results { return {lcd::wetness(in.around(-0.5, 5))}; }},
    {"wetGrip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(-0.5, 5), in.around(-5, 95), in.around(0, 1.2), in.around(-0.1, 1.1)};
         return {lcd::wetGrip(traitsOf(i), v[0], v[1], v[2], v[3])};
     }},
    {"wetRubberGrip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(0, 160), in.around(0, 40), load(in), in.around(-0.1, 1.2)};
         return {lcd::wetRubberGrip(traitsOf(i), v[0], v[1], v[2], v[3])};
     }},
    {"wetTrail",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(-0.5, 5), in.around(-5, 95), in.around(-0.1, 1.1)};
         return {lcd::wetTrail(traitsOf(i), v[0], v[1], v[2])};
     }},
    {"wetRelaxation",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{load(in), in.around(300, 6000), in.around(-0.1, 1.2)};
         return {lcd::wetRelaxation(v[0], v[1], v[2])};
     }},
    {"waterDrag",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 6), in.around(0, 110), in.around(0.1, 0.5), load(in)};
         return {lcd::waterDrag(v[0], v[1], v[2], v[3])};
     }},
    {"wetSurfaceGrip",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0.4, 1), in.around(-0.1, 1.2), in.around(0, 1.2)};
         return {lcd::wetSurfaceGrip(v[0], v[1], v[2])};
     }},
    {"wetWear",
     [](Inputs& in, std::uint32_t i) -> Results {
         return {lcd::wetWear(traitsOf(i), in.around(-0.1, 1.2))};
     }},
    {"wetHeat",
     [](Inputs& in, std::uint32_t i) -> Results {
         return {lcd::wetHeat(traitsOf(i), in.around(-0.1, 1.2))};
     }},
    {"wetRoadCooling",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-0.1, 1.2), in.around(-5, 95)};
         return {lcd::wetRoadCooling(v[0], v[1])};
     }},
    {"wetAirCooling",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-0.1, 1.2), in.around(-5, 95)};
         return {lcd::wetAirCooling(v[0], v[1])};
     }},
    {"wetRimCooling",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-0.1, 1.2), in.around(-5, 95)};
         return {lcd::wetRimCooling(v[0], v[1])};
     }},

    {"stripLoads",
     [](Inputs& in, std::uint32_t) -> Results {
         const lcd::Strips s = lcd::stripLoads({.camber = in.around(-0.15, 0.15),
                                                .pressure = in.around(10, 40),
                                                .bestPressure = in.around(-2, 35),
                                                .crown = in.around(0, 1),
                                                .growth = in.around(0, 0.005),
                                                .camberShift = in.around(-1, 9),
                                                .sideways = in.around(-3, 3)});
         return {s[0], s[1], s[2]};
     }},
    {"stripLoadGrip",
     [](Inputs& in, std::uint32_t) -> Results {
         const lcd::Strips loads = shares(in);
         const lcd::Strips grips = strips(in, 0.5, 1);
         return {lcd::stripLoadGrip(loads, grips, in.around(-0.1, 1))};
     }},
    {"tippingMoment",
     [](Inputs& in, std::uint32_t i) -> Results {
         return {lcd::tippingMoment({.load = in.around(-100, 12000),
                                     .sideForce = in.around(-15000, 15000),
                                     .width = in.within(0.1, 0.45),
                                     .inward = i % 2 == 0 ? 1.0 : -1.0,
                                     .strips = shares(in),
                                     .corneringStiffness = in.around(-10, 300000),
                                     .relaxation = in.around(0, 0.6)})};
     }},

    {"stepFlash",
     [](Inputs& in, std::uint32_t) -> Results {
         lcd::Strips flash = strips(in, -5, 80);
         const double mean = lcd::stepFlash(flash, {.loads = shares(in),
                                                    .heat = in.around(-100, 150000),
                                                    .slip = in.around(0, 3),
                                                    .speed = in.around(-5, 95),
                                                    .wetness = in.around(-0.1, 1.2),
                                                    .size = in.around(0, 1.6),
                                                    .step = in.around(0, 0.01)});
         return {flash[0], flash[1], flash[2], mean};
     }},
    {"overheatedGrip",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array s{strips(in, 40, 180), strips(in, 0, 60), strips(in, 40, 160), shares(in)};
         const std::array v{in.around(70, 120), in.around(-0.1, 1.5)};
         return {lcd::overheatedGrip(s[0], s[1], s[2], s[3], v[0], v[1])};
     }},
    {"rollingHeatShare",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 200), in.around(50, 120)};
         return {lcd::rollingHeatShare(v[0], v[1])};
     }},
    {"wearAtTemperature",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 200), in.around(50, 120)};
         return {lcd::wearAtTemperature(v[0], v[1])};
     }},
    {"heatHistoryGrip",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(-100, 2e6), in.around(0, 0.01)};
         return {lcd::heatHistoryGrip(v[0], v[1])};
     }},

    {"wornGrip", [](Inputs& in, std::uint32_t) -> Results { return {lcd::wornGrip(in.around(-0.2, 1.2))}; }},
    {"treadDirt",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(0, 1), in.around(-5, 95), in.around(0, 0.1), in.around(-0.2, 1.2)};
         return {lcd::treadDirt(v[0], static_cast<lcd::Surface>(i % 7), v[1], v[2], v[3])};
     }},
    {"beltGrowth",
     [](Inputs& in, std::uint32_t) -> Results { return {lcd::beltGrowth(in.around(-600, 600))}; }},
    {"radiusLoss",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array<float, 16> wear = treadWear(in);
         const lcd::FlatSpot spot{.severity = in.around(0, 0.1),
                                  .wear = wear,
                                  .rotation = in.around(-20, 20),
                                  .spin = in.around(-300, 300)};
         const std::array v{in.around(0.1, 0.4), in.around(0, 0.2)};
         const lcd::RadiusLoss loss = lcd::radiusLoss(spot, v[0], v[1]);
         return {loss.size, loss.rate};
     }},
    {"flatSpotShake",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 0.1), in.around(-20, 20), in.around(-300, 300), load(in)};
         const std::array<float, 16> wear = treadWear(in);
         return {lcd::flatSpotShake({.severity = v[0], .wear = wear, .rotation = v[1], .spin = v[2]}, v[3])};
     }},

    {"carSlip",
     [](Inputs& in, std::uint32_t) -> Results {
         const lcd::CarSlip s = lcd::carSlip({wheel(in), wheel(in), wheel(in), wheel(in)});
         return {s.frontAngleDegrees,
                 s.front,
                 s.rear,
                 s.all,
                 s.braking,
                 s.frontRatio,
                 s.frontOnRoad ? 1.0 : 0.0,
                 s.frontGrounded ? 1.0 : 0.0};
     }},
    {"slipMargins",
     [](Inputs& in, std::uint32_t) -> Results {
         const std::array v{in.around(0, 300), in.around(-0.2, 1.2), in.around(-0.2, 1.2)};
         return {lcd::throttleSlipAllowance(v[0], v[1]), lcd::brakeSlipMargin(v[2])};
     }},

    {"groundUnder",
     [](Inputs& in, std::uint32_t i) -> Results {
         MadeUpGround ground(in, i);
         const double angle = in.within(-4, 4);
         lcd::ContactPatch patch;
         patch.middle = {in.within(-3, 3), in.within(-3, 3)};
         patch.from = in.within(0, 4);
         patch.heading = {lcd::js::sin(angle), lcd::js::cos(angle)};
         patch.halfLength = in.within(-0.005, 0.25);
         patch.halfWidth = in.within(0.05, 0.2);
         patch.radius = in.within(0.13, 0.4);
         patch.steepest = in.within(0.05, 0.6);
         lcd::GroundHit hit{.height = -99.0};
         const bool found = lcd::groundUnder(patch, ground, hit);
         return {found ? 1.0 : 0.0, hit.height, hit.normal.x, hit.normal.y, hit.normal.z, hit.grip};
     }},

    {"brushPeakSlip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{load(in), in.around(0.2, 1.2), in.around(0.5, 1.5)};
         return {lcd::brushPeakSlip(brushOf(i), v[0], v[1], v[2])};
     }},
    {"brushForces",
     [](Inputs& in, std::uint32_t i) -> Results {
         lcd::BrushTyre tyre = brushOf(i);
         tyre.combinedExponent = std::array{2.0, 1.8, 2.5}[i % 3];
         const std::array v{in.around(-1.2, 1.2), in.around(-0.8, 0.8), in.around(0.03, 0.3)};
         const lcd::BrushForces f = lcd::brushForces(tyre, v[0], v[1], v[2]);
         return {f.x, f.y, f.slip};
     }},
    {"brushStiffness",
     [](Inputs& in, std::uint32_t i) -> Results {
         return {lcd::brushStiffness(brushOf(i), in.around(0.03, 0.3))};
     }},
    {"brushRelaxation",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{load(in), in.around(-0.1, 2)};
         return {lcd::brushRelaxation(brushOf(i), v[0], v[1])};
     }},
    {"brushSpeedGrip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(0, 60), in.around(0, 60), in.around(0, 6)};
         return {lcd::brushSpeedGrip(brushOf(i), v[0]), lcd::brushSpeedGrip(brushOf(i), v[1], v[2])};
     }},

    {"grip", [](Inputs& in, std::uint32_t i) -> Results { return {tyreOf(i).grip.at(in.around(-20, 250))}; }},
    {"springRate",
     [](Inputs& in, std::uint32_t i) -> Results { return {tyreOf(i).springRate.at(in.around(0, 60))}; }},
    {"camberGrip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const lcd::Tyre& t = tyreOf(i);
         return {t.camberGrip ? t.camberGrip->at(in.around(-8, 8)) : 0.0};
     }},
    {"wearGrip",
     [](Inputs& in, std::uint32_t i) -> Results {
         const lcd::Tyre& t = tyreOf(i);
         return {t.wearGrip ? t.wearGrip->at(in.around(0, 40)) : 0.0};
     }},
    {"friction",
     [](Inputs& in, std::uint32_t i) -> Results {
         return {tyreOf(i).frictionSideways(load(in)), tyreOf(i).frictionAlong(load(in))};
     }},
    {"stiffness", [](Inputs& in, std::uint32_t i) -> Results { return {tyreOf(i).stiffness(load(in))}; }},
    {"peakSlipAt", [](Inputs& in, std::uint32_t i) -> Results { return {tyreOf(i).peakSlipAt(load(in))}; }},
    {"magicForces",
     [](Inputs& in, std::uint32_t i) -> Results {
         const std::array v{in.around(-4, 4), in.around(-4, 4)};
         const lcd::Tyre::Forces f = tyreOf(i).magicForces(v[0], v[1]);
         return {f.x, f.y, f.slipX, f.slipY};
     }},
    {"pressureGrip",
     [](Inputs& in, std::uint32_t i) -> Results { return {tyreOf(i).pressureGrip(in.around(5, 45))}; }},
    {"warmStiffness",
     [](Inputs& in, std::uint32_t i) -> Results { return {tyreOf(i).warmStiffness(in.around(0, 200))}; }},

    {"sidewaysForce",
     [](Inputs& in, std::uint32_t i) -> Results {
         const lcd::Tyre& tyre = tyres()[i % 13];
         const lcd::BrushTyre& brush = tyre.brush.value();
         const std::array v{in.within(500, 12000), in.within(0, 15)};
         const double grip = tyre.grip.at(0.5 * (tyre.data.heat.best[0] + tyre.data.heat.best[1])) *
                             tyre.pressureGrip(tyre.data.pressure.best);
         const double slip = lcd::js::tan(v[1] * (std::numbers::pi / 180.0));
         const double peak = lcd::brushPeakSlip(brush, v[0], grip, 1.0);
         return {tyre.frictionSideways(v[0]) * grip * lcd::brushSpeedGrip(brush, 50.0 * slip) * v[0] *
                 lcd::brushForces(brush, 0.0, slip, peak).y};
     }},
};

} // namespace

TEST_CASE("tyres come out of their data as in the web version") {
    for (std::size_t i = 0; i < std::size(kTyres); i++) {
        CAPTURE(std::string(kTyres[i].name));
        const std::array<double, 23> made = madeOf(tyres()[i]);
        for (std::size_t k = 0; k < made.size(); k++) {
            CAPTURE(k);
            CHECK(std::bit_cast<std::uint64_t>(made[k]) == std::bit_cast<std::uint64_t>(kTyres[i].made[k]));
        }
    }
}

TEST_CASE("the tyre functions give the web version's results to the last bit") {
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
