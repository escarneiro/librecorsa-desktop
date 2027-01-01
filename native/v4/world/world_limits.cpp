// The g-g-v table a car without a model's own plans on (lc-ai's `world/limits.rs`): given, or measured on the
// car's own V4 physics, each at seven speeds on level ground with no wind (a slow steer ramp holding the
// speed, the best 0.4 s of lateral acceleration; full brake with the computer's ABS; full throttle with its
// TC).
#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "sim/ground.hpp"
#include "v4/brakes.hpp"
#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"
#include "v4/world/world.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <tuple>

namespace lcd::v4 {

namespace {

constexpr double kMeasureG = 9.80665;
constexpr std::array<double, 7> kSpeedsMs{14.0, 24.0, 36.0, 48.0, 60.0, 74.0, 90.0};
constexpr std::size_t kSettleSteps = 150;
constexpr std::size_t kRampSteps = 2000;
constexpr std::size_t kRampMeanSteps = 200;
constexpr double kRampLateralMs2 = 50.0;
constexpr double kRampSlipRad = 0.2;
constexpr double kRampSlideRad = 0.2;
constexpr double kRampSlowed = 0.7;
constexpr std::size_t kStraightLeadSteps = 75;
constexpr std::size_t kBrakeSteps = 175;
constexpr std::size_t kDriveSteps = 250;
constexpr double kTcSpin = 0.12;
constexpr double kLeastG = 0.1;

constexpr double kAiAbsV4Target = 0.95;
constexpr double kAiAbsV4TargetRear = 0.85;
constexpr double kAiAbsV4Kp = 0.3;
constexpr double kAiAbsV4Ki = 10.0;
constexpr double kAiAbsV4Floor = 0.12;
constexpr double kAiAbsV4RefSpeedMs = 20.0;
constexpr double kAiAbsV4SpeedGainMin = 0.4;

/// lc-track's `FlatGroundQuery` at height 0: road everywhere
class FlatRoad : public Ground {
public:
    bool at(GroundPoint /*place*/, double from, GroundHit& hit) override {
        if (0.0 > from)
            return false;
        hit.height = 0.0;
        hit.normal = {0.0, 1.0, 0.0};
        hit.surface = Surface::Road;
        hit.traits = kUsualSurfaces[Surface::Road];
        hit.grip = hit.traits.grip;
        hit.layer = 65535; // no layer, as lc-track's flat ground
        return true;
    }
    bool smooth() const override { return true; }
};

std::runtime_error fail(const std::string& why) {
    return std::runtime_error("car limits: " + why);
}

std::vector<double> numbers(const nlohmann::json& o, const char* key, std::optional<std::size_t> n) {
    std::vector<double> xs;
    bool ok = o.contains(key) && o[key].is_array();
    if (ok) {
        for (const auto& x : o[key]) {
            if (!x.is_number() || !std::isfinite(x.get<double>())) {
                ok = false;
                break;
            }
            xs.push_back(x.get<double>());
        }
    }
    if (ok)
        ok = n ? xs.size() == *n : xs.size() >= 2 && xs.size() <= 32;
    if (!ok)
        throw fail(std::string(key) + " is not its list of numbers");
    return xs;
}

/// The speed held on the pedals: a PI on the error
struct Hold {
    double v;
    double i;
    std::pair<double, double> pedals(double speed) {
        const double e = v - speed;
        i = aiClamp(i + 0.4 * e * kFixedDt, -0.5, 1.0);
        const double u = 0.15 * e + i + 0.2;
        return u >= 0.0 ? std::pair{rmin(u, 1.0), 0.0} : std::pair{0.0, rmin(-u, 1.0)};
    }
};

} // namespace

/// lc-ai's `ai_abs` on V4: a PI per wheel on its slip against a share of the tyre's peak
std::array<double, 4> aiAbsV4(std::array<double, 4>& state, const std::array<WheelState, 4>& wheels,
                              double speed, double dt) {
    std::array<double, 4> out{1.0, 1.0, 1.0, 1.0};
    for (std::size_t i = 0; i < 4; i++) {
        const WheelState& wi = wheels[i];
        const double slip = absWheelSlip(wi.slipRatio, wi.fz, wi.vx, wi.omega, wi.rollingRadius);
        double lock = speed > 3.0 ? js::max(0.0, slip) / js::max(0.02, wi.peakBrakeSlipRatio) : 0.0;
        if (speed > 3.0 && wi.slipRatio < 0.0 && std::isfinite(wi.slipOfPeak))
            lock = js::max(lock, wi.slipOfPeak);
        const double mu =
            std::isfinite(wi.brakeDisc.muFactor) ? aiClamp(wi.brakeDisc.muFactor, 0.5, 1.5) : 1.0;
        const double gain = aiClamp(speed / kAiAbsV4RefSpeedMs, kAiAbsV4SpeedGainMin, 1.0) / mu;
        const double e = aiClamp(lock - (wi.isFront ? kAiAbsV4Target : kAiAbsV4TargetRear), -1.0, 1.0);
        state[i] = aiClamp(state[i] - kAiAbsV4Ki * gain * e * dt, kAiAbsV4Floor, 1.0);
        out[i] = aiClamp(state[i] - kAiAbsV4Kp * gain * e, kAiAbsV4Floor, 1.0);
    }
    return out;
}

std::optional<std::pair<std::shared_ptr<const OwnGgvTable>, std::uint64_t>>
World::ownLimits(std::uint32_t vehicleCode) const {
    for (const OwnLimits& l : ownLimits_)
        if (l.code == vehicleCode)
            return std::pair{l.table, l.measured};
    return std::nullopt;
}

std::string World::carLimitsJson(std::uint32_t vehicleCode, const std::string& json) {
    const Registered* reg = nullptr;
    for (const Registered& r : registered_)
        if (r.code == vehicleCode)
            reg = &r;
    if (reg == nullptr)
        throw fail("vehicle code " + std::to_string(vehicleCode) + " is not registered");
    if (reg->car.carId)
        throw fail("vehicle code " + std::to_string(vehicleCode) + " is planned on its model's table");
    const double lock = reg->car.config.chassis.maxRoadWheelDeg;
    const double wheelbase = reg->car.config.chassis.wheelbase;
    nlohmann::json o;
    try {
        o = nlohmann::json::parse(json);
    } catch (const std::exception& e) {
        throw fail(e.what());
    }
    if (!o.is_object())
        throw fail("not an object");
    for (const auto& [k, _] : o.items())
        if (k != "speedsMs" && k != "latG" && k != "brakeG" && k != "accelG")
            throw fail("no field \"" + k + "\"");
    auto own = std::make_shared<OwnGgvTable>();
    if (o.empty()) {
        auto m = measureLimits(vehicleCode);
        own->speeds = std::move(m[0]);
        own->lat = std::move(m[1]);
        own->brake = std::move(m[2]);
        own->accel = std::move(m[3]);
    } else {
        own->speeds = numbers(o, "speedsMs", std::nullopt);
        bool rising = own->speeds[0] > 0.0;
        for (std::size_t i = 1; i < own->speeds.size(); i++)
            rising = rising && own->speeds[i] > own->speeds[i - 1];
        if (!rising)
            throw fail("speedsMs do not rise from above 0");
        const std::size_t n = own->speeds.size();
        own->lat = numbers(o, "latG", n);
        own->brake = numbers(o, "brakeG", n);
        for (const auto* list : {&own->lat, &own->brake})
            for (const double x : *list)
                if (x <= 0.0)
                    throw fail("latG and brakeG must be above 0");
        own->accel = numbers(o, "accelG", n);
    }
    nlohmann::json out = nlohmann::json::object();
    out["speedsMs"] = own->speeds;
    out["latG"] = own->lat;
    out["brakeG"] = own->brake;
    out["accelG"] = own->accel;
    own->table = GgvTable{own->speeds, own->lat, own->brake, own->accel, 1.0, lock, wheelbase};
    std::erase_if(ownLimits_, [&](const OwnLimits& l) { return l.code == vehicleCode; });
    ownLimitsMeasured_++;
    ownLimits_.push_back({vehicleCode, ownLimitsMeasured_, std::move(own)});
    return out.dump();
}

std::array<std::vector<double>, 4> World::measureLimits(std::uint32_t code) const {
    std::array<std::vector<double>, 4> out;
    for (const double v : kSpeedsMs) {
        const double accel = straightG(code, v, false);
        const std::array<double, 4> row{v, rmax(lateralG(code, v), kLeastG),
                                        rmax(-straightG(code, v, true), kLeastG), accel};
        for (const double x : row)
            if (!std::isfinite(x))
                throw fail("the car's run at " + std::to_string(v) + " m/s is not a number");
        for (std::size_t k = 0; k < 4; k++)
            out[k].push_back(row[k]);
        if (accel < 0.0 && out[0].size() >= 2)
            break;
    }
    return out;
}

std::pair<std::unique_ptr<World>, std::array<double, 2>> World::settled(std::uint32_t code, double v) const {
    auto w = std::make_unique<World>(std::make_shared<FlatRoad>(), nullptr);
    for (const Registered& r : registered_)
        if (r.code == code)
            w->registered_.push_back({r.code, r.car, FuelFlow{}});
    w->spawnCar(0, code, 0.0, 0.0, 0.0, 0.0, v);
    w->slots_[0].aiLite = true;
    Hold hold{v, 0.3};
    std::array<VehicleInputs, kMaxGridCars> inp{};
    for (std::size_t k = 0; k < kSettleSteps; k++) {
        std::tie(inp[0].throttle, inp[0].brake) = hold.pedals(w->slots_[0].vehicle.speedMs());
        w->step(inp);
    }
    return {std::move(w), std::array<double, 2>{hold.v, hold.i}};
}

double World::lateralG(std::uint32_t code, double v) const {
    auto [w, held] = settled(code, v);
    Hold hold{held[0], held[1]};
    double end = 0.0;
    {
        const VehiclePhysics& c = w->slots_[0].vehicle;
        const double turn = exact::atan2(c.config.chassis.wheelbase * kRampLateralMs2, v * v);
        end = aiClamp((turn + kRampSlipRad) / rmax(c.maxSteerRad, 1e-3), 0.0, 1.0);
    }
    std::array<VehicleInputs, kMaxGridCars> inp{};
    std::vector<double> across;
    across.reserve(kRampSteps);
    std::pair<double, double> prev{w->slots_[0].vehicle.velocity.x, w->slots_[0].vehicle.velocity.z};
    for (std::size_t k = 0; k < kRampSteps; k++) {
        std::tie(inp[0].throttle, inp[0].brake) = hold.pedals(w->slots_[0].vehicle.speedMs());
        inp[0].steer = -end * (static_cast<double>(k) / static_cast<double>(kRampSteps));
        w->step(inp);
        const VehiclePhysics& c = w->slots_[0].vehicle;
        const Quat& q = c.quaternion;
        const double lx = 1.0 - 2.0 * (q.y * q.y + q.z * q.z);
        const double lz = 2.0 * (q.x * q.z - q.w * q.y);
        const double fx = 2.0 * (q.x * q.z + q.w * q.y);
        const double fz = 1.0 - 2.0 * (q.x * q.x + q.y * q.y);
        const double vx = c.velocity.x;
        const double vz = c.velocity.z;
        across.push_back(std::fabs(((vx - prev.first) * lx + (vz - prev.second) * lz) / kFixedDt));
        prev = {vx, vz};
        const double beta = exact::atan2(vx * lx + vz * lz, rmax(vx * fx + vz * fz, 1.0));
        if (c.speedMs() < kRampSlowed * v || std::fabs(beta) > kRampSlideRad)
            break;
    }
    const std::size_t width = std::min(kRampMeanSteps, std::max<std::size_t>(across.size(), 1));
    double best = 0.0;
    if (across.size() >= width) {
        for (std::size_t from = 0; from + width <= across.size(); from += 10) {
            double sum = 0.0;
            for (std::size_t j = from; j < from + width; j++)
                sum += across[j];
            best = rmax(best, sum / static_cast<double>(width));
        }
    }
    return best / kMeasureG;
}

double World::straightG(std::uint32_t code, double v, bool brake) const {
    auto [w, held] = settled(code, v);
    std::array<VehicleInputs, kMaxGridCars> inp{};
    const std::size_t read = brake ? kBrakeSteps : kDriveSteps;
    std::array<double, 4> abs{1.0, 1.0, 1.0, 1.0};
    double tc = 1.0;
    double v0 = 0.0;
    for (std::size_t k = 0; k < kStraightLeadSteps + read; k++) {
        const VehiclePhysics& c = w->slots_[0].vehicle;
        const double speed = c.speedMs();
        if (k == kStraightLeadSteps)
            v0 = speed;
        inp[0] = VehicleInputs{};
        if (brake) {
            inp[0].brake = 1.0;
            inp[0].brakeWheelScale = aiAbsV4(abs, c.wheels, speed, kFixedDt);
        } else {
            const auto [dl, dr] = c.drivenWheels;
            const double spin = speed > 3.0 ? rmax(c.wheels[dl].slipRatio, c.wheels[dr].slipRatio) : 0.0;
            tc = spin > kTcSpin ? rmax(tc - 12.0 * kFixedDt, 0.2) : rmin(tc + 4.0 * kFixedDt, 1.0);
            inp[0].throttle = tc;
        }
        w->step(inp);
    }
    const double t = static_cast<double>(read) * kFixedDt;
    return (w->slots_[0].vehicle.speedMs() - v0) / t / kMeasureG;
}

} // namespace lcd::v4
