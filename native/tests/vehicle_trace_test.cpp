#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/track_ground.hpp"
#include "sim/vehicle.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Drives the car with the inputs that the web version was recorded with, and compares all that the two have
// in common after each step. The recordings aren't in git: `tools/trace-recorder` makes them.

namespace {

using lcd::Vehicle;
using lcd::VehicleState;
using lcd::VehicleWheel;

const std::filesystem::path kRepository = LCD_REPOSITORY;

/// A recording, read a row at a time. The layout is in tools/trace-recorder/README.md.
class Trace {
public:
    explicit Trace(const std::filesystem::path& path) : file_(path, std::ios::binary) {
        std::array<char, 8> magic{};
        std::uint32_t size = 0;
        file_.read(magic.data(), magic.size());
        file_.read(reinterpret_cast<char*>(&size), sizeof size);
        REQUIRE(std::string_view(magic.data(), magic.size()) == "LCTRACE1");
        std::string text(size, ' ');
        file_.read(text.data(), size);
        const nlohmann::json header = nlohmann::json::parse(text);
        rows = header.at("rows").get<std::size_t>();
        strings = header.at("strings").get<std::vector<std::string>>();
        for (const char* list : {"columns", "constants"})
            for (const nlohmann::json& column : header.at(list))
                names.push_back(column.at("name").get<std::string>());
        varying_ = header.at("columns").size();
        row.resize(names.size());
        read(varying_, row.size() - varying_);
    }
    void next() { read(0, varying_); }
    /// Where a field is in `row`, in which NaN is for what is absent
    std::size_t at(const std::string& name) const {
        const auto found = std::ranges::find(names, name);
        REQUIRE_MESSAGE(found != names.end(), name);
        return static_cast<std::size_t>(found - names.begin());
    }
    bool varies(std::size_t field) const { return field < varying_; }

    std::size_t rows = 0;
    std::vector<std::string> strings;
    std::vector<std::string> names;
    std::vector<double> row;

private:
    void read(std::size_t from, std::size_t count) {
        file_.read(reinterpret_cast<char*>(row.data() + from),
                   static_cast<std::streamsize>(count * sizeof(double)));
        REQUIRE(file_);
    }
    std::ifstream file_;
    std::size_t varying_ = 0;
};

using Read = std::function<double(const Vehicle&)>;
using Fields = std::map<std::string, Read, std::less<>>;

constexpr std::array<const char*, 7> kSurfaceNames{"road",    "kerb",  "sausage", "runoff",
                                                   "pitlane", "grass", "gravel"};

void addWheel(Fields& fields, std::size_t index, const std::string& name) {
    const auto add = [&](const std::string& field, auto read) {
        fields["wheel." + name + "." + field] = [=](const Vehicle& v) {
            return static_cast<double>(read(v.state().wheels[index]));
        };
    };
    const auto vector = [&](const std::string& field, auto read) {
        add(field + ".x", [=](const VehicleWheel& w) { return read(w).x; });
        add(field + ".y", [=](const VehicleWheel& w) { return read(w).y; });
        add(field + ".z", [=](const VehicleWheel& w) { return read(w).z; });
    };
    const auto strips = [&](const std::string& field, auto read) {
        for (std::size_t i = 0; i < 3; i++)
            add(field + "[" + std::to_string(i) + "]", [=](const VehicleWheel& w) { return read(w)[i]; });
    };
    using W = const VehicleWheel&;
    add("isFront", [](W w) { return w.front; });
    add("isLeft", [](W w) { return w.left; });
    vector("hardpoint", [](W w) { return w.mount; });
    vector("hardpointWorld", [](W w) { return w.mountPlace; });
    vector("hardpointVel", [](W w) { return w.mountSpeed; });
    add("ground.height", [](W w) { return w.ground.height; });
    add("ground.nx", [](W w) { return w.ground.normal.x; });
    add("ground.ny", [](W w) { return w.ground.normal.y; });
    add("ground.nz", [](W w) { return w.ground.normal.z; });
    add("ground.grip", [](W w) { return w.ground.grip; });
    add("grounded", [](W w) { return w.grounded; });
    add("contactY", [](W w) { return w.contactHeight; });
    add("hubY", [](W w) { return w.hubHeight; });
    add("hubVy", [](W w) { return w.hubSpeed; });
    add("staticHubDist", [](W w) { return w.restLength; });
    add("springPreload", [](W w) { return w.preload; });
    add("compression", [](W w) { return w.travel; });
    add("compressionVel", [](W w) { return w.travelSpeed; });
    add("suspensionForce", [](W w) { return w.springForce; });
    add("bumpStopTravel", [](W w) { return w.stopGap; });
    add("deflection", [](W w) { return w.deflection; });
    add("loadedRadius", [](W w) { return w.loadedRadius; });
    add("rollingRadius", [](W w) { return w.rollingRadius; });
    add("patchHalfLengthM", [](W w) { return w.patchHalfLength; });
    add("verticalRate", [](W w) { return w.tyreRate; });
    add("fz", [](W w) { return w.load; });
    add("kerbHit.loadFastN", [](W w) { return w.kerb.load; });
    add("kerbHit.loadMeanN", [](W w) { return w.kerb.mean; });
    add("kerbHit.hitN", [](W w) { return w.kerb.hit; });
    add("kerbHit.hitPowN2", [](W w) { return w.kerb.power; });
    add("kerbHit.hitRateHz", [](W w) { return w.kerb.rate; });
    add("kerbHit.sinceHitS", [](W w) { return w.kerb.sinceHit; });
    add("kerbHit.armed", [](W w) { return w.kerb.armed; });
    add("kerbHit.sinceFeltS", [](W w) { return w.kerb.sinceFelt; });
    add("kerbHit.feltRun", [](W w) { return w.kerb.feltInRow; });
    add("kerbHit.feltArmed", [](W w) { return w.kerb.feltArmed; });
    add("fx", [](W w) { return w.forceAlong; });
    add("fy", [](W w) { return w.forceSideways; });
    add("mz", [](W w) { return w.aligning; });
    add("mzRack", [](W w) { return w.aligningAtRack; });
    add("mzTwist", [](W w) { return w.twisting; });
    add("gyroSteerNm", [](W w) { return w.gyro; });
    add("twistRad", [](W w) { return w.twist; });
    add("twistSteerRad", [](W w) { return w.ownSteer; });
    add("mx", [](W w) { return w.tipping; });
    add("omega", [](W w) { return w.spin; });
    add("rotationRad", [](W w) { return w.rotation; });
    add("steerRad", [](W w) { return w.steer; });
    add("toeRad", [](W w) { return w.toe; });
    add("complianceRad", [](W w) { return w.steeringFlex; });
    add("camberComplianceRad", [](W w) { return w.flex.camber; });
    add("rearToeComplianceRad", [](W w) { return w.flex.steer; });
    add("casterTrailM", [](W w) { return w.trail; });
    add("scrubRadiusM", [](W w) { return w.scrub; });
    add("slipRatio", [](W w) { return w.slipRatio; });
    add("tanSlipAngle", [](W w) { return w.sideSlip; });
    add("slipAngleRad", [](W w) { return w.slipAngle; });
    add("peakSlipAngleRad", [](W w) { return w.peakSlipAngle; });
    add("peakBrakeSlipRatio", [](W w) { return w.peakBraking; });
    add("peakDriveSlipRatio", [](W w) { return w.peakDriving; });
    add("gripState", [](W w) { return w.grip; });
    add("corneringStiffness", [](W w) { return w.corneringStiffness; });
    add("combinedSlip", [](W w) { return w.slip; });
    add("circleFraction", [](W w) { return w.gripUsed; });
    add("camberLeftRad", [](W w) { return w.camber; });
    add("muY", [](W w) { return w.frictionY; });
    add("muX", [](W w) { return w.frictionX; });
    add("thermalGrip", [](W w) { return w.heatGrip; });
    add("conditionGrip", [](W w) { return w.conditionGrip; });
    add("vx", [](W w) { return w.speedAlong; });
    add("vy", [](W w) { return w.speedSideways; });
    add("slipVelX", [](W w) { return w.sliding; });
    add("surfaceTempC", [](W w) { return w.heat.meanSurface; });
    add("flashTempC", [](W w) { return w.heat.meanFlash; });
    add("coreTempC", [](W w) { return w.heat.core; });
    strips("bandTempsC", [](W w) { return w.heat.surface; });
    strips("bandFlashC", [](W w) { return w.heat.flash; });
    strips("bandCarcassTempsC", [](W w) { return w.heat.bulk; });
    strips("bandCoreTempsC", [](W w) { return w.heat.carcass; });
    strips("bandLoadShares", [](W w) { return w.stripLoads; });
    add("rimTempC", [](W w) { return w.heat.rim; });
    add("gasTempC", [](W w) { return w.heat.gas; });
    add("wear", [](W w) { return w.wear.mean; });
    strips("bandWear", [](W w) { return w.wear.strips; });
    strips("bandWearGrip", [](W w) { return w.wear.wornGrip; });
    strips("bandHeatHistoryKs", [](W w) { return w.wear.overheated; });
    strips("bandHeatGrip", [](W w) { return w.wear.overheatedGrip; });
    add("flatSpotSeverity", [](W w) { return w.wear.flatSpot; });
    add("flatSpotRadiusDropM", [](W w) { return w.radiusLoss; });
    add("grainLevel", [](W w) { return w.wear.graining; });
    add("blisterLevel", [](W w) { return w.wear.blistering; });
    add("dirtyLevel", [](W w) { return w.wear.dirt; });
    add("brakeDisc.surfaceTempC", [](W w) { return w.disc.surface; });
    add("brakeDisc.coreTempC", [](W w) { return w.disc.core; });
    add("brakeDisc.padGlazingFactor", [](W w) { return w.disc.glazing; });
    add("brakeDisc.muFactor", [](W w) { return w.disc.grip; });
    add("brakeDisc.discThicknessMm", [](W w) { return w.disc.thickness; });
    add("brakeDisc.initialThicknessMm", [](W w) { return w.disc.newThickness; });
    add("coldPressurePsi", [](W w) { return w.coldPressure; });
    add("pressurePsi", [](W w) { return w.pressure; });
    add("brakePressure", [](W w) { return w.brakeLine; });
    add("brakeFrictionTorqueNm", [](W w) { return w.discTorque; });
    add("brakeTorqueNm", [](W w) { return w.brakeTorque; });
    add("driveTorqueNm", [](W w) { return w.driveTorque; });
}

/// The web version's names for what the vehicle has
const Fields& fields() {
    static const Fields all = [] {
        Fields out;
        const auto add = [&](const std::string& field, auto read) {
            out[field] = [=](const Vehicle& v) { return static_cast<double>(read(v.state())); };
        };
        const auto vector = [&](const std::string& field, auto read) {
            add(field + ".x", [=](const VehicleState& s) { return read(s).x; });
            add(field + ".y", [=](const VehicleState& s) { return read(s).y; });
            add(field + ".z", [=](const VehicleState& s) { return read(s).z; });
        };
        using S = const VehicleState&;
        vector("vehicle.position", [](S s) { return s.position; });
        vector("vehicle.velocity", [](S s) { return s.velocity; });
        vector("vehicle.angularVelocity", [](S s) { return s.turning; });
        vector("vehicle.quaternion", [](S s) { return s.orientation; });
        add("vehicle.quaternion.w", [](S s) { return s.orientation.w; });
        vector("vehicle.force", [](S s) { return s.force; });
        vector("vehicle.torque", [](S s) { return s.torque; });
        vector("vehicle.bodySpecificForce", [](S s) { return s.push; });
        add("vehicle.chassisTwistRad", [](S s) { return s.bodyTwist; });
        add("vehicle.chassisTwistVelRadS", [](S s) { return s.bodyTwistSpeed; });
        add("vehicle.aeroFrontN", [](S s) { return s.air.frontDownforce; });
        add("vehicle.aeroDownN", [](S s) { return s.air.downforce; });
        add("vehicle.aeroDragN", [](S s) { return s.air.drag; });
        add("vehicle.aeroYawDeg", [](S s) { return s.air.yaw; });
        add("vehicle.rideFront", [](S s) { return s.air.frontHeight; });
        add("vehicle.rideRear", [](S s) { return s.air.rearHeight; });
        add("vehicle.gear", [](S s) { return s.drive.gear; });
        add("vehicle.engineOmega", [](S s) { return s.drive.engineSpeed; });
        add("vehicle.icePlate", [](S s) { return s.drive.plate; });
        add("vehicle.clutchEngagement", [](S s) { return s.drive.clutch; });
        add("vehicle.clutchSlipNorm", [](S s) { return s.drive.clutchSlip; });
        add("vehicle.lsdLockTorque", [](S s) { return s.drive.locking; });
        add("vehicle.shaftTwistMeanRad", [](S s) { return s.drive.shaftTwist; });
        add("vehicle.shaftTwistHalfDiffRad", [](S s) { return s.drive.shaftTwistDifference; });
        add("vehicle.dynamicBrakeBias", [](S s) { return s.drive.brakeShare; });
        add("vehicle.iceMechanicalPowerW", [](S s) { return s.drive.enginePower; });
        add("vehicle.driveshaftPowerW", [](S s) { return s.drive.shaftPower; });
        add("vehicle.shiftTimer", [](S s) { return s.drive.shifting; });
        add("vehicle.limiterTimer", [](S s) { return s.drive.limiting; });
        add("vehicle.sinceUpshiftS", [](S s) { return s.drive.sinceUp; });
        add("vehicle.sinceDownshiftS", [](S s) { return s.drive.sinceDown; });
        add("telemetry.lonG", [](S s) { return s.longitudinalG; });
        add("telemetry.latG", [](S s) { return s.lateralG; });
        add("telemetry.ffbTorqueNorm", [](S s) { return s.steering.now; });
        out["vehicle.totalMassKg"] = [](const Vehicle& v) { return v.mass(); };
        out["vehicle.fuelKg"] = [](const Vehicle& v) { return v.fuel(); };
        out["vehicle.airDensity"] = [](const Vehicle& v) { return v.surroundings.airDensity; };
        out["vehicle.ambientC"] = [](const Vehicle& v) { return v.surroundings.air; };
        out["vehicle.trackTempC"] = [](const Vehicle& v) { return v.surroundings.road; };
        constexpr std::array<const char*, 4> names{"LF", "RF", "LR", "RR"};
        for (std::size_t i = 0; i < names.size(); i++)
            addWheel(out, i, names[i]);
        return out;
    }();
    return all;
}

/// What varies in a recording and isn't compared, with why not
bool isLeftOut(std::string_view name) {
    constexpr auto kCopies = std::to_array<std::string_view>(
        {// Copies of fields that are compared
         "vehicle.modelPosition.", "vehicle.prevVelocity.", "vehicle.wallPrev", "vehicle.lastCmdSteerRad",
         "vehicle.cmdSteerRateRadS", "vehicle.lastIceDriveNm", "vehicle.lastMotorDriveNm",
         "vehicle.iceArbPlate", "telemetry.clutch", "telemetry.downforceN", "telemetry.dragN",
         "telemetry.aeroHeight", "telemetry.AERO_BALANCE", "telemetry.LSD_LOCKING_TORQUE",
         // Sums over the parts of a step, and since the steering was last read
         "vehicle.stepIcePowerSumW", "vehicle.stepShaftPowerSumW", "vehicle.stepPowerSamples", "vehicle.ffbS",
         // A clock and caches for the computer drivers' cars
         "vehicle.aiStepTick", "vehicle.rearKinKey",
         // For parts that aren't ported: the driver's display, hybrid drive and moving wings
         "vehicle.diffActivePhase", "vehicle.lastStepTimeS", "vehicle.trackProgress", "vehicle.lapFromLine",
         "vehicle.flapsLowGrip", "vehicle.pitEvPrevKmh",
         // What the recorder and the whole car add
         "input.", "sim."});
    return std::ranges::any_of(kCopies, [&](std::string_view start) { return name.starts_with(start); }) ||
           // Where the ground was last looked up, which is always now
           name.find(".groundRef") != std::string_view::npos;
}

bool agree(double ours, double theirs) {
    return ours == theirs || (std::isnan(ours) && std::isnan(theirs));
}

struct Comparison {
    std::size_t index;
    const std::string* name;
    const Read* read;
    bool differs = false;
};

/// Steps `vehicle` along the recording, from its first row
void follow(Trace& trace, Vehicle& vehicle, const std::function<void(Trace&, Vehicle&)>& atStart = {}) {
    std::vector<Comparison> compared;
    std::array<std::size_t, 4> surfaces{};
    for (std::size_t i = 0; i < trace.names.size(); i++) {
        const std::string& name = trace.names[i];
        if (const auto found = fields().find(name); found != fields().end())
            compared.push_back({i, &found->first, &found->second});
        else if (name.ends_with(".ground.surface"))
            surfaces[name.substr(6, 2) == "LF"   ? 0
                     : name.substr(6, 2) == "RF" ? 1
                     : name.substr(6, 2) == "LR" ? 2
                                                 : 3] = i;
        else if (trace.varies(i))
            CHECK_MESSAGE(isLeftOut(name), name, " varies and isn't compared");
    }
    REQUIRE(compared.size() > 450);

    std::map<std::string, std::size_t> inputs;
    for (const std::string name :
         {"throttle", "brake", "steer", "ignitionCut", "clutch", "handbrake", "brakeWheelScale[0]",
          "brakeWheelScale[1]", "brakeWheelScale[2]", "brakeWheelScale[3]"})
        inputs[name] = trace.at("input." + name);
    const auto input = [&](const std::string& name, double usual) {
        const double value = trace.row[inputs.at(name)];
        return std::isnan(value) ? usual : value;
    };

    std::size_t different = 0;
    for (std::size_t r = 0; r < trace.rows; r++) {
        trace.next();
        if (r == 0) {
            if (atStart)
                atStart(trace, vehicle);
        } else {
            vehicle.step({.throttle = input("throttle", 0.0),
                          .brake = input("brake", 0.0),
                          .clutch = input("clutch", 0.0),
                          .handbrake = input("handbrake", 0.0),
                          .steer = input("steer", 0.0),
                          .ignition = input("ignitionCut", 1.0),
                          .brakes = {input("brakeWheelScale[0]", 1.0), input("brakeWheelScale[1]", 1.0),
                                     input("brakeWheelScale[2]", 1.0), input("brakeWheelScale[3]", 1.0)}});
        }
        for (Comparison& one : compared) {
            if (one.differs)
                continue;
            const double ours = (*one.read)(vehicle);
            const double theirs = trace.row[one.index];
            if (agree(ours, theirs))
                continue;
            one.differs = true;
            different++;
            if (different <= 25)
                FAIL_CHECK("row " << r << ", " << *one.name << ": " << doctest::toString(ours) << ", not "
                                  << doctest::toString(theirs) << ", off by " << ours - theirs);
        }
        for (std::size_t w = 0; w < surfaces.size(); w++) {
            const std::string& theirs = trace.strings[static_cast<std::size_t>(trace.row[surfaces[w]])];
            const auto ours = static_cast<std::size_t>(vehicle.state().wheels[w].ground.surface);
            REQUIRE_MESSAGE(theirs == kSurfaceNames[ours], "row ", r);
        }
    }
    CHECK(different == 0);
    CHECK(vehicle.isSane());
}

std::filesystem::path recording(const std::string& name) {
    return kRepository / "native/traces" / (name + ".lctrace");
}
/// False, with a message, when it hasn't been made
bool isThere(const std::string& name) {
    const bool there = std::filesystem::exists(recording(name));
    if (!there)
        MESSAGE("not checked: there is no " << recording(name).string());
    return there;
}

lcd::CarData bonneville() {
    const std::optional<lcd::CarData> car = lcd::carOfModel(
        kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    REQUIRE(car);
    return *car;
}

/// On level ground in sea-level air, as the recorder's bare vehicle
void followOnFlat(const std::string& name, double kmh,
                  const std::function<void(Trace&, Vehicle&)>& atStart = {}) {
    if (!isThere(name))
        return;
    Trace trace(recording(name));
    lcd::FlatGround ground;
    Vehicle vehicle(bonneville(), ground, 0);
    vehicle.surroundings.airDensity = 1.225;
    vehicle.place({0.0, 0.0}, 0.0, kmh / 3.6);
    follow(trace, vehicle, atStart);
}

} // namespace

TEST_CASE("a car let go over the ground settles as in the web version") {
    followOnFlat("drop", 0.0, [](Trace&, Vehicle& v) { v.state().position.y += 0.05; });
}

TEST_CASE("a car drives off, brakes and corners as in the web version") {
    SUBCASE("from a standstill, with all its gears") {
        followOnFlat("launch", 0.0);
    }
    SUBCASE("to a halt") {
        followOnFlat("braking", 120.0);
    }
    SUBCASE("round a bend") {
        followOnFlat("corner", 70.0);
    }
}
