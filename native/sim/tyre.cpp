#include "sim/tyre.hpp"

#include "core/jsmath.hpp"
#include "sim/tyre_heat.hpp"
#include "sim/tyre_pressure.hpp"
#include "sim/tyre_wear.hpp"

#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

/// Of the reference load: a lighter load counts as this much
constexpr double kLeastLoad = 0.05;

std::optional<Curve> curveOf(const std::optional<CurvePoints>& points) {
    return points ? std::optional<Curve>(*points) : std::nullopt;
}

/// The shape whose force falls to `level` at three times the peak's slip
std::array<double, 2> fitMagicFormula(double level) {
    double low = 1.0001;
    double high = 1.99;
    for (int i = 0; i < 60; i++) {
        const double c = 0.5 * (low + high);
        const double force = js::sin(c * js::atan(3.0 * js::tan(std::numbers::pi / (2.0 * c))));
        if (force > level)
            low = c;
        else
            high = c;
    }
    const double c = 0.5 * (low + high);
    return {js::tan(std::numbers::pi / (2.0 * c)), c};
}

/// The first and last temperature with the most grip
std::array<double, 2> peakOf(const CurvePoints& grip) {
    double most = 0.0;
    for (const CurvePoint& p : grip)
        most = js::max(most, p.y);
    std::array<double, 2> peak{};
    bool found = false;
    for (const CurvePoint& p : grip) {
        if (!(p.y >= most - 1e-6))
            continue;
        if (!found)
            peak[0] = p.x;
        peak[1] = p.x;
        found = true;
    }
    return peak;
}

double friction(const std::optional<Curve>& curve, double load, double referenceLoad, double atReference,
                double exponent) {
    if (curve)
        return curve->at(load);
    return atReference * js::pow(js::max(kLeastLoad, load / referenceLoad), exponent - 1.0);
}

} // namespace

Tyre::Tyre(TyreData tyreData, double tyreSize)
    : data(std::move(tyreData)), size(tyreSize), grip(data.heat.grip), springRate(data.pressure.springRate),
      camberGrip(curveOf(data.camber.gripYCurve)), frictionY(curveOf(data.force.frictionCurveY)),
      frictionX(curveOf(data.force.frictionCurveX)) {
    const TyreForceData& force = data.force;
    const double load = force.referenceLoad;
    peakSlip = js::tan(force.peakSlipAngle * (std::numbers::pi / 180.0));
    peakForce = (frictionY ? frictionY->at(load) : force.frictionY) * load;
    peakBraking = force.peakSlipRatio;
    peakDriving = force.peakSlipRatio;
    if (force.curve == TyreCurve::Brush) {
        brush = makeBrushTyre(force, peakSlip);
        peakBraking = brushPeakBraking(*brush, brush->peakSlip);
        peakDriving = brushPeakDriving(*brush, brush->peakSlip);
    }
    const auto [b, c] = fitMagicFormula(force.slidingLevel);
    magicB = b;
    magicC = c;
    largestCamber = data.camber.thrustCubic > 0.0
                        ? std::sqrt(data.camber.thrustLinear / (3.0 * data.camber.thrustCubic))
                        : std::numeric_limits<double>::infinity();

    const TyreHeatData& heat = data.heat;
    peakTemperatures = peakOf(heat.grip);
    grainsBelow = heat.best[0] - 17.0;
    healsTo = heat.best[1] + 5.0;
    blistersAbove = heat.best[1] + 13.0;
    overheating = lcd::overheating(data);
    bulkCapacity = heat.bulkCapacity.value_or(0.62 * heat.carcassCapacity);
    surfaceToBulk = heat.surfaceToBulk.value_or(2.2 * heat.surfaceToCarcass);
    bulkToCarcass = heat.bulkToCarcass.value_or(1.4 * heat.surfaceToCarcass);

    if (data.wear) {
        CurvePoints points = data.wear->curve;
        for (CurvePoint& p : points)
            p.y = p.y / 100.0;
        wornOutAt = points.back().x;
        wearGrip.emplace(std::move(points));
    }
    wearCliff = lcd::wearCliff(data.wear ? &data.wear->curve : nullptr);
}

double Tyre::frictionSideways(double load) const {
    return friction(frictionY, load, data.force.referenceLoad, data.force.frictionY,
                    data.force.loadExponentY);
}

double Tyre::frictionAlong(double load) const {
    return friction(frictionX, load, data.force.referenceLoad, data.force.frictionX,
                    data.force.loadExponentX);
}

double Tyre::stiffness(double load) const {
    const double x = js::max(kLeastLoad, load / data.force.referenceLoad);
    const double stiffest = data.force.stiffestLoad * data.force.stiffestLoad;
    return (x * (stiffest + 1.0)) / (stiffest + x * x);
}

double Tyre::peakSlipAt(double load) const {
    const double held = js::max(load, kLeastLoad * data.force.referenceLoad);
    return (peakSlip * frictionSideways(held) * held) / (peakForce * stiffness(held));
}

double Tyre::magicForce(double slip) const {
    if (data.force.decays && slip > 1.0) {
        const double over = slip - 1.0;
        const double level = data.force.slidingLevel;
        return level + (1.0 - level) * js::exp(-js::max(0.0, data.force.slidingDecay) * over * over);
    }
    return js::sin(magicC * js::atan(magicB * slip));
}

Tyre::Forces Tyre::magicForces(double slipX, double slipY) const {
    const TyreForceData& f = data.force;
    double x = slipX;
    double y = slipY;
    if (f.crossed) {
        x = slipX * (1.0 - f.xLossByY * js::min(1.0, std::abs(slipY))) + f.xShiftByY * slipY;
        y = slipY * (1.0 - f.yLossByX * js::min(1.0, std::abs(slipX))) + f.yShiftByX * slipX;
    }
    const double slip = js::hypot(x, y);
    const double perSlip = slip > 1e-6 ? magicForce(slip) / slip : magicB * magicC;
    return {.x = x * perSlip, .y = y * perSlip, .slipX = x, .slipY = y};
}

double Tyre::pressureGrip(double pressure) const {
    const TyrePressureData& p = data.pressure;
    if (p.gripLossPerPsi)
        return js::max(0.5, 1.0 / (1.0 + *p.gripLossPerPsi * std::abs(pressure - p.best)));
    const double off = (pressure - p.best) / p.best;
    return js::max(0.5, 1.0 - p.gripLoss * off * off);
}

double Tyre::warmStiffness(double carcassTemperature) const {
    return js::max(0.7, 1.0 + data.heat.springPerDegree * (carcassTemperature - data.heat.springTemperature));
}

double beltGrowth(double spin) {
    return js::min(0.0045, 8.6e-6 * std::abs(spin));
}

double usualColdPressure(const TyreData& data) {
    if (data.pressure.set)
        return *data.pressure.set;
    const double gas = 0.5 * (data.heat.best[0] + data.heat.best[1]);
    const double cold =
        coldPressure(data.pressure.best, data.pressure.coldTemperature, gas, data.heat.rim.stretch);
    return js::round(cold * 10.0) / 10.0;
}

bool usesBlankets(const TyrePressureData& data) {
    return !data.blanketTemperature && data.coldTemperature >= 40.0;
}

double blanketTemperature(const TyreData& data) {
    if (data.pressure.blanketTemperature)
        return *data.pressure.blanketTemperature;
    if (usesBlankets(data.pressure))
        return data.pressure.coldTemperature;
    return js::min(80.0, 0.5 * (data.heat.best[0] + data.heat.best[1]));
}

} // namespace lcd
