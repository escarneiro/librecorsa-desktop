// Upstream's `setup_wire.rs`: the garage setup's fields, their ranges, and the LCS4 wire
#include "v4/setup_wire.hpp"

#include <bit>
#include <cmath>
#include <cstring>

namespace lcd::v4 {

namespace {

constexpr std::array<double ChassisSetup::*, kSetupWireFieldCount> kMembers{{
    &ChassisSetup::frontWingClicks,
    &ChassisSetup::rearWingClicks,
    &ChassisSetup::rideHeightFrontMm,
    &ChassisSetup::rideHeightRearMm,
    &ChassisSetup::springFrontPct,
    &ChassisSetup::springRearPct,
    &ChassisSetup::arbFrontPct,
    &ChassisSetup::arbRearPct,
    &ChassisSetup::bumpFrontPct,
    &ChassisSetup::bumpRearPct,
    &ChassisSetup::fastBumpFrontPct,
    &ChassisSetup::fastBumpRearPct,
    &ChassisSetup::reboundFrontPct,
    &ChassisSetup::reboundRearPct,
    &ChassisSetup::fastReboundFrontPct,
    &ChassisSetup::fastReboundRearPct,
    &ChassisSetup::toeFrontDeg,
    &ChassisSetup::toeRearDeg,
    &ChassisSetup::brakePowerPct,
    &ChassisSetup::engineBrakingPct,
    &ChassisSetup::steerRatioDelta,
    &ChassisSetup::bumpStopRateFrontPct,
    &ChassisSetup::bumpStopRateRearPct,
    &ChassisSetup::bumpStopRangeFrontMm,
    &ChassisSetup::bumpStopRangeRearMm,
    &ChassisSetup::diffPreloadNm,
    &ChassisSetup::brakeDuctFront,
    &ChassisSetup::brakeDuctRear,
    &ChassisSetup::fuelDeltaKg,
    &ChassisSetup::heaveSpringFrontPct,
    &ChassisSetup::heaveSpringRearPct,
    &ChassisSetup::heavePackerFrontMm,
    &ChassisSetup::heavePackerRearMm,
    &ChassisSetup::cornerPackerFrontMm,
    &ChassisSetup::cornerPackerRearMm,
    &ChassisSetup::heaveBumpFrontPct,
    &ChassisSetup::heaveBumpRearPct,
    &ChassisSetup::heaveFastBumpFrontPct,
    &ChassisSetup::heaveFastBumpRearPct,
    &ChassisSetup::heaveReboundFrontPct,
    &ChassisSetup::heaveReboundRearPct,
    &ChassisSetup::heaveFastReboundFrontPct,
    &ChassisSetup::heaveFastReboundRearPct,
    &ChassisSetup::radiatorTapeSteps,
    &ChassisSetup::gearRatioSet,
    &ChassisSetup::tyreBlankets,
    &ChassisSetup::casterFrontDeg,
    &ChassisSetup::diffPowerPct,
    &ChassisSetup::diffCoastPct,
    &ChassisSetup::finalDrivePct,
    &ChassisSetup::turboBoostPct,
    &ChassisSetup::awdCentreLockPct,
    &ChassisSetup::chassisTorsionPct,
    &ChassisSetup::trackWidthFrontMm,
    &ChassisSetup::trackWidthRearMm,
    &ChassisSetup::heaveInerterFrontPct,
    &ChassisSetup::heaveInerterRearPct,
    &ChassisSetup::damperKneeFrontPct,
    &ChassisSetup::damperKneeRearPct,
    &ChassisSetup::diffRampPowerDeg,
    &ChassisSetup::diffRampCoastDeg,
}};

/// `a * b` and the error of its rounding (Dekker)
void twoProduct(double a, double b, double& p, double& e) {
    constexpr double kSplit = 134'217'729.0; // 2^27 + 1
    const auto split = [](double x, double& hi, double& lo) {
        const double c = kSplit * x;
        hi = c - (c - x);
        lo = x - hi;
    };
    p = a * b;
    double ah = 0.0, al = 0.0, bh = 0.0, bl = 0.0;
    split(a, ah, al);
    split(b, bh, bl);
    e = ((ah * bh - p) + ah * bl + al * bh) + al * bl;
}

std::uint16_t u16At(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8));
}

std::uint32_t u32At(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

void put(std::span<std::uint8_t> out, std::size_t at, std::uint32_t v, std::size_t bytes) {
    for (std::size_t k = 0; k < bytes; ++k) {
        out[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
    }
}

} // namespace

double jsRound(double y) {
    const double f = std::floor(y);
    return y - f >= 0.5 ? f + 1.0 : f;
}

double jsToFixed3(double x) {
    const bool neg = x < 0.0;
    const double a = neg ? -x : std::abs(x);
    double p = 0.0, e = 0.0;
    twoProduct(a, 1000.0, p, e);
    const double f = std::floor(p);
    const double d = p - f;
    const double n = d > 0.5 || (d == 0.5 && e >= 0.0) ? f + 1.0 : f;
    const double v = n / 1000.0;
    return neg ? -v : v;
}

const std::array<const char*, kSetupWireFieldCount> kSetupWireFields{{
    "frontWingClicks",
    "rearWingClicks",
    "rideHeightFrontMm",
    "rideHeightRearMm",
    "springFrontPct",
    "springRearPct",
    "arbFrontPct",
    "arbRearPct",
    "bumpFrontPct",
    "bumpRearPct",
    "fastBumpFrontPct",
    "fastBumpRearPct",
    "reboundFrontPct",
    "reboundRearPct",
    "fastReboundFrontPct",
    "fastReboundRearPct",
    "toeFrontDeg",
    "toeRearDeg",
    "brakePowerPct",
    "engineBrakingPct",
    "steerRatioDelta",
    "bumpStopRateFrontPct",
    "bumpStopRateRearPct",
    "bumpStopRangeFrontMm",
    "bumpStopRangeRearMm",
    "diffPreloadNm",
    "brakeDuctFront",
    "brakeDuctRear",
    "fuelDeltaKg",
    "heaveSpringFrontPct",
    "heaveSpringRearPct",
    "heavePackerFrontMm",
    "heavePackerRearMm",
    "cornerPackerFrontMm",
    "cornerPackerRearMm",
    "heaveBumpFrontPct",
    "heaveBumpRearPct",
    "heaveFastBumpFrontPct",
    "heaveFastBumpRearPct",
    "heaveReboundFrontPct",
    "heaveReboundRearPct",
    "heaveFastReboundFrontPct",
    "heaveFastReboundRearPct",
    "radiatorTapeSteps",
    "gearRatioSet",
    "tyreBlankets",
    "casterFrontDeg",
    "diffPowerPct",
    "diffCoastPct",
    "finalDrivePct",
    "turboBoostPct",
    "awdCentreLockPct",
    "chassisTorsionPct",
    "trackWidthFrontMm",
    "trackWidthRearMm",
    "heaveInerterFrontPct",
    "heaveInerterRearPct",
    "damperKneeFrontPct",
    "damperKneeRearPct",
    "diffRampPowerDeg",
    "diffRampCoastDeg",
}};

const std::array<SetupRange, kSetupWireFieldCount> kChassisLimits{{
    {-25.0, 25.0, 1.0},   {-25.0, 25.0, 1.0},   {-15.0, 15.0, 1.0},   {-15.0, 15.0, 1.0},
    {-30.0, 30.0, 1.5},   {-30.0, 30.0, 1.5},   {-50.0, 50.0, 5.0},   {-50.0, 50.0, 5.0},
    {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},
    {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},
    {-0.6, 0.6, 0.01},    {-0.6, 0.6, 0.01},    {-20.0, 0.0, 1.0},    {-50.0, 100.0, 5.0},
    {-2.6, 3.4, 0.1},     {-60.0, 100.0, 10.0}, {-60.0, 100.0, 10.0}, {-15.0, 20.0, 1.0},
    {-15.0, 20.0, 1.0},   {-80.0, 200.0, 10.0}, {-3.0, 3.0, 1.0},     {-3.0, 3.0, 1.0},
    {-50.0, 80.0, 1.0},   {-40.0, 60.0, 2.0},   {-40.0, 60.0, 2.0},   {-15.0, 25.0, 1.0},
    {-15.0, 25.0, 1.0},   {-15.0, 25.0, 1.0},   {-15.0, 25.0, 1.0},   {-40.0, 40.0, 5.0},
    {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},
    {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-40.0, 40.0, 5.0},   {-2.0, 4.0, 1.0},
    {0.0, 15.0, 1.0},     {-1.0, 1.0, 1.0},     {-4.0, 6.0, 0.1},     {-40.0, 40.0, 1.0},
    {-40.0, 40.0, 1.0},   {-12.0, 12.0, 0.2},   {-35.0, 0.0, 5.0},    {-50.0, 50.0, 5.0},
    {-35.0, 35.0, 5.0},   {-20.0, 20.0, 2.0},   {-30.0, 30.0, 5.0},   {-100.0, 100.0, 5.0},
    {-100.0, 100.0, 5.0}, {-50.0, 100.0, 5.0},  {-50.0, 100.0, 5.0},  {-20.0, 20.0, 1.0},
    {-20.0, 20.0, 1.0},
}};

std::array<double, kSetupWireFieldCount> ChassisSetup::toArray() const {
    std::array<double, kSetupWireFieldCount> v{};
    for (std::size_t i = 0; i < kSetupWireFieldCount; ++i) {
        v[i] = this->*kMembers[i];
    }
    return v;
}

ChassisSetup ChassisSetup::fromArray(const std::array<double, kSetupWireFieldCount>& v) {
    ChassisSetup s;
    for (std::size_t i = 0; i < kSetupWireFieldCount; ++i) {
        s.*kMembers[i] = v[i];
    }
    return s;
}

std::uint32_t setupWireFieldsHash() {
    std::uint32_t h = 0x811c'9dc5;
    for (std::size_t i = 0; i < kSetupWireFieldCount; ++i) {
        if (i > 0) {
            h = (h ^ static_cast<std::uint32_t>(',')) * 0x0100'0193U;
        }
        for (const char* c = kSetupWireFields[i]; *c != 0; ++c) {
            h = (h ^ static_cast<std::uint32_t>(static_cast<unsigned char>(*c))) * 0x0100'0193U;
        }
    }
    return h;
}

double clampField(std::size_t index, double v) {
    if (!std::isfinite(v)) {
        return 0.0;
    }
    if ((index == 6 || index == 7) && v <= kArbDetachedPct) {
        return kArbDetachedPct;
    }
    const SetupRange& r = kChassisLimits[index];
    const double stepped = jsRound(v / r.step) * r.step;
    double held = stepped > r.max ? r.max : stepped;
    held = held < r.min ? r.min : held;
    return jsToFixed3(held);
}

ChassisSetup clampChassisSetup(const ChassisSetup& setup) {
    std::array<double, kSetupWireFieldCount> v = setup.toArray();
    for (std::size_t i = 0; i < v.size(); ++i) {
        v[i] = clampField(i, v[i]);
    }
    return ChassisSetup::fromArray(v);
}

bool encodeChassisSetupWire(const ChassisSetup& setup, std::span<std::uint8_t> out) {
    if (out.size() < kSetupWireBytes) {
        return false;
    }
    const std::array<double, kSetupWireFieldCount> clean = clampChassisSetup(setup).toArray();
    put(out, 0, kSetupWireMagic, 4);
    put(out, 4, kSetupWireVersion, 2);
    put(out, 6, static_cast<std::uint32_t>(kSetupWireFieldCount), 2);
    put(out, 8, setupWireFieldsHash(), 4);
    put(out, 12, 0, 4);
    for (std::size_t i = 0; i < clean.size(); ++i) {
        put(out, kSetupWireHeaderBytes + i * 4, std::bit_cast<std::uint32_t>(static_cast<float>(clean[i])),
            4);
    }
    return true;
}

std::optional<ChassisSetup> decodeChassisSetupWire(std::span<const std::uint8_t> bytes, std::string* error) {
    const auto fail = [&](const std::string& why) -> std::optional<ChassisSetup> {
        if (error != nullptr) {
            *error = "setup wire: " + why;
        }
        return std::nullopt;
    };
    if (bytes.size() < kSetupWireHeaderBytes) {
        return fail("shorter than its header");
    }
    if (u32At(bytes, 0) != kSetupWireMagic) {
        return fail("magic is not LCS4");
    }
    if (u16At(bytes, 4) != kSetupWireVersion) {
        return fail("version " + std::to_string(u16At(bytes, 4)) + ", want 1");
    }
    if (u16At(bytes, 6) != kSetupWireFieldCount) {
        return fail(std::to_string(u16At(bytes, 6)) + " fields, want 61");
    }
    if (u32At(bytes, 8) != setupWireFieldsHash()) {
        return fail("another field order");
    }
    if (u32At(bytes, 12) != 0) {
        return fail("reserved word is not 0");
    }
    if (bytes.size() < kSetupWireBytes) {
        return fail(std::to_string(bytes.size()) + " bytes, want 260");
    }
    std::array<double, kSetupWireFieldCount> v{};
    for (std::size_t i = 0; i < v.size(); ++i) {
        v[i] = static_cast<double>(std::bit_cast<float>(u32At(bytes, kSetupWireHeaderBytes + i * 4)));
    }
    return clampChassisSetup(ChassisSetup::fromArray(v));
}

} // namespace lcd::v4
