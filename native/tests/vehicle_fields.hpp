#pragma once

#include "sim/vehicle.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// The vehicle's values under the web version's names, and its recordings

using lcd::Vehicle;
using lcd::VehicleState;
using lcd::VehicleWheel;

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

inline constexpr std::array<const char*, 7> kSurfaceNames{"road",    "kerb",  "sausage", "runoff",
                                                          "pitlane", "grass", "gravel"};

inline void addWheel(Fields& fields, std::size_t index, const std::string& name) {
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
    add("mzTwistRack", [](W w) { return w.twistingAtRack; });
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
inline const Fields& fields() {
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
        add("vehicle.turboBoost", [](S s) { return s.drive.boost; });
        // The web's gauge moves with the first step
        out["vehicle.turboBoostBar"] = [](const Vehicle& v) {
            return v.placedSinceStep() ? 1.0 : v.boostBar();
        };
        add("vehicle.rideFront", [](S s) { return s.air.frontHeight; });
        add("vehicle.rideRear", [](S s) { return s.air.rearHeight; });
        add("vehicle.gear", [](S s) { return s.drive.gear; });
        add("vehicle.engineOmega", [](S s) { return s.drive.engineSpeed; });
        add("vehicle.icePlate", [](S s) { return s.drive.plate; });
        add("vehicle.clutchEngagement", [](S s) { return s.drive.clutch; });
        add("vehicle.clutchSlipNorm", [](S s) { return s.drive.clutchSlip; });
        add("vehicle.lsdLockTorque", [](S s) { return s.drive.locking; });
        add("vehicle.centreCouplingTorqueNm", [](S s) { return s.drive.coupled; });
        add("vehicle.coupledLockTorqueNm", [](S s) { return s.drive.coupledLocking; });
        add("vehicle.shaftTwistMeanRad", [](S s) { return s.drive.shaftTwist; });
        add("vehicle.shaftTwistHalfDiffRad", [](S s) { return s.drive.shaftTwistDifference; });
        add("vehicle.dynamicBrakeBias", [](S s) { return s.drive.brakeShare; });
        add("vehicle.iceMechanicalPowerW", [](S s) { return s.drive.enginePower; });
        add("vehicle.driveshaftPowerW", [](S s) { return s.drive.shaftPower; });
        add("vehicle.powerCapOmegaStep", [](S s) { return s.drive.gained; });
        add("vehicle.coolantTempC", [](S s) { return s.drive.coolant; });
        add("vehicle.pendingShift", [](S s) { return s.drive.waiting; });
        add("vehicle.wallContactNow", [](S s) { return s.walls.now; });
        add("vehicle.wallContactPeakMs", [](S s) { return s.walls.hardest; });
        add("extra.steeringMean", [](S s) { return s.steering.mean + 0.0; });
        add("extra.battery", [](S s) { return s.drive.battery; });
        add("extra.motorTorque", [](S s) { return s.drive.motorTorque + 0.0; });
        add("extra.lapDriven", [](S s) { return s.drive.lapDriven; });
        add("extra.lapCharged", [](S s) { return s.drive.lapCharged; });
        add("extra.turboMotor", [](S s) { return s.drive.turboMotor + 0.0; });
        add("extra.startsOff", [](S s) { return s.drive.startsOff; });
        add("extra.limited", [](S s) { return s.drive.control.limited; });
        add("extra.fillsAtLine", [](S s) { return s.drive.fillsAtLine; });
        add("extra.flaps", [](S s) { return s.flaps.open; });
        add("extra.flapsOpening", [](S s) { return s.flaps.opening; });
        add("extra.flapsMay", [](S s) { return s.flaps.available; });
        add("extra.flapsKept", [](S s) { return s.flaps.kept.has_value(); });
        add("extra.electric", [](S s) { return s.drive.electric; });
        for (std::size_t k = 0; k < 4; k++)
            add("extra.plankWear[" + std::to_string(k) + "]", [k](S s) { return s.skidWear[k]; });
        add("extra.stalled", [](S s) { return s.drive.stall.stalled; });
        add("extra.ownShift", [](S s) { return s.drive.own.direction; });
        add("extra.ownShiftGear", [](S s) { return s.drive.own.gear; });
        add("extra.ownShiftS", [](S s) { return s.drive.own.left; });
        add("extra.wallContact", [](S s) { return s.walls.inStep; });
        add("extra.wallImpactMs", [](S s) { return s.walls.hardestInStep; });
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
        for (std::size_t i = 0; i < names.size(); i++) {
            addWheel(out, i, names[i]);
            const std::string extra = std::string("extra.") + names[i];
            add(extra + ".kerbFeel", [i](S s) { return lcd::kerbFeel(s.wheels[i].kerb, 4000.0); });
            for (std::size_t k = 0; k < 16; k++)
                add(extra + ".around[" + std::to_string(k) + "]",
                    [i, k](S s) { return s.wheels[i].wear.around[k]; });
        }
        return out;
    }();
    return all;
}

inline bool agree(double ours, double theirs) {
    return ours == theirs || (std::isnan(ours) && std::isnan(theirs));
}
