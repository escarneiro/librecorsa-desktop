#include "v4/world/wet_plan.hpp"

#include "core/jsmath.hpp"
#include "v4/car_state.hpp"
#include "v4/drive_laws.hpp"
#include "v4/enveloping.hpp"
#include "v4/helpers.hpp"
#include "v4/tyre_laws.hpp"
#include "v4/tyre_water.hpp"
#include "v4/world/ai_js.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace lcd::v4 {

namespace {

constexpr double kShareStepMs = 10.0;
constexpr double kShareMin = 0.08;
constexpr double kPeakSlipSpeedMs = 2.0;

constexpr std::array<double, 28> kLevelsMm{0.0,  0.03, 0.06, 0.1, 0.14, 0.18, 0.23, 0.28, 0.34, 0.41,
                                           0.49, 0.58, 0.68, 0.8, 0.95, 1.1,  1.25, 1.4,  1.6,  1.8,
                                           2.0,  2.2,  2.4,  2.6, 2.8,  3.1,  3.6,  5.0};
constexpr double kWetsShare = 0.93;
constexpr double kFilmMm = 1.2;
constexpr double kStandingMm = 2.4;
constexpr double kFullWetsTreadMm = 3.5;
constexpr double kWetterS = 4.0;
constexpr double kDrierS = 40.0;

WetTraits waterTraits(const WetTyreTraits& t) {
    return WetTraits{t.wetGrip, t.clearMm, t.treadDepthMm};
}

const WetTyreTraits& traitsOf(const TyreRuntime& t) {
    return t.data.wetTraits ? *t.data.wetTraits : kSlickTraits;
}

struct WetAxle {
    WetAxle(const VehiclePhysics& v, bool rear, double waterMm_, double wear_)
        : tyre(v.tyre(rear ? 1 : 0)), traits(traitsOf(tyre)), psi(tyre.data.pressureData.optimalPsi),
          waterMm(waterMm_), wear(wear_), severity(v.realism.wetSeverity) {
        const TyreGeometry& geo = rear ? tyre.data.rear : tyre.data.front;
        const auto it = v.config.tyreCompounds.find(compoundForSlot(v.config, v4StartSlot(v.config)));
        if (it != v.config.tyreCompounds.end())
            measured = createTyreRuntime(it->second, rear);
        size = {geo.radius, geo.width};
        rate = js::max(1.0, tyre.pressureSpring.evaluate(psi) * geo.verticalRateScale);
        leanRad = -v.axles[rear ? 1 : 0].spec.staticCamber * (std::numbers::pi / 180.0);
        film = filmGrip(waterTraits(traits), waterMm, severity);
    }

    double own(double fz, TyreAxis axis) const {
        if (!measured)
            return 1.0;
        return tyrePeakMu(tyre, fz, axis) / js::max(0.1, tyrePeakMu(*measured, fz, axis));
    }

    double kept(double fz, double speedMs) const {
        const TyresCompoundData& td = tyre.data;
        std::array<double, 3> shares{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};
        computeBandLoadShares(shares, leanRad, psi, psi,
                              td.thermalData.pressureHeat ? td.thermalData.pressureHeat->crownGain : 0.0,
                              tyreCentrifugalGrowthM(speedMs / js::max(0.1, size[0])),
                              td.thermalData.stripCamberShift.value_or(kStripCamberShift), 0.0);
        WaterInput in;
        in.fz = fz;
        in.shares = shares;
        in.halfLength = patchHalfLengthM(size[0], fz / rate);
        in.width = size[1];
        in.pressurePsi = psi;
        in.waterMm = waterMm;
        in.speed = speedMs;
        in.wear = wear;
        in.severity = severity;
        return film * tyreWater(waterTraits(traits), in).gripLoadShare;
    }

    const TyreRuntime& tyre;
    std::optional<TyreRuntime> measured;
    const WetTyreTraits& traits;
    double psi;
    std::array<double, 2> size{};
    double rate = 1.0;
    double waterMm;
    double wear;
    double severity;
    double leanRad = 0.0;
    double film = 1.0;
};

double drivenShare(const WetTyreTraits* traits, double waterMm, double gripScale, double most) {
    const bool fullWets = (traits && traits->treadDepthMm ? *traits->treadDepthMm : 0.0) > kFullWetsTreadMm;
    const double standing = fullWets ? 1.0 : aiClamp((waterMm - kFilmMm) / (kStandingMm - kFilmMm), 0.0, 1.0);
    return (1.0 - (1.0 - kWetsShare) * standing) * js::min(1.0, most / js::max(0.1, gripScale));
}

} // namespace

WetShare wetShareOf(const VehiclePhysics& v, const GgvTable& table, double waterMm, double wear) {
    const std::array<WetAxle, 2> axles{WetAxle(v, false, waterMm, wear), WetAxle(v, true, waterMm, wear)};
    const ChassisData& ch = v.config.chassis;
    const double weight = (v.totalMassKg - v.fuelMassKg()) * kPlanG;
    const double ahead = v.cgToFrontM / js::max(0.1, v.wheelbaseM);
    const double halfTrack = 0.25 * js::max(0.4, ch.trackWidthFront + ch.trackWidthRear);
    WetShare out;
    out.lateralShare.fill(1.0);
    out.brakingShare.fill(1.0);
    for (std::size_t i = 0; i < WetShare::kPoints; i++) {
        const double speed = kShareStepMs * static_cast<double>(i);
        const double latG = interpTable(table.speedsMs, table.latG, speed, false);
        const double brakeG = interpTable(table.speedsMs, table.brakeG, speed, false);
        const double exp = aiClamp(axles[0].tyre.data.modelData.lsExpY, 0.5, 1.0);
        const double load = weight * aiPow(js::max(1.0, latG / js::max(0.1, table.latG[0])), 1.0 / exp);
        const std::array<double, 2> axleN{load * (1.0 - ahead), load * ahead};
        double lat = axles[0].film;
        double brake = axles[0].film;
        for (int it = 0; it < 4; it++) {
            const double x = js::min(0.9, lat * latG * ch.cgHeight / halfTrack * weight / load);
            double m = std::numeric_limits<double>::infinity();
            for (std::size_t a = 0; a < 2; a++) {
                const double n = axleN[a];
                const double outer = 0.5 * n * (1.0 + x);
                const double inner = 0.5 * n * (1.0 - x);
                m = js::min(
                    m, axles[a].own(outer, TyreAxis::Y) *
                           (outer * axles[a].kept(outer, speed) + inner * axles[a].kept(inner, speed)) / n);
            }
            lat = m;
            const double shift =
                js::min(0.9 * axleN[1], brake * brakeG * weight * ch.cgHeight / js::max(0.1, v.wheelbaseM));
            const std::array<double, 2> wheel{0.5 * (axleN[0] + shift), 0.5 * (axleN[1] - shift)};
            double sum = 0.0;
            for (std::size_t a = 0; a < 2; a++)
                sum += 2.0 * wheel[a] * axles[a].own(wheel[a], TyreAxis::X) * axles[a].kept(wheel[a], speed);
            brake = sum / load;
        }
        out.lateralShare[i] = aiClamp(lat, kShareMin, 1.0);
        out.brakingShare[i] = aiClamp(brake, kShareMin, 1.0);
    }
    return out;
}

double WetKey::waterMm() const {
    return kLevelsMm[level];
}

std::optional<std::uint8_t> WetKey::levelsFrom(const WetKey& other) const {
    if (compound != other.compound || wornQuarters != other.wornQuarters)
        return std::nullopt;
    return static_cast<std::uint8_t>(level > other.level ? level - other.level : other.level - level);
}

CarLimits WetKey::limits(const VehiclePhysics& v, const CarLimits& dry, double most) const {
    const TyresCompoundData& td = v.tyre(0).data;
    const double share = drivenShare(td.wetTraits ? &*td.wetTraits : nullptr, waterMm(), dry.gripScale, most);
    return dry.onWater(wetShareOf(v, *dry.table, waterMm(), wear()).ofIt(share));
}

std::optional<WetKey> WaterWatch::look(const VehiclePhysics& v, double dt) {
    double mean = 0.0;
    {
        double sum = 0.0;
        for (std::size_t i = 0; i < 4; i++)
            sum += v.wheelWaterDepthMm(i);
        mean = 0.25 * sum;
    }
    const double now = mean > 0.0 ? mean : 0.0;
    bool ownDry = false;
    for (const CompoundSlot s :
         {CompoundSlot::Supersoft, CompoundSlot::Soft, CompoundSlot::Medium, CompoundSlot::Hard})
        ownDry = ownDry || compoundForSlot(v.config, s) == v.compound;
    const auto& wt = v.tyre(0).data.wetTraits;
    const bool rainTyre = !ownDry && (wt && wt->treadDepthMm ? *wt->treadDepthMm : 0.0) > 0.0;
    if (now == 0.0 && !feltMm && !rainTyre)
        return std::nullopt;
    const double felt =
        feltMm ? *feltMm + (now - *feltMm) * js::min(1.0, dt / (now > *feltMm ? kWetterS : kDrierS)) : now;
    std::size_t up = kLevelsMm.size() - 1;
    for (std::size_t i = 0; i < kLevelsMm.size(); i++) {
        if (felt <= kLevelsMm[i]) {
            up = i;
            break;
        }
    }
    std::size_t level = up;
    if (on) {
        const std::size_t o = on->level;
        if (up < o && (up + 1 < o || felt > 0.5 * (kLevelsMm[o - 1] + kLevelsMm[o >= 2 ? o - 2 : 0])))
            level = up + 1 < o ? up + 1 : o;
    }
    if (now == 0.0 && felt < kLevelsMm[1]) {
        feltMm.reset();
        level = 0;
    } else {
        feltMm = felt;
    }
    if (level == 0 && !rainTyre)
        return std::nullopt;
    double worn = 0.0;
    for (const WheelState& w : v.wheels)
        worn = js::max(worn, w.wear);
    const double q = aiClamp(std::ceil(4.0 * worn), 0.0, 4.0);
    return WetKey{static_cast<std::uint8_t>(level), v.compound,
                  static_cast<std::uint8_t>(std::isnan(q) ? 0.0 : q)};
}

double rubberGrip(const VehiclePhysics& v) {
    const auto& w = v.wheels;
    const auto axle = [&](std::size_t a, std::size_t b) {
        const WetTyreTraits& traits = traitsOf(v.tyre(a >= 2 ? 1 : 0));
        const auto of = [&](std::size_t i) {
            return w[i].fz * evaluateWlfGripMultiplier(traits, w[i].surfaceTempC, kPeakSlipSpeedMs, w[i].fz,
                                                       v.wheelWetness(i));
        };
        const double fz = w[a].fz + w[b].fz;
        return fz > 1.0 ? (of(a) + of(b)) / fz : 1.0;
    };
    const double g = js::min(axle(0, 1), axle(2, 3));
    return std::isfinite(g) && g > 0.0 ? js::min(1.0, g) : 1.0;
}

} // namespace lcd::v4
