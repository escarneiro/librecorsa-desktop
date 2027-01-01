// Physics V4's bare car against upstream's Rust (`lc-sim`, revision 10): `VehiclePhysics` made from each
// car's own data, without the world's calibration, garage or tyres, driven four ways on a made-up road
// (tests/v4_plain_drives_reference.json, from `native/tools/v4-reference drives CARS plain`). Every state the
// Rust keeps goes into a row of numbers, and every ten steps their running hash must be the Rust's, to the
// bit.
//
// LCD_V4_TRACE=FILE (a `trace CARS CAR DRIVE plain` of the tool, every step's row) with LCD_V4_CAR, the car
// names the first number that differs instead.
#include "core/exact_math.hpp"
#include "tests/v4_reference.hpp"
#include "v4/car_config.hpp"
#include "v4/car_state.hpp"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <numbers>
#include <string>

namespace {

using namespace lcd;
using namespace lcd::v4test;

constexpr std::size_t kBody = 67;
constexpr std::size_t kWheel = 154;
constexpr std::uint64_t kSteps = 4000;
constexpr std::uint64_t kHashEvery = 10;
constexpr std::size_t kLayerNone = 65535;

/// The Rust tool's road: flat to z = 150, then rising 2 cm in 100 m with bumps along and across that fade in
/// and out by z = 400; a banking of 8 % beyond, whole from z = 450. 12 m wide, 1 m kerbs, grass past them
class MadeRoad : public Ground {
public:
    bool at(GroundPoint place, double /*from*/, GroundHit& hit) override {
        const double x = place.x;
        const double z = place.z;
        double rise = 0.0;
        double riseDz = 0.0;
        if (z >= 150.0 && z < 400.0) {
            rise = 0.0002 * (z - 150.0);
            riseDz = 0.0002;
        } else if (z >= 400.0) {
            rise = 0.05;
        }
        double bank = 0.0;
        double bankDz = 0.0;
        if (z >= 400.0 && z < 450.0) {
            bank = 0.08 * (z - 400.0) / 50.0;
            bankDz = 0.08 / 50.0;
        } else if (z >= 450.0) {
            bank = 0.08;
        }
        double h = rise + bank * x;
        double dx = bank;
        double dz = riseDz + bankDz * x;
        if (z >= 150.0 && z < 400.0) {
            const double u = (z - 150.0) / 250.0;
            const double fade = 4.0 * u * (1.0 - u);
            const double fadeDz = 4.0 * (1.0 - 2.0 * u) / 250.0;
            const double s = exact::sin(0.9 * z);
            const double c = exact::cos(0.9 * z);
            const double sx = exact::sin(1.7 * x);
            const double cx = exact::cos(1.7 * x);
            const double bumps = 0.025 * s + 0.008 * sx * c;
            h += fade * bumps;
            dx += fade * 0.008 * 1.7 * cx * c;
            dz += fadeDz * bumps + fade * (0.025 * 0.9 * c - 0.008 * 0.9 * sx * s);
        }
        const double length = std::sqrt(dx * dx + 1.0 + dz * dz);
        const double side = std::abs(x);
        const Surface kind = side <= 6.0 ? Surface::Road : side <= 7.0 ? Surface::Kerb : Surface::Grass;
        hit.height = h;
        hit.normal = {-dx / length, 1.0 / length, -dz / length};
        hit.surface = kind;
        hit.traits = kUsualSurfaces[kind];
        hit.grip = hit.traits.grip;
        hit.layer = kLayerNone;
        return true;
    }
};

struct Drive {
    const char* name;
    std::function<v4::VehicleInputs(double)> hands;
};

v4::VehicleInputs hands(double throttle, double brake, double steer) {
    v4::VehicleInputs i;
    i.throttle = throttle;
    i.brake = brake;
    i.steer = steer;
    return i;
}

const std::array<Drive, 4>& drives() {
    static const std::array<Drive, 4> all{{
        {"standing start",
         [](double t) { return hands(t < 5.0 ? 1.0 : 0.0, t >= 5.0 && t < 7.0 ? 0.9 : 0.0, 0.0); }},
        {"slalom",
         [](double t) {
             return hands(0.5, 0.0, 0.15 * exact::sin(std::numbers::pi * t) * std::min(t / 2.0, 1.0));
         }},
        {"bumps and kerbs",
         [](double t) {
             const double steer = t >= 1.0 && t < 2.5 ? 0.03 : t >= 3.5 && t < 5.0 ? -0.05 : 0.0;
             return hands(0.7, 0.0, steer);
         }},
        {"wet corner",
         [](double t) {
             const double throttle = t < 3.0 ? 0.8 : t < 5.0 ? 0.0 : 0.4;
             return hands(throttle, t >= 4.0 && t < 5.0 ? 0.5 : 0.0, 0.12 * std::min(t / 1.5, 1.0));
         }},
    }};
    return all;
}

void add(std::vector<double>& o, const v4::Vec3& v) {
    o.insert(o.end(), {v.x, v.y, v.z});
}
template <std::size_t N> void add(std::vector<double>& o, const std::array<double, N>& a) {
    o.insert(o.end(), a.begin(), a.end());
}
double b(bool x) {
    return x ? 1.0 : 0.0;
}

/// The whole state, in the order of the Rust tool's `row`
std::vector<double> rowOf(v4::VehiclePhysics& v, double pullMean) {
    std::array<double, 3> hit{};
    v.drainEvents([&](const v4::VehicleEvent& e) {
        if (e.kind == v4::VehicleEvent::Kind::WallImpact && e.speedMs > hit[0]) {
            hit = {e.speedMs, e.localX, e.localZ};
        }
    });
    std::vector<double> o;
    o.reserve(kBody + 4 * kWheel);
    add(o, v.position);
    o.insert(o.end(), {v.quaternion.x, v.quaternion.y, v.quaternion.z, v.quaternion.w});
    add(o, v.velocity);
    add(o, v.angularVelocity);
    o.insert(o.end(), {v.chassisTwistRad, v.chassisTwistVelRadS});
    o.insert(o.end(), {static_cast<double>(v.gear), v.engineOmega, v.icePlate, v.turboBoost});
    for (std::size_t i = 0; i < 4; ++i) {
        o.push_back(i < v.extraTurboBoosts.size() ? v.extraTurboBoosts[i] : 0.0);
    }
    o.insert(o.end(),
             {v.clutchEngagement, v.clutchSlipNorm, v.lsdLockTorque, v.shaftTwistMeanRad,
              v.shaftTwistHalfDiffRad, v.dynamicBrakeBias, v.iceMechanicalPowerW, v.driveshaftPowerW});
    o.insert(o.end(), {v.shiftTimer, v.limiterTimer, v.sinceUpshiftS, v.sinceDownshiftS,
                       static_cast<double>(v.pendingShift)});
    o.push_back(b(v.stall.stalled()));
    o.insert(o.end(), {v.rideFront, v.rideRear, v.aeroDownN, v.aeroFrontN, v.aeroDragN, v.aeroYawDeg});
    o.insert(o.end(), {v.telemetry.ffbTorqueNorm, pullMean});
    o.push_back(b(v.wallContactNow));
    o.push_back(v.wallContactPeakMs);
    o.push_back(b(v.wallContactStep));
    o.push_back(v.wallImpactStep);
    add(o, hit);
    o.insert(o.end(), {v.telemetry.lonG, v.telemetry.latG});
    add(o, v.force);
    add(o, v.torque);
    add(o, v.bodySpecificForce);
    o.insert(o.end(), {v.fuelKg, v.totalMassKg, v.maxSteerRad, v.airDensity});
    REQUIRE(o.size() == kBody);
    for (const v4::WheelState& w : v.wheels) {
        const std::size_t from = o.size();
        add(o, w.hardpoint);
        o.insert(o.end(), {w.staticHubDist, w.springPreload});
        add(o, w.hardpointWorld);
        add(o, w.hardpointVel);
        const GroundHit& g = w.ground;
        const SurfaceTraits& p = g.traits;
        o.insert(o.end(), {g.height, g.normal.x, g.normal.y, g.normal.z, static_cast<double>(g.surface),
                           g.grip, static_cast<double>(g.layer)});
        o.insert(o.end(), {p.grip, p.wetGrip, p.drag, p.bumpHeight, p.bumpLength, p.bumpRise, p.rumble});
        o.push_back(b(p.onTrack));
        o.push_back(p.highest);
        o.push_back(b(w.grounded));
        o.insert(o.end(), {w.contactY, w.hubY, w.hubVy, w.compression, w.compressionVel, w.suspensionForce,
                           w.bumpStopTravel});
        o.insert(o.end(),
                 {w.deflection, w.loadedRadius, w.rollingRadius, w.patchHalfLengthM, w.verticalRate, w.fz});
        const v4::KerbHitState& k = w.kerbHit;
        o.insert(o.end(), {k.loadFastN, k.loadMeanN, k.hitN, k.hitPowN2, k.hitRateHz, k.sinceHitS});
        o.push_back(b(k.armed));
        o.insert(o.end(), {k.sinceFeltS, k.feltRun});
        o.push_back(b(k.feltArmed));
        o.insert(o.end(), {w.fx, w.fy, w.mz, w.mzRack, w.mzTwist, w.mzTwistRack, w.twistRad, w.twistSteerRad,
                           w.mx, w.gyroSteerNm});
        o.insert(o.end(),
                 {w.omega, w.rotationRad, w.steerRad, w.toeRad, w.complianceRad, w.camberComplianceRad,
                  w.rearToeComplianceRad, w.casterTrailM, w.scrubRadiusM, w.camberLeftRad});
        o.insert(o.end(), {w.slipRatio, w.tanSlipAngle, w.slipAngleRad, w.slipOfPeak, w.peakSlipAngleRad,
                           w.peakBrakeSlipRatio, w.peakDriveSlipRatio, w.circleFraction});
        o.insert(o.end(), {w.corneringStiffness, w.muY, w.muX, w.gripState, w.thermalGrip, w.conditionGrip,
                           w.vx, w.vy, w.slipVelX});
        add(o, w.bandLoadShares);
        add(o, w.bandTempsC);
        add(o, w.bandFlashC);
        add(o, w.bandCoreTempsC);
        add(o, w.bandCarcassTempsC);
        o.insert(o.end(), {w.surfaceTempC, w.flashTempC, w.coreTempC, w.rimTempC, w.gasTempC});
        add(o, w.bandWear);
        o.push_back(w.wear);
        for (const float x : w.circumferentialWear) {
            o.push_back(static_cast<double>(x));
        }
        o.insert(o.end(), {w.flatSpotSeverity, w.grainLevel, w.blisterLevel, w.dirtyLevel});
        add(o, w.bandHeatHistoryKs);
        add(o, w.bandWearGrip);
        add(o, w.bandHeatGrip);
        o.insert(o.end(), {w.flatSpotRadiusDropM, w.coldPressurePsi, w.pressurePsi});
        const v4::BrakeDiscState& d = w.brakeDisc;
        o.insert(o.end(), {d.surfaceTempC, d.coreTempC, d.padGlazingFactor, d.muFactor, d.discThicknessMm,
                           d.initialThicknessMm});
        o.insert(o.end(), {w.brakePressure, w.brakeFrictionTorqueNm, w.brakeTorqueNm, w.driveTorqueNm});
        REQUIRE(o.size() - from == kWheel);
    }
    return o;
}

/// FNV-1a over the numbers' bits, the lowest byte first; NaNs as the canonical one
std::uint64_t fold(std::uint64_t hash, const std::vector<double>& numbers) {
    for (const double x : numbers) {
        const std::uint64_t bitsOf =
            std::isnan(x) ? 0x7ff8'0000'0000'0000ULL : std::bit_cast<std::uint64_t>(x);
        for (int k = 0; k < 8; ++k) {
            hash ^= (bitsOf >> (8 * k)) & 0xffU;
            hash *= 0x0000'0100'0000'01b3ULL;
        }
    }
    return hash;
}

std::string full(double x) {
    char s[32];
    std::snprintf(s, sizeof s, "%.17g", x);
    return s;
}

std::string hex(std::uint64_t h) {
    char s[17];
    std::snprintf(s, sizeof s, "%016llx", static_cast<unsigned long long>(h));
    return s;
}

/// Where a row first differs from the Rust's, as "body 12" or "wheel 2, 40"
std::string placeOf(std::size_t at) {
    if (at < kBody) {
        return "body " + std::to_string(at);
    }
    return "wheel " + std::to_string((at - kBody) / kWheel) + ", " + std::to_string((at - kBody) % kWheel);
}

v4::VehiclePhysicsOptions optionsOf(const Json& config) {
    v4::VehiclePhysicsOptions o;
    o.config = v4::readCarConfig(config);
    return o;
}

struct DriveRun {
    v4::VehiclePhysics car;
    MadeRoad road;
    const Drive& drive;

    DriveRun(const Json& config, const Json& reference, const Drive& d) : car(optionsOf(config)), drive(d) {
        car.autoShift = true;
        car.autoClutch = true;
        car.ambientC = 20.0;
        car.trackTempC = 30.0;
        car.baseTrackTempC = 30.0;
        const double wet = reference["wet"].get<double>();
        car.wetness = wet;
        car.waterMm = wet;
        car.wheelWaterMm = {wet, wet, wet, wet};
        car.reset(reference["x"].get<double>(), reference["z"].get<double>(),
                  reference["heading"].get<double>(), reference["speed"].get<double>(), false, road, nullptr);
    }
    std::vector<double> row() { return rowOf(car, car.takeFfbAverage()); }
    std::vector<double> step(std::uint64_t n) {
        const double t = static_cast<double>(n - 1) * 0.002;
        car.step(0.002, drive.hands(t), v4::VehicleEnv::onGround(road));
        const double pull = car.takeFfbAverage();
        car.ffbSubframeLen = 0;
        return rowOf(car, pull);
    }
};

const Drive& driveNamed(const std::string& name) {
    for (const Drive& d : drives()) {
        if (name == d.name) {
            return d;
        }
    }
    FAIL("no drive of that name: " << name);
    return drives()[0];
}

} // namespace

TEST_CASE("physics V4: the bare car drives as the Rust's, to the last bit") {
    const Json cars = readReference("v4_cars_reference.json");
    const Json reference = readReference("v4_plain_drives_reference.json");
    REQUIRE(reference["plain"].get<bool>());
    REQUIRE(reference["body"].get<std::size_t>() == kBody);
    REQUIRE(reference["wheel"].get<std::size_t>() == kWheel);
    std::size_t n = 0;
    for (const Json& entry : reference["drives"]) {
        const std::string car = entry["car"].get<std::string>();
        const Json& d = entry["drive"];
        const std::string name = d["name"].get<std::string>();
        CAPTURE(car);
        CAPTURE(name);
        DriveRun run(cars["cars"][car]["config"], d, driveNamed(name));
        std::vector<double> now = run.row();
        std::uint64_t hash = fold(0xcbf2'9ce4'8422'2325ULL, now);
        std::size_t at = 0;
        const Json& rows = d["rows"];
        std::size_t nextRow = 0;
        bool same = true;
        const auto checkRow = [&](std::uint64_t step) {
            if (nextRow < rows.size() && rows[nextRow]["step"].get<std::uint64_t>() == step) {
                if (same && !sameList(nums(rows[nextRow]["row"]), now, at)) {
                    same = false;
                    FAIL_CHECK("step " << step << ", " << placeOf(at) << ": Rust "
                                       << full(num(rows[nextRow]["row"][at])) << ", here "
                                       << full(at < now.size() ? now[at] : 0.0));
                }
                ++nextRow;
            }
        };
        checkRow(0);
        for (std::uint64_t step = 1; step <= kSteps && same; ++step) {
            now = run.step(step);
            hash = fold(hash, now);
            checkRow(step);
            if (same && step % kHashEvery == 0 &&
                d["hashes"][step / kHashEvery - 1].get<std::string>() != hex(hash)) {
                same = false;
                FAIL_CHECK("the hash differs at step " << step);
            }
        }
        ++n;
    }
    CHECK(n == 32);
}

TEST_CASE("physics V4: trace of one bare drive against the Rust's" *
          doctest::skip(!std::getenv("LCD_V4_TRACE"))) {
    std::ifstream in(std::getenv("LCD_V4_TRACE"));
    REQUIRE(in);
    const Json trace = Json::parse(in);
    const Json cars = readReference("v4_cars_reference.json");
    const char* car = std::getenv("LCD_V4_CAR");
    REQUIRE(car != nullptr);
    DriveRun run(cars["cars"][car]["config"], trace, driveNamed(trace["name"].get<std::string>()));
    std::vector<double> now = run.row();
    for (const Json& r : trace["rows"]) {
        const std::uint64_t step = r["step"].get<std::uint64_t>();
        if (step > 0) {
            now = run.step(step);
        }
        std::size_t at = 0;
        if (!sameList(nums(r["row"]), now, at)) {
            FAIL("step " << step << ", " << placeOf(at) << ": Rust " << full(num(r["row"][at])) << ", here "
                         << full(at < now.size() ? now[at] : 0.0));
        }
    }
}
