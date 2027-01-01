#include "v4/world/damage.hpp"

#include "v4/world/ai_js.hpp"

#include <cmath>
#include <limits>

namespace lcd::v4 {

namespace {

constexpr double kWallSeverity = 1.25;
constexpr double kWallAeroFromMs = 2.0;
constexpr double kWallAeroFullMs = 20.0;
constexpr double kWallAeroExp = 1.3;
constexpr double kWallSuspensionFromMs = 6.0;
constexpr double kWallPunctureFromMs = 4.0;
constexpr double kCarAeroFromMs = 4.0;
constexpr double kCarAeroFullMs = 24.0;
constexpr double kCarAeroExp = 1.85;
constexpr double kCarSuspensionFromMs = 8.0;
constexpr double kCarPunctureFromMs = 6.5;
constexpr double kSuspensionFullMs = 22.0;
/// Toe a fully bent corner gets (rad)
constexpr double kBentToeRad = 0.04;
/// lc-sim's `RADIATOR_BLOCK_MAX`
constexpr double kRadiatorBlockMax = 0.8;

struct LevelParams {
    double scale;
    double terminalMs;
    bool punctures;
};

LevelParams paramsOf(DamageLevel level) {
    switch (level) {
    case DamageLevel::Off:
        return {0.0, std::numeric_limits<double>::infinity(), false};
    case DamageLevel::Reduced:
        return {0.5, 34.0, true};
    case DamageLevel::Full:
        break;
    }
    return {1.0, 24.0, true};
}

/// `zoneOf`: against the box's own proportions, so a hit near the nose corner counts as the front
DamageZone zoneOf(double x, double z, double hl, double hw) {
    const double nz = z / hl;
    const double nx = x / hw;
    if (std::abs(nz) * 1.4 >= std::abs(nx))
        return nz >= 0.0 ? DamageZone::Front : DamageZone::Rear;
    return nx >= 0.0 ? DamageZone::Left : DamageZone::Right;
}

/// `cornerOf`: the wheel (FR, FL, RR, RL) an impact lands on, none mid-body
std::optional<std::size_t> cornerOf(double x, double z, double hl, double hw) {
    if (std::abs(z) < 0.45 * hl || std::abs(x) < 0.45 * hw)
        return std::nullopt;
    const bool left = x > 0.0;
    if (z > 0.0)
        return left ? 1 : 0;
    return left ? 3 : 2;
}

} // namespace

double Mulberry32::next() {
    a_ += 0x6d2b79f5u;
    std::uint32_t t = a_;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
}

std::uint32_t hashString(std::string_view s) {
    std::uint32_t h = 2166136261u;
    for (const char c : s)
        h = (h ^ static_cast<std::uint32_t>(static_cast<unsigned char>(c))) * 16777619u;
    return h;
}

std::uint32_t damageSeed(std::string_view code) {
    return hashString(code) ^ 0x5bd1e995u;
}

std::uint32_t raceDamageSeed(std::uint32_t fieldSeed, std::uint32_t raceCount, std::string_view code) {
    return (fieldSeed + raceCount * 0x9e37u) ^ hashString(code) ^ 0x5bd1e995u;
}

std::optional<DamageLevel> damageLevelNamed(std::string_view name) {
    if (name == "off")
        return DamageLevel::Off;
    if (name == "reduced")
        return DamageLevel::Reduced;
    if (name == "full")
        return DamageLevel::Full;
    return std::nullopt;
}

std::pair<std::array<double, 4>, std::array<double, 4>> vehicleWheelEffects(const CarDamageEffects& e) {
    // Damage wheel (FR, FL, RR, RL) of each vehicle wheel (LF, RF, LR, RR)
    constexpr std::array<std::size_t, 4> kDamageToVehicleWheel{1, 0, 3, 2};
    std::pair<std::array<double, 4>, std::array<double, 4>> out;
    for (std::size_t i = 0; i < 4; i++) {
        out.first[i] = e.wheelGripMult[kDamageToVehicleWheel[i]];
        out.second[i] = e.wheelToeRad[kDamageToVehicleWheel[i]];
    }
    return out;
}

void CarDamage::reset() {
    front = rear = left = right = 0.0;
    suspension = {};
    toeSign_ = {};
    punctured = {};
    terminal = false;
    terminalReason.reset();
    dirty_ = true;
    version++;
}

bool CarDamage::pristine() const {
    if (terminal || front + rear + left + right != 0.0)
        return false;
    for (const double s : suspension)
        if (s != 0.0)
            return false;
    for (const bool p : punctured)
        if (p)
            return false;
    return true;
}

double CarDamage::overall() const {
    if (terminal)
        return 1.0;
    double worst = js::max(js::max(front, rear), js::max(left, right));
    for (const double s : suspension)
        worst = js::max(worst, s);
    bool any = false;
    for (const bool p : punctured)
        any = any || p;
    return js::min(1.0, worst * 0.8 + (any ? 0.25 : 0.0));
}

double& CarDamage::zone(DamageZone z) {
    switch (z) {
    case DamageZone::Front:
        return front;
    case DamageZone::Rear:
        return rear;
    case DamageZone::Left:
        return left;
    case DamageZone::Right:
        break;
    }
    return right;
}

std::optional<DamageReport> CarDamage::registerImpact(const DamageImpact& hit) {
    const LevelParams p = paramsOf(level);
    const bool isWall = hit.source == ImpactSource::Wall;
    const double aeroFrom = isWall ? kWallAeroFromMs : kCarAeroFromMs;
    // (a NaN speed is no impact)
    if (p.scale == 0.0 || terminal || !(hit.speedMs > aeroFrom))
        return std::nullopt;
    const double v = hit.speedMs * (isWall ? kWallSeverity : 1.0);
    const double aeroFull = isWall ? kWallAeroFullMs : kCarAeroFullMs;
    const double aeroExp = isWall ? kWallAeroExp : kCarAeroExp;
    const double suspFrom = isWall ? kWallSuspensionFromMs : kCarSuspensionFromMs;
    const double puncFrom = isWall ? kWallPunctureFromMs : kCarPunctureFromMs;
    const double boxZ = hit.localZ - centreAheadM_;
    const DamageZone at = zoneOf(hit.localX, boxZ, halfLengthM_, halfWidthM_);
    const double aero =
        p.scale * aiPow(js::min(1.0, js::max(0.0, (v - aeroFrom) / (aeroFull - aeroFrom))), aeroExp);
    double severity = aero;
    if (aero >= 0.02) {
        double& z = zone(at);
        z = js::min(1.0, z + aero);
    }

    bool puncture = false;
    if (const std::optional<std::size_t> c = cornerOf(hit.localX, boxZ, halfLengthM_, halfWidthM_)) {
        if (v > suspFrom) {
            const double bend = p.scale * js::min(1.0, (v - suspFrom) / (kSuspensionFullMs - suspFrom));
            if (toeSign_[*c] == 0.0)
                toeSign_[*c] = rng.next() < 0.6 ? -1.0 : 1.0;
            suspension[*c] = js::min(1.0, suspension[*c] + bend);
            severity = js::max(severity, bend);
        }
        if (p.punctures && !punctured[*c] && v > puncFrom &&
            rng.next() < js::min(0.6, (v - puncFrom) / 14.0)) {
            punctured[*c] = true;
            puncture = true;
        }
    }
    bool suspensionBroken = false;
    for (const double s : suspension)
        suspensionBroken = suspensionBroken || s >= 1.0;
    const bool ends = hit.speedMs >= p.terminalMs || suspensionBroken;
    if (ends) {
        terminal = true;
        terminalReason = suspensionBroken && hit.speedMs < p.terminalMs ? TerminalDamageReason::Suspension
                         : isWall                                       ? TerminalDamageReason::WallImpact
                                                                        : TerminalDamageReason::Collision;
    }
    if (severity < 0.02 && !puncture && !ends)
        return std::nullopt;
    dirty_ = true;
    version++;
    return DamageReport{severity, at, puncture, ends};
}

std::optional<SteeringPull> CarDamage::steeringPull(double thresholdRad) const {
    const double toeFr = toeSign_[0] * kBentToeRad * suspension[0];
    const double toeFl = toeSign_[1] * kBentToeRad * suspension[1];
    const double net = 0.5 * (toeFr - toeFl);
    if (std::abs(net) < thresholdRad)
        return std::nullopt;
    return net > 0.0 ? SteeringPull::Left : SteeringPull::Right;
}

CarDamageEffects CarDamage::effects() {
    if (!dirty_)
        return cached_;
    dirty_ = false;
    const double side = 0.5 * (left + right);
    CarDamageEffects& e = cached_;
    e.frontDownforceMult = js::max(0.45, 1.0 - 0.4 * front - 0.12 * side);
    e.rearDownforceMult = js::max(0.45, 1.0 - 0.3 * rear - 0.15 * side);
    e.dragMult = 1.0 + 0.06 * front + 0.08 * rear + 0.05 * side;
    for (std::size_t i = 0; i < 4; i++) {
        const double s = suspension[i];
        e.wheelToeRad[i] = toeSign_[i] * kBentToeRad * s;
        e.wheelGripMult[i] = (1.0 - 0.3 * s) * (punctured[i] ? 0.45 : 1.0);
    }
    e.powerMult = terminal ? 0.0 : 1.0;
    e.radiatorBlock = kRadiatorBlockMax * js::min(1.0, js::max(0.0, front));
    return e;
}

std::optional<AeroWakeState> withDamageWake(std::optional<AeroWakeState> wake,
                                            const CarDamageEffects* damage) {
    if (damage == nullptr)
        return wake;
    const CarDamageEffects& d = *damage;
    if (d.frontDownforceMult == 1.0 && d.rearDownforceMult == 1.0 && d.dragMult == 1.0)
        return wake;
    AeroWakeState w = wake.value_or(kCleanAirWakeState);
    const double frontMult = w.frontDownforceMultiplier * d.frontDownforceMult;
    const double rearMult = w.rearDownforceMultiplier * d.rearDownforceMult;
    w.dragMultiplier = w.dragMultiplier * d.dragMult;
    w.frontDownforceMultiplier = frontMult;
    w.rearDownforceMultiplier = rearMult;
    w.totalDownforceMultiplier = 0.5 * (frontMult + rearMult);
    return w;
}

} // namespace lcd::v4
