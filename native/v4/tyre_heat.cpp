#include "v4/tyre_heat.hpp"

#include "core/jsmath.hpp"
#include "v4/asphalt.hpp"
#include "v4/rust.hpp"

#include <cmath>

namespace lcd::v4 {

namespace {
constexpr double kRollLossFall = 70.0;
constexpr double kRollLossLeast = 0.4;

double exchange(double& ta, double ca, double& tb, double cb, double g, double dt) {
    if (g <= 0.0)
        return 0.0;
    const double q = g * (ta - tb) / (1.0 + g * dt * (1.0 / ca + 1.0 / cb));
    ta -= q * dt / ca;
    tb += q * dt / cb;
    return q;
}

double toReservoir(double& t, double c, double reservoir, double g, double dt) {
    if (g <= 0.0)
        return 0.0;
    const double next = (c / dt * t + g * reservoir) / (c / dt + g);
    const double q = (t - next) * c / dt;
    t = next;
    return q;
}
} // namespace

double smoothstep(double x, double low, double high) {
    if (x <= low)
        return 0.0;
    if (x >= high)
        return 1.0;
    const double t = (x - low) / (high - low);
    return t * t * (3.0 - 2.0 * t);
}

double rollingHeatLoss(double temperature, double reference) {
    return rclamp(exact::exp((reference - temperature) / kRollLossFall), kRollLossLeast, 1.0);
}

double gaugePressureOfGas(double coldPsi, double fromC, double gasC, double stretchPerPsi) {
    const double cold = coldPsi + kAtmospherePsi;
    const double raw = (cold * (gasC + kKelvin)) / (fromC + kKelvin);
    const double abs = stretchPerPsi > 0.0 ? raw / (1.0 + stretchPerPsi * js::max(0.0, raw - cold)) : raw;
    return abs - kAtmospherePsi;
}

double cureRate(double xi, double bulk, const CureParams& p) {
    const double gate = smoothstep(bulk, p.onset - p.onsetWidth, p.onset + p.onsetWidth);
    if (gate <= 0.0)
        return 0.0;
    const double tK = js::max(200.0, bulk + kKelvin);
    return gate * p.preExponential * exact::exp(-p.activation / (kGasConstant * tK)) * js::max(0.0, 1.0 - xi);
}

double cureGrip(double xi, const CureParams& p) {
    return 1.0 - p.greenLoss * (1.0 - smoothstep(xi, 0.0, p.plateau[0])) -
           p.agedLoss * smoothstep(xi, p.plateau[1], 1.0);
}

double blisterCliffGrip(double blister, const TreadConditionParams& p) {
    return 1.0 - p.blisterCliffLoss * smoothstep(blister, p.blisterCliff[0], p.blisterCliff[1]);
}

double treadConditionGrip(double xi, double grain, double blister, const CureParams& cure) {
    const double cliff = 1.0 - kBlisterCliffLoss * smoothstep(blister, kBlisterCliff[0], kBlisterCliff[1]);
    return cureGrip(xi, cure) * cliff * (1.0 - kGrainGripLoss * js::min(1.0, js::max(0.0, grain)));
}

PadParams PadParams::forCompound(bool enduranceSteel) {
    if (enduranceSteel)
        return {500.0, 0.12, {0.5, 5.0}, {3.0, 0.15}};
    return {450.0, 0.08, {0.5, 4.0}, {3.0, 0.15}};
}

TyreHeat TyreHeat::at(double tyreC, double discC, double coldPsi) {
    TyreHeat h;
    h.surf = {tyreC, tyreC, tyreC};
    h.bulk = {tyreC, tyreC, tyreC};
    h.carcass = h.gas = h.rim = tyreC;
    h.disc = h.pad = h.padInterface = discC;
    h.pressurePsi = coldPsi;
    return h;
}

void TyreHeat::puncture(double leak) {
    if (std::isfinite(leak) && leak > 0.0)
        leakPerS = js::max(leakPerS, leak);
}

double TyreHeat::tyreHeat(const TyreHeatParams& p) const {
    double h = p.cCarcass * carcass + p.cGas * gas + p.cRim * rim;
    for (std::size_t b = 0; b < 3; ++b)
        h += p.cSurf * surf[b] + p.cBulk * bulk[b];
    return h;
}

double TyreHeat::deflatedGasRatio(const TyreHeatParams& p) const {
    const double full = gaugePressureOfGas(p.coldPsi, p.coldReference, gas, p.stretchPerPsi) + kAtmospherePsi;
    return kAtmospherePsi / js::max(1.0, full);
}

double bandAirConductance(const TyreHeatParams& p, double v) {
    const double ratio = js::min(1e3, js::max(1e-3, std::fabs(v) / kAirCoolingReference));
    return p.surfAir[0] + p.surfAir[1] * exact::pow(ratio, kNusseltExponent) + p.surfAir[2] * v * v;
}

double stepTyreHeat(TyreHeat& c, const TyreHeatParams& p, const TyreHeatInput& in, double dt) {
    if (std::isnan(dt) || dt <= 0.0 || !std::isfinite(dt))
        return c.pressurePsi;
    const double v = std::fabs(in.wheelSpeed);
    const double fz = js::max(0.0, in.fz);
    const double heat = in.heatScale;
    const std::array<double, 3>& sh = in.shares;

    // Heat in: sliding friction per strip, rolling hysteresis per band
    const double rollFactor =
        p.pressureRollingGain != 0.0
            ? js::max(0.0, 1.0 + p.pressureRollingGain * (p.optimalPsi / js::max(1.0, c.pressurePsi) - 1.0))
            : 1.0;
    const double hyst = p.hysteresis * fz * v * heat * rollFactor;
    const double surfHyst = p.surfaceHysteresis * fz * v * heat * rollFactor;
    double carcassIn = 0.0;
    for (std::size_t b = 0; b < 3; ++b) {
        const double qF = p.treadHeatShare * js::max(0.0, in.stripPower[b]) * heat;
        const double tLoss = p.rollToBulk * c.bulk[b] + (1.0 - p.rollToBulk) * c.carcass;
        const double rollB = hyst * sh[b] * rollingHeatLoss(tLoss, p.rollReference);
        c.surf[b] += ((1.0 - p.fricToBulk) * qF + surfHyst * sh[b]) * dt / p.cSurf;
        c.bulk[b] += (p.fricToBulk * qF + p.rollToBulk * rollB) * dt / p.cBulk;
        carcassIn += (1.0 - p.rollToBulk) * rollB;
    }
    c.carcass += carcassIn * dt / p.cCarcass;

    // Conduction inside the tyre
    for (std::size_t b = 0; b < 3; ++b)
        exchange(c.surf[b], p.cSurf, c.bulk[b], p.cBulk, p.gSurfBulk, dt);
    for (std::size_t b = 0; b < 3; ++b)
        exchange(c.bulk[b], p.cBulk, c.carcass, p.cCarcass, p.gBulkCarcass, dt);
    exchange(c.surf[0], p.cSurf, c.surf[1], p.cSurf, p.gBandSurf, dt);
    exchange(c.surf[1], p.cSurf, c.surf[2], p.cSurf, p.gBandSurf, dt);
    exchange(c.bulk[0], p.cBulk, c.bulk[1], p.cBulk, p.gBandBulk, dt);
    exchange(c.bulk[1], p.cBulk, c.bulk[2], p.cBulk, p.gBandBulk, dt);
    exchange(c.carcass, p.cCarcass, c.gas, p.cGas, p.gCarcassGas, dt);
    exchange(c.gas, p.cGas, c.rim, p.cRim, p.gRimGas, dt);

    // Out to the air, the road and the water
    const double gAir = bandAirConductance(p, v);
    for (std::size_t b = 0; b < 3; ++b) {
        toReservoir(c.surf[b], p.cSurf, in.ambient, gAir, dt);
        if (fz > 0.0)
            toReservoir(c.surf[b], p.cSurf, in.track, (p.road + in.roadExtra) * sh[b], dt);
    }
    const double gCarcassAir = p.carcassAir[0] + p.carcassAir[1] * v + in.carcassExtra;
    toReservoir(c.carcass, p.cCarcass, in.ambient, gCarcassAir, dt);

    // The brake: the disc radiates and convects into the rim; the pad takes its share and touches the disc
    c.disc = in.discSurface;
    const double discK = in.discSurface + kKelvin;
    const double rimK = c.rim + kKelvin;
    const double qRad = kStefanBoltzmann * p.discRimEmissivity * p.discRimArea *
                        (discK * discK * discK * discK - rimK * rimK * rimK * rimK);
    c.rim += qRad * dt / p.cRim;
    const double speed = std::fabs(in.carSpeed);
    toReservoir(c.rim, p.cRim, in.discCore, p.discRimConvection[0] + p.discRimConvection[1] * speed, dt);
    toReservoir(c.rim, p.cRim, in.ambient, p.rimAir[0] + p.rimAir[1] * speed + in.rimExtra, dt);
    const double brakeW = js::max(0.0, in.brakePower);
    c.pad += p.pad.heatShare * brakeW * dt / p.pad.capacity;
    const double gContact = brakeW > 1.0 ? p.pad.contact[1] : p.pad.contact[0];
    toReservoir(c.pad, p.pad.capacity, in.discSurface, gContact, dt);
    toReservoir(c.pad, p.pad.capacity, in.ambient, p.pad.air[0] + p.pad.air[1] * speed, dt);
    c.padInterface = 0.5 * (c.disc + c.pad);

    // The gas: ideal at the cavity's mass, leaking through any puncture
    const double fullPsi = gaugePressureOfGas(p.coldPsi, p.coldReference, c.gas, p.stretchPerPsi);
    double psi = (fullPsi + kAtmospherePsi) * c.gasMassRatio - kAtmospherePsi;
    if (c.leakPerS > 0.0) {
        const double drive = exact::sqrt(js::max(0.0, psi) / js::max(1.0, p.optimalPsi));
        c.gasMassRatio = js::min(1.0, js::max(0.0, c.gasMassRatio / (1.0 + c.leakPerS * drive * dt)));
        psi = (fullPsi + kAtmospherePsi) * c.gasMassRatio - kAtmospherePsi;
    }
    c.pressurePsi = js::max(0.0, psi);

    // The compound: curing and blistering
    double bulkMean = 0.0;
    double bulkMax = c.bulk[0];
    for (std::size_t b = 0; b < 3; ++b) {
        bulkMean += sh[b] * c.bulk[b];
        bulkMax = js::max(bulkMax, c.bulk[b]);
    }
    const double xiRate = cureRate(c.xiCure, bulkMean, p.cure);
    if (xiRate > 0.0) {
        const double k = xiRate / js::max(1e-12, 1.0 - c.xiCure);
        c.xiCure = 1.0 - (1.0 - c.xiCure) * exact::exp(-k * dt);
    }
    if (bulkMax > p.tread.blisterOnset)
        c.blister = js::min(1.0, c.blister + p.tread.blisterRate * (bulkMax - p.tread.blisterOnset) * dt);
    return c.pressurePsi;
}

} // namespace lcd::v4
