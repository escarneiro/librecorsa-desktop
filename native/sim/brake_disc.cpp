#include "sim/brake_disc.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <cstddef>

namespace lcd {

namespace {

constexpr double kStefanBoltzmann = 5.670374419e-8;
constexpr double kKelvin = 273.15;

/// What differs between carbon discs and iron ones
struct DiscPhysics {
    // Heat capacities (J/K)
    double surface;
    double core;
    /// Between the two (W/K)
    double conduction;
    // To the air (W/K): standing, and for each m/s
    double surfaceCooling;
    double surfaceCoolingPerSpeed;
    double coreCooling;
    double coreCoolingPerSpeed;
    double emissivity;
    /// m²
    double area;
    // °C
    double hottest;
    double glazesAbove;
};
constexpr DiscPhysics kCarbon{1150.0, 1450.0, 160.0, 6.0, 0.55, 8.0, 0.7, 0.88, 0.135, 1280.0, 980.0};
constexpr DiscPhysics kIron{2100.0, 3600.0, 220.0, 10.0, 1.35, 14.0, 1.65, 0.78, 0.165, 1020.0, 750.0};

/// mm for each MJ
double wearRate(DiscMaterial material) {
    switch (material) {
    case DiscMaterial::Carbon:
        return 0.008;
    case DiscMaterial::EnduranceCarbon:
        return 0.0011;
    case DiscMaterial::Steel:
        break;
    }
    return 0.0016;
}

/// From 0 to 1, in an S
double sigmoid(double x) {
    if (x >= 12.0)
        return 1.0;
    if (x <= -12.0)
        return 0.0;
    return 1.0 / (1.0 + js::exp(-x));
}

/// Straight lines between the points. Not `Curve`, whose last bits differ.
double padCurveAt(const CurvePoints& points, double temperature) {
    if (temperature <= points.front().x)
        return points.front().y;
    if (temperature >= points.back().x)
        return points.back().y;
    // Only when the temperature isn't a number
    if (points.size() == 1)
        return points.front().y;
    std::size_t i = 1;
    while (points[i].x < temperature)
        i++;
    const auto [x0, y0] = points[i - 1];
    const auto [x1, y1] = points[i];
    return y0 + ((y1 - y0) * (temperature - x0)) / (x1 - x0);
}

/// Grip that grows out of the cold and fades in the heat
struct PadLaw {
    double cold;
    /// What warmth adds. With `cold` it makes 1, but `1 - cold` would differ in the last bit.
    double warmth;
    double warmsAt;
    double warmsOver;
    double fade;
    double fadesAt;
    double fadesOver;
    /// Brings the best to 1
    double scale;
    double least;
};
double padLawAt(const PadLaw& law, double temperature, double glazed) {
    const double warm = law.cold + law.warmth * sigmoid((temperature - law.warmsAt) / law.warmsOver);
    const double hot = 1.0 - law.fade * sigmoid((temperature - law.fadesAt) / law.fadesOver);
    return js::max(law.least, js::min(1.0, warm * hot * law.scale) * glazed);
}

constexpr PadLaw kCarbonPads{0.78, 0.22, 90.0, 22.0, 0.40, 1030.0, 42.0, 1.004, 0.55};
constexpr PadLaw kEnduranceCarbonPads{0.4, 0.6, 155.0, 52.0, 0.45, 980.0, 38.0, 1.006, 0.4};
constexpr PadLaw kSteelPads{0.78, 0.22, 48.0, 14.0, 0.42, 790.0, 36.0, 1.003, 0.55};

} // namespace

double usualDiscThickness(DiscMaterial material, bool front) {
    return material == DiscMaterial::Steel && front ? 38.0 : 32.0;
}

BrakeDisc newBrakeDisc(const BrakeKind& kind, double temperature, double thickness) {
    return {.surface = temperature,
            .core = temperature,
            .glazing = 0.0,
            .grip = padGrip(kind, temperature, 0.0),
            .thickness = thickness,
            .newThickness = thickness};
}

double padGrip(const BrakeKind& kind, double temperature, double glazing) {
    const double glazed = 1.0 - 0.15 * clamp(glazing, 0.0, 1.0);
    if (!kind.pads.empty())
        return padCurveAt(kind.pads, temperature) * glazed;
    switch (kind.material) {
    case DiscMaterial::Carbon:
        return padLawAt(kCarbonPads, temperature, glazed);
    case DiscMaterial::EnduranceCarbon:
        return padLawAt(kEnduranceCarbonPads, temperature, glazed);
    case DiscMaterial::Steel:
        break;
    }
    return padLawAt(kSteelPads, temperature, glazed);
}

void stepBrakeDisc(BrakeDisc& disc, const BrakeKind& kind, const DiscInput& input) {
    const DiscPhysics& physics = kind.material == DiscMaterial::Steel ? kIron : kCarbon;
    // A worn disc holds less heat
    const double mass = js::max(0.65, disc.thickness / js::max(1e-6, disc.newThickness));
    const double power = js::max(0.0, input.torque) * std::abs(input.spin);
    const double speed = std::abs(input.speed);
    const double spray = 1.0 + 0.38 * js::min(1.0, js::max(0.0, input.wetness));
    const double surfaceCooling =
        (physics.surfaceCooling + physics.surfaceCoolingPerSpeed * speed) * input.cooling * spray;
    const double coreCooling =
        (physics.coreCooling + physics.coreCoolingPerSpeed * speed) * input.cooling * spray;

    // Glowing discs radiate
    const double hot = js::max(250.0, disc.surface + kKelvin);
    const double cool = js::max(250.0, input.air + kKelvin);
    const double radiated = physics.emissivity * kStefanBoltzmann * physics.area *
                            (hot * hot * hot * hot - cool * cool * cool * cool);

    const double inwards = physics.conduction * (disc.surface - disc.core);
    const double surfaceLoss = surfaceCooling * (disc.surface - input.air);
    const double coreLoss = coreCooling * (disc.core - input.air);
    const double surfaceChange =
        ((0.62 * power - inwards - surfaceLoss - radiated) / (physics.surface * mass)) * input.step;
    const double coreChange = ((0.38 * power + inwards - coreLoss) / (physics.core * mass)) * input.step;
    disc.surface = js::max(input.air, js::min(physics.hottest, disc.surface + surfaceChange));
    disc.core = js::max(input.air, js::min(physics.hottest, disc.core + coreChange));

    if (power > 0.0) {
        const double rate = wearRate(kind.material) * (1.0 + 1.8 * sigmoid((disc.surface - 720.0) / 90.0));
        disc.thickness = js::max(0.0, disc.thickness - rate * power * input.step * 1e-6);
    }
    if (disc.surface > physics.glazesAbove && power > 15000.0) {
        const double over = (disc.surface - physics.glazesAbove) / 200.0;
        disc.glazing = js::min(1.0, disc.glazing + over * 0.025 * input.step);
    }
    disc.grip = padGrip(kind, disc.surface, disc.glazing);
}

double frontBrakeShare(double set, double pedal, const BrakeMigration& migration) {
    const double pressed = js::max(0.0, js::min(1.0, pedal));
    const double past = migration.from > 0.0
                            ? js::max(0.0, (pressed - migration.from) / js::max(1e-6, 1.0 - migration.from))
                            : pressed;
    const double share = migration.exponent == 1.0 ? past : js::pow(past, migration.exponent);
    return js::max(0.35, js::min(0.75, set + migration.most * share));
}

} // namespace lcd
