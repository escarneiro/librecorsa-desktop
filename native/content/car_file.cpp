#include "content/car_file.hpp"

#include "content/car_patch.hpp"
#include "content/full_garage.hpp"
#include "embedded/kAmgGt3.hpp"
#include "embedded/kLc25.hpp"
#include "embedded/kLc26.hpp"
#include "embedded/kLcGt3.hpp"
#include "embedded/kLcLmdh.hpp"
#include "embedded/kScirocco.hpp"
#include "embedded/kSkylineR32.hpp"
#include "embedded/kSkylineR33.hpp"
#include "embedded/kV4Cars.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <numbers>
#include <span>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::ordered_json;

// ---- Reading an object and noticing what wasn't read

/// The values of one object in a car's file. Each has to be read or left out by name before `done`, so that
/// data which the simulation can't follow yet is never passed over in silence.
class Fields {
public:
    Fields(const Json& object, std::string path) : object_(object), path_(std::move(path)) {
        if (!object.is_object())
            throw std::runtime_error(path_ + " isn't an object");
    }

    bool has(const char* name) const { return object_.contains(name); }
    const Json& at(const char* name) {
        const auto found = object_.find(name);
        if (found == object_.end())
            throw std::runtime_error(where(name) + " is missing");
        leaveOut({name});
        return *found;
    }
    void leaveOut(std::initializer_list<const char*> names) {
        seen_.insert(seen_.end(), names.begin(), names.end());
    }
    void done() const {
        for (const auto& [name, value] : object_.items())
            if (std::ranges::find(seen_, name) == seen_.end())
                throw std::runtime_error(path_ + "." + name + ": the desktop version can't do this yet");
    }

    double number(const char* name) { return as<double>(name, at(name).is_number(), "a number"); }
    double number(const char* name, double missing) { return has(name) ? number(name) : missing; }
    std::optional<double> maybeNumber(const char* name) {
        return has(name) ? std::optional(number(name)) : std::nullopt;
    }
    bool flag(const char* name) { return as<bool>(name, at(name).is_boolean(), "true or false"); }
    bool flag(const char* name, bool missing) { return has(name) ? flag(name) : missing; }
    std::string text(const char* name) { return as<std::string>(name, at(name).is_string(), "a text"); }
    template <std::size_t N> std::array<double, N> numbers(const char* name) {
        const Json& list = at(name);
        return as<std::array<double, N>>(name, isNumbers(list) && list.size() == N,
                                         "a short list of numbers");
    }
    std::vector<double> numbers(const char* name) {
        const Json& list = at(name);
        return as<std::vector<double>>(name, isNumbers(list) && !list.empty(), "a list of numbers");
    }
    CurvePoints curve(const char* name) {
        CurvePoints out;
        for (const Json& point : at(name)) {
            if (!isNumbers(point) || point.size() != 2)
                throw std::runtime_error(where(name) + " isn't a list of [x, y] points");
            out.push_back({point[0].get<double>(), point[1].get<double>()});
        }
        if (out.empty())
            throw std::runtime_error(where(name) + " is empty");
        return out;
    }
    std::optional<CurvePoints> maybeCurve(const char* name) {
        return has(name) ? std::optional(curve(name)) : std::nullopt;
    }
    /// One of the words, as what it stands for
    template <typename T>
    T word(const char* name, std::initializer_list<std::pair<const char*, T>> meanings) {
        const std::string given = text(name);
        for (const auto& [word, meaning] : meanings)
            if (given == word)
                return meaning;
        throw std::runtime_error(where(name) + ": \"" + given + "\" isn't known here");
    }
    Fields inside(const char* name) { return {at(name), where(name)}; }

    std::string where(const char* name) const { return path_ + "." + name; }

private:
    static bool isNumbers(const Json& list) {
        return list.is_array() && std::ranges::all_of(list, [](const Json& v) { return v.is_number(); });
    }
    template <typename T> T as(const char* name, bool good, const char* what) {
        if (!good)
            throw std::runtime_error(where(name) + " isn't " + what);
        return object_.at(name).get<T>();
    }

    const Json& object_;
    std::string path_;
    std::vector<std::string> seen_;
};

/// Reads the object if the file has it
template <typename Read>
auto maybe(Fields& from, const char* name, Read read) -> std::optional<decltype(read(from))> {
    if (!from.has(name))
        return std::nullopt;
    Fields object = from.inside(name);
    auto out = read(object);
    object.done();
    return out;
}

/// Reads an object that has to be there
template <typename Read> auto need(Fields& from, const char* name, Read read) {
    Fields object = from.inside(name);
    auto out = read(object);
    object.done();
    return out;
}

// ---- Tyres

TyreSize tyreSize(Fields& from) {
    return {from.number("width"), from.number("radius"), from.number("rimRadius"),
            from.number("verticalRateScale"), from.maybeNumber("radiusGrowthPerRadS")};
}

TyreForceData tyreForce(Fields& from) {
    TyreForceData out;
    if (from.has("curve"))
        out.curve = from.word<TyreCurve>("curve", {{"magic", TyreCurve::Magic}, {"brush", TyreCurve::Brush}});
    out.frictionY = from.number("Dy0");
    out.frictionX = from.number("Dx0");
    out.loadExponentY = from.number("lsExpY");
    out.loadExponentX = from.number("lsExpX");
    out.frictionCurveY = from.maybeCurve("dyCurve");
    out.frictionCurveX = from.maybeCurve("dxCurve");
    out.referenceLoad = from.number("Fz0");
    out.brakingGain = from.number("brakeDxMod", out.brakingGain);
    if (const double angle = from.number("friction_limit_angle", 0.0); angle > 0.0)
        out.peakSlipAngle = angle;
    out.peakSlipRatio = from.number("slip_ratio_limit");
    out.stiffestLoad = from.number("pKy2");
    out.slidingLevel = from.number("falloff_level");
    out.decays = from.flag("use_slip_falloff");
    out.slidingDecay = from.number("falloff_slope");
    out.crossed = from.flag("new_combined");
    out.xShiftByY = from.number("fx_shift_SA");
    out.xLossByY = from.number("fx_scale_SA");
    out.yShiftByX = from.number("fy_shift_SR");
    out.yLossByX = from.number("fy_scale_SR");
    out.fullness = from.number("curveFullness", out.fullness);
    out.peakSlipLoadGain = from.number("peakSlipLoadGain", out.peakSlipLoadGain);
    out.peakSlipLoad = from.maybeNumber("peakSlipLoadRefN");
    out.peakSlipPressureGain = from.number("peakSlipPressureGain", out.peakSlipPressureGain);
    out.combinedExponent = from.number("combinedExponent", out.combinedExponent);
    out.stiffnessRatio = from.maybeNumber("longStiffnessMult");
    out.slidingSpeedLoss = from.number("speedSensitivity", out.slidingSpeedLoss);
    out.relaxationX = from.number("relaxationLengthX");
    out.relaxationY = from.number("relaxationLengthY");
    out.rollingResistance = from.number("rollingResistance");
    out.rollingSpeedGain = from.number("rollingResistanceSpeedSq", out.rollingSpeedGain);
    out.rollingSlipGain = from.number("rollingResistanceSlipGain", out.rollingSlipGain);
    out.rollingMaxSlip = from.maybeNumber("rollingResistanceSlipMax");
    out.verticalDamping = from.number("verticalDamping");
    out.trailShare = from.maybeNumber("trailShare");
    return out;
}

RimData rim(Fields& from) {
    RimData out;
    out.rimHeatCapacity = from.number("rimHeatCapacityJK", out.rimHeatCapacity);
    out.gasHeatCapacity = from.number("gasHeatCapacityJK", out.gasHeatCapacity);
    out.discArea = from.number("rimBrakeOverlapAreaM2", out.discArea);
    out.discEmissivity = from.number("discToRimEmissivity", out.discEmissivity);
    if (from.has("discToRimConvectionWK"))
        out.discToRim = from.numbers<2>("discToRimConvectionWK");
    if (from.has("rimToAmbientConvectionWK"))
        out.rimToAir = from.numbers<2>("rimToAmbientConvectionWK");
    out.rimToGas = from.number("rimToGasConductanceWK", out.rimToGas);
    out.carcassToGas = from.number("carcassToGasConductanceWK", out.carcassToGas);
    out.stretch = from.number("carcassVolumeStretchPerPsi", out.stretch);
    return out;
}

TyreHeatData tyreHeat(Fields& from) {
    TyreHeatData out;
    out.grip = from.curve("thermalPerformanceCurve");
    out.best = from.numbers<2>("optimalTempC");
    out.surfaceCapacity = from.number("surfaceHeatCapacity");
    out.carcassCapacity = from.number("coreHeatCapacity");
    out.surfaceToCarcass = from.number("surfaceToCore");
    out.bulkCapacity = from.maybeNumber("subsurfaceHeatCapacity");
    out.surfaceToBulk = from.maybeNumber("surfaceToSubsurfaceTransfer");
    out.bulkToCarcass = from.maybeNumber("subsurfaceToCoreTransfer");
    out.slidingHeat = from.number("slipHeatShare");
    out.slidingHeatToBulk = from.number("frictionHeatToSubsurface", out.slidingHeatToBulk);
    out.slidingHeatAtPeak = from.flag("slipHeatAtPeak", out.slidingHeatAtPeak);
    out.rollingHeat = from.number("hysteresis");
    out.rollingHeatToBulk = from.number("rollingHeatToSubsurface", out.rollingHeatToBulk);
    out.rollingHeatSurface = from.number("surfaceHysteresis", out.rollingHeatSurface);
    if (const std::vector<double> cooling = from.numbers("surfaceCooling");
        cooling.size() <= out.surfaceCooling.size())
        std::ranges::copy(cooling, out.surfaceCooling.begin());
    else
        throw std::runtime_error(from.where("surfaceCooling") + " has more than 3 numbers");
    out.carcassCooling = from.numbers<2>("coreCooling");
    out.toRoad = from.maybeNumber("roadConductance");
    out.rim = maybe(from, "rimGas", rim).value_or(RimData{});
    out.springPerDegree = from.number("thermalVerticalK");
    out.springTemperature = from.number("thermalVerticalRefC");
    out.camberShift = from.maybeNumber("stripCamberShift");
    if (from.has("pressureHeat")) {
        Fields pressure = from.inside("pressureHeat");
        out.pressureHeat = pressure.number("slipGain");
        out.pressureCrown = pressure.number("crownGain");
        pressure.done();
    }
    out.tread = maybe(from, "tread", [](Fields& tread) {
        return TyreHeatData::Tread{tread.number("grainGain"), tread.number("grainGamma"),
                                   tread.number("blisterGain"), tread.number("blisterGamma"),
                                   tread.flag("wearOffWithSlip", false)};
    });
    out.overheating = from.maybeNumber("dryOverheatSensitivity");
    out.heatHistory = from.number("heatHistoryLoss", out.heatHistory);
    return out;
}

TyrePressureData tyrePressure(Fields& from) {
    TyrePressureData out;
    out.best = from.number("optimalPsi");
    out.set = from.maybeNumber("setPsi");
    out.coldTemperature = from.number("coldRefC");
    out.blanketTemperature = from.maybeNumber("blanketC");
    out.springRate = from.curve("pressureSpringCurve");
    out.rollingGain = from.number("pressureRollingGain", out.rollingGain);
    out.gripLoss = from.number("pressureGripSensitivity");
    out.gripLossPerPsi = from.maybeNumber("pressureGripLossPerPsi");
    return out;
}

TyreCamberData tyreCamber(Fields& from) {
    TyreCamberData out;
    out.thrust = from.number("camberGain");
    out.thrustLinear = from.number("contact_camber_c1");
    out.thrustCubic = from.number("contact_camber_c2");
    out.gripYLinear = from.number("dcamber0");
    out.gripYSquare = from.number("dcamber1");
    out.gripXLinear = from.number("dcamber0_x");
    out.gripXSquare = from.number("dcamber1_x");
    out.gripYCurve = from.maybeCurve("dcamberLut");
    return out;
}

WetTraits wetTraits(Fields& from) {
    WetTraits out;
    out.dryGrip = from.number("dryGrip");
    out.wetGrip = from.number("wetGrip");
    out.clears = from.number("clearMm");
    out.treadDepth = from.number("treadDepthMm", out.treadDepth);
    out.temperatureShift = from.number("tempShiftC");
    out.dryWear = from.number("dryWearScale");
    out.dryHeat = from.number("dryHeatScale");
    out.wetWear = from.number("wetWearScale");
    return out;
}

TyreWearData tyreWear(Fields& from) {
    TyreWearData out;
    out.curve = from.curve("curve");
    out.byLoad = from.flag("loadScaled", out.byLoad);
    out.referenceLoad = from.maybeNumber("loadRefN");
    return out;
}

/// The tyre that goes on one axle: the file has one set of values for both, and what differs at the rear
TyreData tyre(Fields& from, bool rear) {
    const Json* changes = rear && from.has("rearOverride") ? &from.at("rearOverride") : nullptr;
    const auto part = [&](const char* name, auto read) {
        Json values = from.at(name);
        if (changes != nullptr && changes->contains(name))
            for (const auto& [key, value] : changes->at(name).items())
                values[key] = value;
        Fields fields(values, from.where(name));
        auto out = read(fields);
        fields.done();
        return out;
    };
    const TyreSize front = need(from, "front", tyreSize);
    const TyreSize back = need(from, "rear", tyreSize);
    TyreData out;
    out.size = rear ? back : front;
    out.force = part("modelData", tyreForce);
    const bool ownLoad =
        changes != nullptr && changes->contains("modelData") && changes->at("modelData").contains("Fz0");
    if (rear && !ownLoad)
        out.force.referenceLoad = out.force.referenceLoad * (back.width / front.width);
    out.heat = part("thermalData", tyreHeat);
    out.pressure = part("pressureData", tyrePressure);
    out.camber = part("camberData", tyreCamber);
    out.wet = maybe(from, "wetTraits", wetTraits);
    out.wear = maybe(from, "wear", tyreWear);
    out.flatSpotSoftness = from.number("flatSpotSoftness", out.flatSpotSoftness);
    return out;
}

Compound compound(Fields& from) {
    from.leaveOut({"tyre_compound", "rearOverride"});
    return {from.text("name"), from.text("shortName"), tyre(from, false), tyre(from, true)};
}

// ---- Chassis and suspension

ChassisData chassis(Fields& from) {
    ChassisData out;
    out.mass = from.number("totalMassKg");
    out.frontWeight = from.number("frontWeightFraction");
    out.wheelbase = from.number("wheelbase");
    out.gravityHeight = from.number("cgHeight");
    Fields inertia = from.inside("inertia");
    out.pitchInertia = inertia.number("pitch");
    out.rollInertia = inertia.number("roll");
    out.yawInertia = inertia.number("yaw");
    inertia.done();
    out.fuelTank = maybe(from, "fuelTank", [](Fields& tank) {
                       return FuelTank{tank.number("y"), tank.number("z")};
                   }).value_or(FuelTank{});
    if (from.has("bodyPlan"))
        for (const CurvePoint& point : from.curve("bodyPlan"))
            out.plan.push_back({point.x, point.y});
    out.twist = maybe(from, "chassisTorsion", [](Fields& twist) {
        BodyTwist made;
        made.stiffness = twist.number("torsionalStiffnessNmPerDeg");
        made.damping = twist.number("torsionalDampingNmsPerDeg");
        made.frontShare = twist.number("frontRollInertiaShare", made.frontShare);
        made.most = twist.number("maxTwistDeg", made.most);
        return made;
    });
    out.steeringLock = from.number("maxRoadWheelDeg");
    out.steeringFlex = from.number("steerComplianceDegPerKN", out.steeringFlex);
    out.powerSteering = maybe(from, "powerSteering", [](Fields& help) {
        PowerSteering made{help.number("steeringRatio"), help.number("deadbandNm"), help.number("rampNm"),
                           help.number("maxRatio")};
        if (help.has("speedFadeMs"))
            made.fade = help.numbers<2>("speedFadeMs");
        return made;
    });
    out.steeringTrail = from.number("ffbMechanicalTrailM", out.steeringTrail);
    out.fullTorque = from.number("ffbReferenceNm", out.fullTorque);
    // `axle` reads them
    from.leaveOut({"trackWidthFront", "trackWidthRear", "unsprungMassFront", "unsprungMassRear",
                   "wheelInertiaFront", "wheelInertiaRear"});
    return out;
}

SuspensionPoints links(Fields& from, bool front) {
    std::vector<Vector3> points;
    for (const Json& point : from.at("hardpoints")) {
        if (!point.is_array() || point.size() != 3 ||
            !std::ranges::all_of(point, [](const Json& v) { return v.is_number(); }))
            throw std::runtime_error(from.where("hardpoints") + " isn't a list of [x, y, z] places");
        points.push_back({point[0].get<double>(), point[1].get<double>(), point[2].get<double>()});
    }
    if (points.size() < 6)
        throw std::runtime_error(from.where("hardpoints") + " has fewer than 6 places");
    if (points.size() < 8) {
        // Without a link that steers or holds the toe: the web version's usual one
        points.resize(6);
        points.push_back(front ? Vector3{0.666, 0.014, -0.082} : Vector3{0.718, 0.008, -0.075});
        points.push_back(front ? Vector3{0.096, -0.009, -0.074} : Vector3{0.104, 0.014, -0.072});
    }
    const double growth = from.word<double>("actuation", {{"pull_rod", 1.35}, {"push_rod", 1.15}});
    return {points[0], points[1], points[2], points[3], points[4],
            points[5], points[6], points[7], false,     from.number("rockerProgressivityPerM", growth)};
}

BumpStop bumpStop(Fields& from) {
    BumpStop out;
    out.gap = from.number("range");
    out.rate = from.number("rate");
    out.rateGrowth = from.number("progression");
    out.packers = from.number("packerGap", out.packers);
    out.damping = from.number("damper", out.damping);
    out.dampingGrowth = from.number("risingDamper", out.dampingGrowth);
    out.forceBack = from.number("reboundElasticShare", out.forceBack);
    out.dampingBack = from.number("reboundDamperShare", out.dampingBack);
    out.hard = maybe(from, "hardStop",
                     [](Fields& hard) { return BumpStop::Hard{hard.number("range"), hard.number("rate")}; });
    return out;
}

Damper damper(Fields& from, double bumpKnee, double reboundKnee) {
    return {from.number("slow_bump"),
            from.number("fast_bump"),
            from.number("slow_rebound"),
            from.number("fast_rebound"),
            bumpKnee,
            reboundKnee};
}

void dampers(AxleData& out, Fields& from) {
    const double knee = from.number("fastThresholdMs");
    const double rebound = from.number("fastReboundThresholdMs", knee);
    const auto heaveKnee = from.maybeNumber("heaveFastThresholdMs");
    const double heaveRebound = from.number("heaveFastReboundThresholdMs", heaveKnee.value_or(rebound));
    const auto read = [&](const char* name, double bumpKnee, double reboundKnee) {
        return need(from, name, [&](Fields& one) { return damper(one, bumpKnee, reboundKnee); });
    };
    out.damper = read("base", knee, rebound);
    out.rollDamper = read("roll", knee, knee);
    out.pitchDamper = read("pitch", knee, knee);
    const Damper heave = read("heave", heaveKnee.value_or(knee), heaveRebound);
    if (out.heave)
        out.heave->damper = heave;
}

enum class SuspensionKind { Wishbones, Strut, Other };

AxleData axle(Fields& chassisFrom, Fields& suspensions, bool front) {
    AxleData out;
    out.track = chassisFrom.number(front ? "trackWidthFront" : "trackWidthRear");
    out.hubMass = chassisFrom.number(front ? "unsprungMassFront" : "unsprungMassRear");
    out.wheelInertia = chassisFrom.number(front ? "wheelInertiaFront" : "wheelInertiaRear");

    Fields from = suspensions.inside(front ? "front" : "rear");
    // What the links give, for people to read
    from.leaveOut({"rollCentreHeight"});
    out.allowNoArb = from.flag("allowNoArb", out.allowNoArb);
    out.camber = from.number("staticCamber");
    out.camberGain = from.number("camberGainKinematic");
    const auto kind = from.word<SuspensionKind>(
        "type", {{"SuspensionType_DoubleWishbone", SuspensionKind::Wishbones},
                 {"SuspensionType_DoubleWishboneCoilover", SuspensionKind::Wishbones},
                 {"SuspensionType_Strut", SuspensionKind::Strut},
                 {"SuspensionType_Axle", SuspensionKind::Other},
                 {"SuspensionType_Multilink", SuspensionKind::Other},
                 {"SuspensionType_MultilinkNew", SuspensionKind::Other},
                 {"SuspensionType_StrutMultilink", SuspensionKind::Other}});
    out.links = links(from, front);
    out.links.strut = kind == SuspensionKind::Strut;
    out.flex = suspensionFlex(from.number("camberComplianceDegPerKN", 0.0),
                              from.number("latToeComplianceDegPerKN", 0.0),
                              from.number("longToeComplianceDegPerKN", 0.0), front);
    Fields springs = from.inside("springs");
    out.springRate = springs.number("wheel_rate");
    out.helperRate = springs.number("helper_rate");
    out.helperTravel = springs.number("helper_range");
    springs.done();
    out.bumpStop = need(from, "bumpStop", bumpStop);
    out.droopTravel = from.number("droopTravel");
    out.rollBar = from.number("arb");
    const HeaveSpring heave = need(from, "heave", [](Fields& spring) {
        return HeaveSpring{spring.number("rate"),       spring.number("progressiveRate", 0.0),
                           spring.number("gap"),        spring.number("packerGap"),
                           spring.number("packerRate"), {}};
    });
    if (kind == SuspensionKind::Wishbones)
        out.heave = heave;
    from.done();

    Fields all = suspensions.inside("dampers_controller");
    Fields own = all.inside(front ? "front" : "rear");
    dampers(out, own);
    own.done();
    return out;
}

// ---- The rest

TurboData turbo(Fields& from) {
    TurboData out;
    out.most = from.number("maxBoost");
    out.referenceRpm = from.number("referenceRpm");
    out.gamma = from.number("gamma");
    out.spoolUp = from.number("spoolUpS");
    out.spoolRpm = from.number("spoolRefRpm");
    out.spoolDown = from.number("spoolDownS");
    out.gaugeMost = from.number("displayMaxBoostBar");
    out.throttleInLaw = from.flag("throttleInBoostLaw", out.throttleInLaw);
    out.antiLag = maybe(from, "antiLag", [](Fields& keep) {
        return TurboData::AntiLag{keep.number("boost"), keep.number("belowPlate"), keep.number("minRpm")};
    });
    return out;
}

std::vector<TurboData> turbos(Fields& from, const char* name) {
    std::vector<TurboData> out;
    for (const Json& one : from.at(name)) {
        Fields fields(one, from.where(name) + "[" + std::to_string(out.size()) + "]");
        out.push_back(turbo(fields));
        fields.done();
    }
    return out;
}

EngineData engine(Fields& from) {
    EngineData out;
    out.power = from.curve("powerCurve");
    out.overrun = from.curve("coastCurve");
    out.throttle = from.curve("throttleResponseCurve");
    out.torqueForGear = from.maybeCurve("torqueByGear");
    out.idle = from.number("idleRpm");
    out.inertia = from.number("inertia");
    out.limiterCut = from.number("limiterCutS");
    out.airShare = from.number("airDensitySensitivity", out.airShare);
    out.ramAir = from.number("ramAirGainPerKPa", out.ramAir);
    if (from.has("outputPowerCap")) {
        Fields cap = from.inside("outputPowerCap");
        out.powerCap = cap.curve("curve");
        out.powerCapForSpeed = cap.maybeCurve("vsSpeedKmh");
        cap.done();
    }
    out.response = maybe(from, "torqueResponseS", [](Fields& response) {
        return EngineData::Response{response.number("rise"), response.number("fall")};
    });
    out.softInWet = from.flag("wetPedalMap", out.softInWet);
    out.turbo = maybe(from, "turbo", turbo);
    if (from.has("extraTurbos"))
        out.moreTurbos = turbos(from, "extraTurbos");
    return out;
}

/// The driver's choice of `HybridData::formula`
FormulaEnergy::Mode energyMode(Fields& from) {
    from.leaveOut({"performance_mode_name"});
    return {.share = from.number("deployFraction"),
            .forSpeed = from.curve("deployVsSpeed"),
            .leastCharge = from.number("socFloor"),
            .braking = from.number("brakeHarvestScale"),
            .lifting = from.number("liftHarvestScale"),
            .flatOut = from.number("topGearClipHarvestW"),
            .partThrottle = from.number("partThrottleHarvestW"),
            .overrun = from.number("coastTorqueScale"),
            .brakeSteps = from.number("ebbOffset"),
            .managed = maybe(from, "energyManagement", [](Fields& managed) {
                return FormulaEnergy::Mode::Managed{managed.curve("deployAboveSPerMJ"),
                                                    managed.curve("superclipBelowSPerMJ")};
            })};
}

/// @param from the car's `ers`
FormulaEnergy formulaEnergy(Fields& from, Fields& set) {
    FormulaEnergy out;
    out.of2026 = from.word<bool>("regulations", {{"f1-2025", false}, {"f1-2026", true}});
    if (out.of2026) {
        from.leaveOut({"deployPerLapJ"}); // Without a limit, and then JSON has no word for it
        // How a lap against time begins: with a full battery
        from.word<bool>("runUp", {{"fill", true}});
    } else {
        out.lapDrive = from.number("deployPerLapJ");
    }
    out.lapCharge = from.number("harvestPerLapJ");
    out.startsAt = from.number("standingStartLockoutKmh", out.startsAt);
    out.liftedBelow = from.number("liftThrottle");
    out.liftPower = from.number("topGearLiftHarvestW");
    if (!(out.liftedBelow > 0.0))
        throw std::runtime_error(from.where("liftThrottle") + " has to be more than 0");
    out.liftTorque =
        maybe(from, "liftHarvestEveryGear", [](Fields& lift) { return lift.number("maxAxleTorqueNm"); });
    out.onTurbo = maybe(from, "mguH", [](Fields& motor) {
        return FormulaEnergy::OnTurbo{.most = motor.number("maxHarvestW"),
                                      .forSpeed = motor.curve("harvestCurve"),
                                      .spinPower = motor.number("motorMaxW"),
                                      .spinTime = motor.number("spoolUpS"),
                                      .floor = motor.number("liftFloorBoostFraction")};
    });
    Fields modes = set.inside("performanceModes");
    for (std::size_t i = 0; i < kEnergyModes; i++)
        out.modes[i] = need(modes, kEnergyModeNames[i].data(), energyMode);
    modes.done();
    return out;
}

/// A car's that has one
/// @param set the car's `config`
HybridData hybrid(Fields& set) {
    HybridData out;
    Fields from = set.inside("ers");
    out.drive = from.curve("torqueLut");
    out.charge = from.curve("coastLut");
    if (from.has("deployVsGear"))
        out.forGear = from.curve("deployVsGear");
    out.mostDrive = from.number("ERS_MAX_DEPLOY");
    out.mostCharge = from.number("maxHarvestW");
    out.capacity = from.number("ERS_MAX_CHARGE");
    out.driveEfficiency = from.number("deployEfficiency");
    out.chargeEfficiency = from.number("harvestEfficiency");
    if (!(out.capacity > 0.0 && out.driveEfficiency > 0.0))
        throw std::runtime_error(from.where("ERS_MAX_CHARGE") +
                                 " and deployEfficiency have to be more than 0");
    if (!set.has("hybridDials")) {
        out.formula = formulaEnergy(from, set);
        from.done();
        return out;
    }
    // How much a lap may use, or lifting charges, is a Formula 1 car's. Without a limit it is missing, or
    // null
    for (const char* name : {"deployPerLapJ", "harvestPerLapJ"})
        if (from.has(name) && !from.at(name).is_null())
            throw std::runtime_error(from.where(name) + ": the desktop version can't do this yet");
    for (const char* name : {"liftThrottle", "topGearLiftHarvestW"})
        if (from.number(name, 0.0) != 0.0)
            throw std::runtime_error(from.where(name) + ": the desktop version can't do this yet");
    out.calm = maybe(from, "mguDemandFilter", [](Fields& filter) {
        return HybridData::Calm{filter.number("maxHz"), filter.number("belowKmh")};
    });
    out.pitLane = maybe(from, "pitLaneElectric", [](Fields& lane) {
        return HybridData::PitLane{lane.number("cruiseKmh"), lane.number("cruiseS"), lane.number("maxKmh"),
                                   lane.number("minSoc")};
    });
    from.done();

    Fields dials = set.inside("hybridDials");
    const auto dial = [&dials](const char* steps, const char* usual) {
        HybridData::Dial made{dials.numbers(steps), 0};
        const double at = dials.number(usual);
        if (!(at >= 0.0 && at < static_cast<double>(made.steps.size()) && at == std::floor(at)))
            throw std::runtime_error(dials.where(usual) + " isn't one of its steps");
        made.usual = static_cast<std::size_t>(at);
        return made;
    };
    out.driveDial = dial("deployStepsKw", "defaultDeployIndex");
    out.chargeDial = dial("regenStepsKw", "defaultRegenIndex");
    out.leastSpeed = dials.number("minDeploySpeedKmh");
    out.wantedCharge = dials.number("socTarget", out.wantedCharge);
    dials.done();
    // With the dials its modes change only these two, which here are all the same
    for (const auto& [name, mode] : set.at("performanceModes").items())
        if (mode.value("coastTorqueScale", 1.0) != 1.0 || mode.value("ebbOffset", 0.0) != 0.0)
            throw std::runtime_error(set.where("performanceModes") + "." + name +
                                     ": the desktop version can't do this yet");
    return out;
}

GearboxData gearbox(Fields& from) {
    GearboxData out;
    out.ratios = from.numbers("ratios");
    out.reverse = from.number("reverse");
    out.finalDrive = from.number("finalDrive");
    out.efficiency = from.number("efficiency");
    out.upTime = from.number("shiftTimeS");
    out.downTime = from.number("downshiftTimeS", out.upTime);
    out.shiftTorque = from.number("shiftTorqueFraction");
    out.upCut = from.maybeNumber("upshiftCutS");
    out.upNeutral = from.maybeNumber("upshiftNeutralS");
    out.upCutByPedal = from.flag("upshiftCutLift", out.upCutByPedal);
    out.down = maybe(from, "downshift", [](Fields& down) {
        GearboxData::DownShift made;
        made.neutralUntil = down.number("neutralS");
        made.clutchFrom = down.number("clutchReleaseS");
        made.clutchUntil = down.number("clutchHomeS");
        made.blip = maybe(down, "blip", [](Fields& blip) {
            return GearboxData::DownShift::Blip{blip.number("level"), blip.number("riseS")};
        });
        made.overrun = down.number("overRevRpm", made.overrun);
        return made;
    });
    Fields gears = from.inside("gears");
    out.limiter = gears.number("redline_rpm");
    out.shiftUp = gears.number("upshift_rpm");
    out.shiftDown = gears.number("downshift_rpm");
    out.shiftDownBraking = gears.maybeNumber("brake_downshift_rpm");
    out.upWhileSpinning = gears.flag("spin_upshift", out.upWhileSpinning);
    gears.done();
    return out;
}

ClutchData clutch(Fields& from) {
    ClutchData out;
    out.most = from.number("maxTorqueNm");
    out.bites = from.number("biteRpm");
    out.closes = from.number("lockRpm");
    out.launch = from.maybeNumber("launchRpm");
    out.antiStall = from.flag("antiStall", out.antiStall);
    return out;
}

DifferentialData plates(Fields& set) {
    DifferentialData made;
    made.power = set.number("power");
    made.coast = set.number("coast");
    made.preload = set.number("preload");
    made.faces = set.number("friction_faces");
    made.powerRamp = set.number("power_ramp_deg");
    made.coastRamp = set.number("coast_ramp_deg");
    return made;
}

DifferentialData::ByBrakes lockByBrakes(Fields& lock) {
    const auto map = [](Fields& one) {
        return DifferentialData::ByBrakes::Map{one.number("torqueNm"), one.number("deadZone"), one.number("fullSpin")};
    };
    return {need(lock, "power", map), need(lock, "coast", map)};
}

DifferentialData differential(Fields& from) {
    from.leaveOut({"type"}); // There is only one
    DifferentialData out = need(from, "settings", plates);
    out.shafts = maybe(from, "halfshaft", [](Fields& shaft) {
        return DifferentialData::Shafts{shaft.number("stiffnessNmPerRad"), shaft.number("dampingNmsPerRad")};
    });
    out.byBrakes = maybe(from, "brakeLock", lockByBrakes);
    out.coastBraking = from.maybeNumber("coastBraking");
    out.in = from.number("diffEntryLevel", out.in);
    out.middle = from.number("diffMidLevel", out.middle);
    out.out = from.number("diffExitLevel", out.out);
    const double fast = from.number("hiSpdSwitchKmh", 250.0);
    if (from.flag("threePhase", false))
        out.dialsUntil = fast;
    return out;
}

FourWheelDrive fourWheelDrive(Fields& from) {
    FourWheelDrive out = need(from, "centre", [](Fields& centre) {
        FourWheelDrive made;
        made.slope = centre.number("rampNmPerRadS");
        made.most = centre.number("maxTorqueNm");
        made.mostByGear = centre.maybeCurve("maxTorqueByGear");
        made.mostOverrun = centre.number("overrunTorqueNm", made.mostOverrun);
        return made;
    });
    out.differential = need(from, "secondaryDiff", plates);
    return out;
}

BrakeData brakes(Fields& from) {
    BrakeData out;
    out.most = from.number("maxTorqueNm");
    out.frontShare = from.number("front_bias");
    out.shareStep = from.number("ebbStep");
    out.migration = maybe(from, "migration", [](Fields& move) {
                        return BrakeMigration{move.number("amount"), move.number("rampStart"),
                                              move.number("exponent", 1.0)};
                    }).value_or(BrakeMigration{0.015, 0.0, 1.0});
    out.byWire = from.flag("brakeByWire", out.byWire);
    out.handbrake = from.number("handbrakeTorqueNm", out.handbrake);
    if (from.has("discMaterial"))
        out.kind.material =
            from.word<DiscMaterial>("discMaterial", {{"carbon-ceramic", DiscMaterial::Carbon},
                                                     {"endurance-carbon", DiscMaterial::EnduranceCarbon},
                                                     {"endurance-steel", DiscMaterial::Steel}});
    out.kind.pads = from.maybeCurve("padMuCurve").value_or(CurvePoints{});
    out.startTemperature = from.number("discStartTempC", out.startTemperature);
    out.garageTemperature = from.maybeNumber("garageDiscTempC");
    out.frontThickness = usualDiscThickness(out.kind.material, true);
    out.rearThickness = usualDiscThickness(out.kind.material, false);
    if (from.has("discThicknessMm")) {
        Fields thickness = from.inside("discThicknessMm");
        out.frontThickness = thickness.number("front");
        out.rearThickness = thickness.number("rear");
        thickness.done();
    }
    out.ducts = from.number("ductShare", out.ducts);
    out.rearDucts = from.number("rearDuctShare", out.rearDucts);
    return out;
}

WingData wing(Fields& from) {
    WingData out;
    out.place = from.word<WingData::Place>("name", {{"FRONT_WING", WingData::Place::Front},
                                                    {"VENTURI_FLOOR", WingData::Place::Floor},
                                                    {"REAR_WING", WingData::Place::Rear}});
    out.height = from.word<WingData::Height>("heightRef", {{"front", WingData::Height::Front},
                                                           {"rear", WingData::Height::Rear},
                                                           {"mean", WingData::Height::Middle}});
    out.area = from.number("area");
    out.forwards = from.number("positionZ");
    out.dragHeight = from.maybeNumber("dragY");
    out.angle = from.number("angleDeg");
    out.lift = from.curve("lutAOA_CL");
    out.drag = from.curve("lutAOA_CD");
    out.liftForHeight = from.curve("lutGH_CL_mult");
    out.dragForHeight = from.curve("lutGH_CD_mult");
    out.liftForYaw = from.maybeCurve("lutYaw_CL_mult");
    out.dragForYaw = from.maybeCurve("lutYaw_CD_mult");
    out.open = maybe(from, "drs", [](Fields& flap) {
        return WingData::Open{flap.number("clMult"), flap.number("cdMult")};
    });
    return out;
}

AeroMap aeroMap(Fields& from) {
    AeroMap out;
    out.lift = from.number("clA");
    out.drag = from.number("cdA");
    out.frontPickup = from.number("frontPickupY");
    out.rearPickup = from.number("rearPickupY");
    const auto heights = [&](const char* name) {
        std::vector<double> list = from.numbers(name);
        if (std::ranges::adjacent_find(list, std::ranges::greater_equal{}) != list.end())
            throw std::runtime_error(from.where(name) + " has to rise");
        return list;
    };
    out.rearHeights = heights("rearRh");
    out.frontHeights = heights("frontRh");
    const auto table = [&](const char* name) {
        const Json& rows = from.at(name);
        const auto isRow = [&](const Json& row) {
            return row.is_array() && row.size() == out.frontHeights.size() &&
                   std::ranges::all_of(row, [](const Json& v) { return v.is_number(); });
        };
        if (!rows.is_array() || rows.size() != out.rearHeights.size() || !std::ranges::all_of(rows, isRow))
            throw std::runtime_error(from.where(name) +
                                     " has to have a row for each of rearRh, with a number for each of frontRh");
        return rows.get<AeroMap::Table>();
    };
    out.liftFactor = table("cl");
    out.dragFactor = table("cd");
    out.balance = table("balance");
    out.roll = {from.curve("rollCl"), from.curve("rollCd"), from.curve("rollBalance")};
    out.yaw = {from.curve("yawCl"), from.curve("yawCd"), from.curve("yawBalance")};
    out.frontDelay = from.number("frontDelayS");
    out.rearDelay = from.number("rearDelayS");
    out.dragDelay = from.number("dragDelayS");
    out.open = need(from, "activeAero", [](Fields& flaps) {
        return AeroMap::Open{flaps.number("dClAFront"), flaps.number("dClARear"), flaps.number("dCdA")};
    });
    return out;
}

AeroData aero(Fields& from) {
    AeroData out;
    out.frontLift = from.number("front_lift");
    out.rearLift = from.number("rear_lift");
    out.drag = from.number("drag");
    out.dragHeight = from.maybeNumber("dragCentreY");
    for (const Json& one : from.at("wings")) {
        Fields fields(one, from.where("wings"));
        out.wings.push_back(wing(fields));
        fields.done();
    }
    out.frontHeight = from.number("front_target_height");
    out.rearHeight = from.number("rear_target_height");
    out.floorHeight = from.number("floorOffsetY");
    out.map = maybe(from, "rhMap", aeroMap);
    out.skidBlocks = maybe(from, "plankPhysics", [](Fields& blocks) {
        return AeroData::SkidBlocks{.rate = blocks.number("kLinearNm"),
                                    .hardening = blocks.number("kExpNm"),
                                    .growth = blocks.number("betaPerM"),
                                    .damping = blocks.number("dampNsPerM"),
                                    .friction = blocks.number("frictionMu"),
                                    .thickness = blocks.number("initialWearMarginMm"),
                                    .wear = blocks.number("wearMmPerMJ")};
    });
    from.leaveOut({"plankOutline"}); // Only for the web's telemetry
    out.plank = maybe(from, "plank", [](Fields& plank) {
        return AeroData::Plank{plank.number("y"), plank.number("frontZ"), plank.number("rearZ")};
    });
    out.tow = from.number("towDragMult", out.tow);
    out.sensitivity = maybe(from, "wakeSensitivity", [](Fields& felt) {
        return AeroData::Sensitivity{felt.number("damageDragMult"), felt.number("frontLiftWakeMult"),
                                     felt.number("diffuserDraftLiftMult")};
    });
    out.cooling = maybe(from, "cooling", [](Fields& step) {
        return AeroData::Cooling{
            step.number("brakeDuctFrontCdAPerStep"), step.number("brakeDuctFrontClAPerStep"),
            step.number("brakeDuctRearCdAPerStep"),  step.number("brakeDuctRearClAPerStep"),
            step.number("radiatorCdAPerStep"),       step.number("radiatorClAPerStep")};
    });
    out.airDensity = from.number("airDensity");
    out.liftAcrossAir = from.flag("liftNormalToAir", false);
    out.sideArea = from.maybeNumber("sideForceSlopeArea");
    out.sideForwards = from.maybeNumber("sideForcePosZ");
    // `car` takes them from one without
    out.flaps = FlapData{from.number("drsTransitionS"), from.number("drsCloseThrottle")};
    return out;
}

ElectronicsData electronics(Fields& from) {
    ElectronicsData out;
    out.abs = from.numbers("absLevels");
    out.traction = from.numbers("tcLevels");
    if (out.abs.size() != 12 || out.traction.size() != 12)
        throw std::runtime_error(from.where("absLevels") + " and tcLevels need 12 numbers each");
    out.absRate = from.number("absRateHz");
    out.tractionRate = from.number("tcRateHz");
    out.steered = maybe(from, "tcSteerTightening", [](Fields& steered) {
        return ElectronicsData::Steered{steered.number("fullAtRimDeg"), steered.number("floor")};
    });
    if (out.steered && !(out.steered->full > 0.0))
        throw std::runtime_error(from.where("tcSteerTightening") + ".fullAtRimDeg has to be more than 0");
    out.tightening = maybe(from, "tcLateralTightening", [](Fields& tight) {
                         return ElectronicsData::Tightening{tight.number("gain"), tight.number("exponent"),
                                                            tight.number("floor")};
                     }).value_or(ElectronicsData::Tightening{});
    out.drySlide = maybe(from, "tcDryRearSlide", [](Fields& slide) {
        return ElectronicsData::Slide{slide.number("gain"), slide.number("from")};
    });
    if (from.has("tcStyle"))
        out.roadTraction = from.word<bool>("tcStyle", {{"race", false}, {"road", true}});
    out.loosestShare = from.maybeNumber("tc1PeakShare");
    // What the car's maker wrote down, which no car uses; and what `autopilot` reads
    from.leaveOut({"absDefault", "tcDefault", "tcMinSpeedKmh", "autopilotTcLevels"});
    return out;
}

/// Of a driver aid's dial
int level(Fields& from, const char* name) {
    const double given = from.number(name);
    if (!(given >= 0.0 && given <= 12.0) || given != std::floor(given))
        throw std::runtime_error(from.where(name) + " isn't a whole number from 0 to 12");
    return static_cast<int>(given);
}

AidLevels aidLevels(Fields& from) {
    return {level(from, "tcLevel"), level(from, "tc2Level"), level(from, "absLevel"),
            from.has("tcSlipAngleLevel") ? std::optional(level(from, "tcSlipAngleLevel")) : std::nullopt};
}

KeyboardSteer keyboardSteer(Fields& from) {
    return {from.number("lowSpeedRate"), from.number("highSpeedRate"), from.number("returnRate")};
}

/// The levels that the autopilot drives with, in place of those of the driver's presets
AutopilotData autopilot(Fields& from, const CarData& car) {
    AutopilotData out;
    Fields braking = from.inside("braking");
    out.braking = braking.number("lowG");
    out.airBraking = braking.number("aeroG");
    out.airSpeed = braking.number("refMs");
    braking.done();
    out.understeer = from.maybeNumber("understeerRadPerMs2");
    out.kerbShare = from.number("aiOwnKerbShare", out.kerbShare);
    out.tallestKerb = from.number("aiMaxKerbRiseM", out.tallestKerb);
    if (from.has("racingLine"))
        out.line = from.word<RacingLine>(
            "racingLine", {{"f1", RacingLine::F1}, {"gt3", RacingLine::Gt3}, {"road", RacingLine::Road}});
    out.dry = car.semiPro;
    out.wet = car.assisted;
    const auto levels = [&](const char* name) {
        return maybe(from, name,
                     [](Fields& two) { return std::pair(level(two, "semi_pro"), level(two, "assisted")); });
    };
    Fields electronics = from.inside("electronics");
    const auto traction = levels("autopilotTc");
    if (traction && electronics.has("autopilotTcLevels")) {
        out.dry.traction = traction->first;
        out.wet.traction = traction->second;
        out.tractionSlips = electronics.numbers("autopilotTcLevels");
        if (out.tractionSlips.size() != 12)
            throw std::runtime_error(electronics.where("autopilotTcLevels") + " needs 12 numbers");
    }
    if (const auto abs = levels("autopilotAbs")) {
        out.dry.abs = abs->first;
        out.wet.abs = abs->second;
    }
    return out;
}

SpeedModel speedModel(Fields& from) {
    return {.mass = from.number("massKg"),
            .downforce = from.number("downforceCoef"),
            .drag = from.number("dragCoef"),
            .rearDownforce = from.number("rearDownforceShare"),
            .rearWeight = from.number("rearWeightFraction"),
            .frictionSideways = from.number("muLat"),
            .frictionAlong = from.number("muLong"),
            .mostBraking = from.number("maxBrakeForceN"),
            .power = from.number("maxDrivePowerW"),
            .fastest = from.number("vMaxMs"),
            .loadLoss = from.number("muLoadExp", 0.0),
            .downforceAt =
                from.has("downforceCoefAt") ? from.numbers("downforceCoefAt") : std::vector<double>{}};
}

/// What the web version keeps in tables by the car's id, not in its profile. `tools/export-car.ts` adds it.
/// A list's objects, each read by `read`
template <typename T, typename Read> std::vector<T> objects(Fields& from, const char* name, Read read) {
    const Json& list = from.at(name);
    if (!list.is_array())
        throw std::runtime_error(from.where(name) + " isn't a list");
    std::vector<T> out;
    for (const Json& one : list) {
        Fields fields(one, from.where(name));
        out.push_back(read(fields));
        fields.done();
    }
    return out;
}

std::vector<std::string> texts(Fields& from, const char* name) {
    const Json& list = from.at(name);
    if (!list.is_array() || !std::ranges::all_of(list, [](const Json& v) { return v.is_string(); }))
        throw std::runtime_error(from.where(name) + " isn't a list of texts");
    return list.get<std::vector<std::string>>();
}

SetupRow setupRow(Fields& from) {
    SetupRow out;
    out.id = from.text("id");
    out.label = from.text("label");
    out.kind = from.word<SetupRow::Kind>("kind", {{"chassis", SetupRow::Kind::Chassis},
                                                  {"antiRollBar", SetupRow::Kind::AntiRollBar},
                                                  {"blankets", SetupRow::Kind::Blankets},
                                                  {"tyre", SetupRow::Kind::Tyre},
                                                  {"tuner", SetupRow::Kind::Tuner}});
    const double field = from.number("field");
    const std::size_t fields = out.kind == SetupRow::Kind::Tuner ? kTunerDials
                               : out.kind == SetupRow::Kind::Tyre ? kTyreSetupFields
                                                                   : kChassisFields;
    if (!(field >= 0.0 && field < static_cast<double>(fields) && field == std::floor(field)))
        throw std::runtime_error(from.where("field") + " isn't one of its kind's");
    out.field = static_cast<std::size_t>(field);
    out.min = from.number("min");
    out.max = from.number("max");
    out.step = from.number("step");
    if (!(out.min <= out.max && out.step > 0.0))
        throw std::runtime_error(from.where("min") + ", max and step aren't a range");
    out.base = out.kind == SetupRow::Kind::Tyre ? 0.0 : from.number("base");
    out.perUnit = out.kind == SetupRow::Kind::Chassis ? from.number("perUnit") : 1.0;
    if (!(out.perUnit != 0.0))
        throw std::runtime_error(from.where("perUnit") + " can't be 0");
    out.toggle = from.flag("toggle");
    out.invert = from.flag("invert");
    out.more = from.text("more");
    out.less = from.text("less");
    if (from.has("texts")) {
        out.texts = texts(from, "texts");
        if (out.texts.size() != static_cast<std::size_t>(std::round((out.max - out.min) / out.step)) + 1)
            throw std::runtime_error(from.where("texts") + " has to have one for each value from min to max");
    }
    return out;
}

SetupGroup setupGroup(Fields& from) {
    SetupGroup out;
    out.id = from.text("id");
    out.label = from.text("label");
    out.shortLabel = from.text("short");
    out.extras = texts(from, "extras");
    out.rows = objects<SetupRow>(from, "params", setupRow);
    return out;
}

GarageData garage(Fields& from) {
    GarageData out;
    const auto fuel = from.numbers<3>("fuelKg");
    if (!(fuel[0] <= fuel[1] && fuel[1] <= fuel[2]))
        throw std::runtime_error(from.where("fuelKg") + " isn't least, usual and most");
    out.leastFuel = fuel[0];
    out.usualFuel = fuel[1];
    out.mostFuel = fuel[2];
    out.fuelPerLitre = from.number("fuelKgPerLitre");
    out.steeringRatio = from.number("steerRatio");
    if (!(out.fuelPerLitre > 0.0 && out.steeringRatio > 0.0))
        throw std::runtime_error(from.where("steerRatio") + " and fuelKgPerLitre have to be more than 0");
    const auto clicks = from.numbers<2>("wingClickDeg");
    out.frontWingClick = clicks[0];
    out.rearWingClick = clicks[1];
    const auto oldLevels = [&from](const char* name) -> std::optional<std::array<int, 13>> {
        if (!from.has(name))
            return std::nullopt;
        const auto each = from.numbers<13>(name);
        std::array<int, 13> levels{};
        for (std::size_t i = 0; i < each.size(); i++) {
            if (!(each[i] >= 0.0 && each[i] <= 12.0 && each[i] == std::floor(each[i])))
                throw std::runtime_error(from.where(name) + " has to hold levels from 0 to 12");
            levels[i] = static_cast<int>(each[i]);
        }
        return levels;
    };
    out.oldTractionLevels = oldLevels("oldTcLevels");
    out.oldAbsLevels = oldLevels("oldAbsLevels");
    out.racedTraction = from.flag("racedTc");
    out.racedAbs = from.flag("racedAbs");
    if (from.has("onlyTyre"))
        out.onlyTyre = from.text("onlyTyre");
    out.oneAeroPackage = from.flag("oneAeroPackage", true);
    out.sheet = objects<SetupGroup>(from, "sheet", setupGroup);
    return out;
}

void tables(CarData& out, Fields& from) {
    out.startFuel = from.number("startFuelKg");
    // Without the garage's tables the fuel stays as it is
    out.garage.leastFuel = out.garage.usualFuel = out.garage.mostFuel = out.startFuel;
    if (from.has("garage")) {
        Fields own = from.inside("garage");
        out.garage = garage(own);
        own.done();
    }
    // Missing as for a car the web version has no figure for
    out.wheelLock = from.number("wheelLockDeg", CarData{}.wheelLock);
    if (!(out.wheelLock > 0.0))
        throw std::runtime_error(from.where("wheelLockDeg") + " has to be more than 0");
    if (from.has("revLightsRpm")) {
        out.revLights = from.numbers<2>("revLightsRpm");
        if (!(out.revLights[0] > 0.0 && out.revLights[1] > out.revLights[0]))
            throw std::runtime_error(from.where("revLightsRpm") + " has to rise from more than 0");
    }
    if (from.has("launchRpm"))
        out.launchRevs = from.numbers<2>("launchRpm");
    const auto measured = [](Fields& limits) {
        MeasuredLimits read{limits.numbers("speedsMs"), limits.numbers("latG"), limits.numbers("brakeG"),
                            limits.numbers("accelG"), limits.number("compressionGain", 1.0)};
        if (read.speeds.size() < 2 || read.cornering.size() != read.speeds.size() ||
            read.braking.size() != read.speeds.size() || read.accelerating.size() != read.speeds.size())
            throw std::runtime_error(limits.where("speedsMs") + " and the others aren't equally long");
        return read;
    };
    if (from.has("racecraft")) {
        Fields own = from.inside("racecraft");
        out.manner = {.pullOut = own.number("pullOutScale"),
                      .lateBraking = own.number("brakingShareAdd"),
                      .cutsBack = own.number("switchbackBias"),
                      .covers = own.number("defendScale")};
        own.done();
    }
    out.autopilot.limits = maybe(from, "limits", measured);
    out.autopilot.paceLimits = from.has("baseLimits") ? maybe(from, "baseLimits", measured) : out.autopilot.limits;
}

std::vector<GearSet> gearSets(Fields& from) {
    return objects<GearSet>(from, "gearSets", [](Fields& one) {
        return GearSet{one.text("label"), one.numbers("ratios"), one.number("reverse"),
                       one.number("finalDrive")};
    });
}

void tyres(CarData& out, Fields& from) {
    std::vector<std::string> names;
    for (const auto& [name, value] : from.at("tyreCompounds").items()) {
        Fields fields(value, from.where("tyreCompounds") + "." + name);
        out.compounds.push_back(compound(fields));
        fields.done();
        names.push_back(name);
    }
    Fields slots = from.inside("compoundSlots");
    for (std::size_t i = 0; i < kCompoundSlotNames.size(); i++) {
        const auto found = std::ranges::find(names, slots.text(std::string(kCompoundSlotNames[i]).c_str()));
        if (found == names.end())
            throw std::runtime_error(slots.where(std::string(kCompoundSlotNames[i]).c_str()) + " is a tyre that the car doesn't have");
        out.fitted[i] = static_cast<std::size_t>(found - names.begin());
    }
    slots.done();
}

CarData car(const Json& profile) {
    CarData out;
    Fields from(profile, "profile");
    Fields config = from.inside("config");
    out.name = config.text("screenName");
    out.model = from.has("model") ? from.text("model") : from.text("id");
    out.garageKey = out.model;
    if (from.has("model"))
        from.leaveOut({"id"});
    const bool mod = from.has("model");
    if (config.has("drivenAxle"))
        out.frontWheelDrive = config.word<bool>("drivenAxle", {{"front", true}, {"rear", false}});

    Fields body = config.inside("chassis");
    out.chassis = chassis(body);
    Fields suspensions = config.inside("suspensions");
    out.front = axle(body, suspensions, true);
    out.rear = axle(body, suspensions, false);
    suspensions.done();
    body.done();

    out.engine = need(config, "engine", engine);
    out.gearbox = need(config, "gearbox", gearbox);
    if (config.has("gearSets"))
        out.gearSets = gearSets(config);
    out.clutch = need(config, "clutch", clutch);
    out.differential = need(config, "differential", differential);
    out.fourWheelDrive = maybe(config, "awd", fourWheelDrive);
    out.brakes = need(config, "brakes", brakes);
    out.aero = need(config, "aero", aero);
    tyres(out, config);
    if (!from.flag("hasDrs")) {
        out.aero.flaps.reset();
        from.leaveOut({"defaultOvertakingRules"});
    } else {
        // Missing: as the newest cars'
        out.aero.flaps->onStraights =
            !from.has("defaultOvertakingRules") ||
            from.word<bool>("defaultOvertakingRules", {{"drs-rear", false}, {"straight-mode-2026", true}});
        if (out.aero.flaps->onStraights && out.aero.map)
            throw std::runtime_error(
                "profile.config.aero.rhMap: the desktop version can't open both wings of a "
                "car that has one yet");
    }
    out.differential.dials = from.flag("cockpitDiff", false);
    if (from.flag("hasErs"))
        out.hybrid = hybrid(config);
    else
        // Those of a car without a hybrid drive do nothing: `changedCar` sees to it
        config.leaveOut({"ers", "performanceModes"});
    if (const bool onGearbox = from.flag("motorOnGearbox", false); out.hybrid)
        out.hybrid->onGearbox = onGearbox;
    config.done();

    // The web's switch for the turbo in the engine's data
    if (!from.flag("turbo"))
        out.engine.turbo.reset();
    if (!out.engine.turbo)
        out.engine.moreTurbos.clear();
    out.chassis.steeringRatio = from.number("steerRatio", out.chassis.steeringRatio);
    out.fuelPerSpeed = from.maybeNumber("fuelLPerS1000Rpm");
    const bool ownFlow = from.has("fuelFlowKgS") || from.has("fuelFlowCurveKgS");
    out.fuelFlowForSpeed = from.maybeCurve("fuelFlowCurveKgS");
    out.fuelFlow = from.number("fuelFlowKgS", out.fuelFlow);
    const auto byWork = maybe(from, "fuelFromEngineWork", [](Fields& work) {
        return FuelByWork{work.number("brakeThermalEfficiency"), work.number("lowerHeatingValueMJPerKg"),
                          work.number("idleKgS")};
    });
    // A mod's own consumption goes before it
    if (!out.fuelPerSpeed && !ownFlow)
        out.fuelByWork = byWork;
    if (from.has("staticToeDeg")) {
        Fields toe = from.inside("staticToeDeg");
        out.front.usualToe = toe.number("front");
        out.rear.usualToe = toe.number("rear");
        toe.done();
    }
    // The web's `RAIL_FUEL_TRIM`, measured there
    out.fuelOnRails = out.model == "vw-scirocco-gtx"   ? 1.08
                      : out.model == "nissan-r33-jgtc" ? 0.97
                      : out.model == "nissan-r32-jtcc" ? 1.02
                      : out.model == "lc-gt3"          ? 1.05
                      : out.model == "lc-lmdh"         ? 0.85
                      : out.model == "lc25"            ? 0.98
                      : out.model == "lc26"            ? 1.14
                                                       : 1.0;
    out.electronics = need(from, "electronics", electronics);
    out.electronics.slideDial = from.flag("tcSlipAngleDial", false);
    out.electronics.enduranceAbs = from.flag("enduranceAbsMaps", false);
    Fields dials = from.inside("assistDials");
    out.pro = need(dials, "pro", aidLevels);
    out.semiPro = need(dials, "semi_pro", aidLevels);
    out.assisted = need(dials, "assisted", aidLevels);
    dials.done();
    out.autopilot = autopilot(from, out);
    // The web's road, classic and prototype cars (`PLAN_LOOK_S`)
    out.autopilot.kicksDown = !mod && (out.model == "vw-scirocco-gtx" || out.model == "nissan-r33-jgtc" ||
                                       out.model == "nissan-r32-jtcc" || out.model == "lc-lmdh");
    out.planning = maybe(from, "speedProfile", speedModel);
    out.assistGrip = from.number("padLateralMu");
    if (const auto keys = maybe(from, "keyboardSteer", keyboardSteer))
        out.keyboardSteer = *keys;
    if (from.has("tables")) {
        Fields more = from.inside("tables");
        tables(out, more);
        more.done();
    }

    out.tyreLimits.pressure = from.numbers<2>("coldPsiRange");
    out.tyreLimits.frontCamber = from.numbers<2>("frontCamberRange");
    out.tyreLimits.rearCamber = from.numbers<2>("rearCamberRange");
    out.tyreLimits.pressureTemperature = from.maybeNumber("setupPressureRefC");

    Fields packages = from.inside("aeroPackagesDeg");
    out.aeroPackages = {packages.numbers<2>("low_downforce"), packages.numbers<2>("balanced"),
                        packages.numbers<2>("high_downforce")};
    packages.done();
    from.leaveOut({"tcMinSpeedMs",
                   // For a race plan, which none of the cars here has
                   "aiPlanRimSpeedDegS"});
    from.done();
    return out;
}

// ---- What only the desktop version has

constexpr std::size_t kMostStages = 16;
constexpr double kToRadians = std::numbers::pi / 180.0;
/// More than any car's rear wheels steer (rad)
constexpr double kMostRearSteer = 15.0 * kToRadians;

ControlTables control(Fields& from, const char* name) {
    if (!from.has(name))
        return {};
    const Json& stages = from.at(name);
    if (!stages.is_array() || stages.empty() || stages.size() > kMostStages)
        throw std::runtime_error(from.where(name) + " has to be a list of 1 to " + std::to_string(kMostStages) +
                                 " tables");
    ControlTables out;
    for (const Json& one : stages) {
        Fields stage(one, from.where(name));
        ControlStage made;
        made.input = stage.word<ControlInput>("input", {{"none", ControlInput::None},
                                                        {"throttle", ControlInput::Throttle},
                                                        {"brake", ControlInput::Brake},
                                                        {"gear", ControlInput::Gear},
                                                        {"speedKmh", ControlInput::Speed},
                                                        {"rpm", ControlInput::Rpm},
                                                        {"slipRatioMax", ControlInput::MostSlipRatio},
                                                        {"slipRatioAvg", ControlInput::MeanSlipRatio},
                                                        {"latG", ControlInput::LateralG},
                                                        {"steerDeg", ControlInput::SteeringAngle},
                                                        {"oversteer", ControlInput::Oversteer},
                                                        {"frontSlipAngleMax", ControlInput::MostFrontSlip},
                                                        {"frontSlipAngleAvg", ControlInput::MeanFrontSlip},
                                                        {"rearSlipAngleMax", ControlInput::MostRearSlip},
                                                        {"rearSlipAngleAvg", ControlInput::MeanRearSlip},
                                                        {"rearSpeedRatio", ControlInput::RearSpeedRatio},
                                                        {"leftLoadShare", ControlInput::LeftLoadShare},
                                                        {"rightLoadShare", ControlInput::RightLoadShare}});
        made.multiplies = stage.word<bool>("combine", {{"add", false}, {"mult", true}});
        made.table = stage.curve("lut");
        if (std::ranges::adjacent_find(made.table, [](const CurvePoint& a, const CurvePoint& b) {
                return !(b.x > a.x);
            }) != made.table.end())
            throw std::runtime_error(stage.where("lut") + " has to rise");
        made.least = stage.number("min");
        made.most = stage.number("max");
        if (made.least > made.most)
            throw std::runtime_error(stage.where("min") + " is above max");
        made.lag = stage.number("filterS", 0.0);
        stage.done();
        out.push_back(std::move(made));
    }
    return out;
}

/// The importer's `desktop` in a mod's `physics.json`, which the web version passes over: systems of an Assetto
/// Corsa car that it has no physics for
void addDesktopParts(CarData& car, Fields& from) {
    if (from.has("toeDeg")) {
        Fields toe = from.inside("toeDeg");
        car.front.toe = toe.number("front") * kToRadians;
        car.rear.toe = toe.number("rear") * kToRadians;
        toe.done();
    }
    if (from.has("brakeLock")) {
        Fields lock = from.inside("brakeLock");
        car.differential.byBrakes = lockByBrakes(lock);
        lock.done();
    }
    car.controls.locking = control(from, "diffLockNm");
    // They set it in place of the car's own
    if (!car.controls.locking.empty())
        car.differential.preload = 0.0;
    car.controls.brakeShare = control(from, "frontBrakeShare");
    car.controls.rearSteer = control(from, "rearSteerDeg");
    if (!car.controls.rearSteer.empty())
        car.controls.rearSteer.push_back({.multiplies = true, .table = {{0.0, kToRadians}}, .least = -kMostRearSteer, .most = kMostRearSteer});
    car.controls.turningBrake = control(from, "turningBrakeNm");
    from.done();
}

// ---- Files

/// Those the desktop version has
struct OwnCar {
    std::string_view id;
    std::span<const unsigned char> file;
};
const std::array kOwnCars{OwnCar{"vw-scirocco-gtx", kScirocco},
                          OwnCar{"nissan-r33-jgtc", kSkylineR33},
                          OwnCar{"nissan-r32-jtcc", kSkylineR32},
                          OwnCar{"amg-gt3", kAmgGt3},
                          OwnCar{"lc-gt3", kLcGt3},
                          OwnCar{"lc-lmdh", kLcLmdh},
                          OwnCar{"lc25", kLc25},
                          OwnCar{"lc26", kLc26}};

Json ownProfile(std::string_view id) {
    const auto found = std::ranges::find(kOwnCars, id, &OwnCar::id);
    if (found == kOwnCars.end())
        throw std::runtime_error("No car \"" + std::string(id) + "\" in the desktop version yet");
    return Json::parse(found->file.begin(), found->file.end());
}

std::string contentsOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in.is_open() || in.bad())
        throw std::runtime_error("Can't read " + file.string());
    return text;
}

/// Stays in the mod's folder (the web's `isSafeModPath`)
bool isInside(const std::string& file) {
    const std::filesystem::path path(file);
    return !file.empty() && file.find_first_of("\\:") == file.npos &&
           // Not `is_relative`: on Windows "/x" is, and leads to the drive's own folder
           !path.has_root_path() &&
           std::ranges::none_of(path, [](const auto& part) { return part == ".." || part == "."; });
}

/// The rev lights of the car it is made on, moved with the changed car's shift point, and all lit by its
/// limiter at the latest. The web version leaves them where they are: an engine that turns slower never lights them.
/// @param usualShift where the car it is made on shifts up
void moveRevLights(CarData& car, double usualShift) {
    double scale = car.gearbox.shiftUp / usualShift;
    if (car.revLights[1] * scale > car.gearbox.limiter)
        scale = car.gearbox.limiter / car.revLights[1];
    if (scale > 0.0 && scale != 1.0)
        for (double& rpm : car.revLights)
            rpm *= scale;
}

} // namespace

namespace {

/// Upstream's envelopes for the models this version has (`tools/v4-cars-reference.ts`, physics V4 revision
/// 10)
const Json& v4Envelopes() {
    static const Json all = Json::parse(std::begin(kV4Cars), std::end(kV4Cars)).at("cars");
    return all;
}

const Json* v4EnvelopeOf(std::string_view model) {
    const Json& all = v4Envelopes();
    const auto found = all.find(std::string(model));
    return found == all.end() ? nullptr : &*found;
}

/// Upstream's `V4_TYRE_CONSTRUCTION`, for the models this version has: how a changed car's tyres are built
const char* v4TyreConstructionOf(std::string_view model) {
    if (model == "vw-scirocco-gtx")
        return "treaded";
    if (model == "lc25" || model == "lc26")
        return "f1Slick";
    return nullptr;
}

std::shared_ptr<const std::string> v4ModelRegistration(std::string_view model) {
    const Json* envelope = v4EnvelopeOf(model);
    return envelope == nullptr ? nullptr : std::make_shared<const std::string>(envelope->dump());
}

/// A changed car's, as `serializeCarConfigEnvelopeJson(vehicle, own)` writes it: the physics file's changes
/// on the model's V4 config, the model's garage with the car's own toe and differential, its fuel, how the
/// model's tyres are built, and no model id (what V4 measured of the model isn't the car's). None where the
/// changes don't fit V4's config
std::shared_ptr<const std::string> v4ChangedRegistration(std::string_view model, Json own, const Json& file) {
    const Json* envelope = v4EnvelopeOf(model);
    if (envelope == nullptr)
        return nullptr;
    own["config"] = envelope->at("config");
    std::vector<std::string> problems;
    const Json changed = patchedProfile(own, file, problems);
    if (!problems.empty())
        return nullptr;
    Json garage = envelope->at("garage");
    const Json toe = changed.value("staticToeDeg", Json::object());
    garage["static_toe_deg"] = Json::array({toe.value("front", 0.0), toe.value("rear", 0.0)});
    const auto diff = changed.find("cockpitDiff");
    garage["cockpit_diff"] = diff != changed.end() && diff->is_boolean() && diff->get<bool>();
    Json fuel = Json::object();
    for (const char* name : {"fuelLPerS1000Rpm", "fuelFlowCurveKgS", "fuelFlowKgS", "fuelFromEngineWork"})
        if (changed.contains(name) && !changed.at(name).is_null())
            fuel[name] = changed.at(name);
    Json config = changed.at("config");
    // The `desktop` part (A.2) that V4 has a place for: the toe in the garage's tables, the stability
    // control's brakes in the differential (V4 has them as upstream's own config). Its lock by a table
    // (`v4::OwnControls`) goes in the plates' preload, which is then 0 as on V3
    if (const auto parts = file.find("desktop"); parts != file.end() && parts->is_object()) {
        if (const auto toeDeg = parts->find("toeDeg"); toeDeg != parts->end())
            garage["static_toe_deg"] = Json::array({toeDeg->value("front", 0.0), toeDeg->value("rear", 0.0)});
        if (const auto lock = parts->find("brakeLock"); lock != parts->end())
            config["differential"]["brakeLock"] = *lock;
        if (parts->contains("diffLockNm"))
            config["differential"]["settings"]["preload"] = 0.0;
    }
    Json out{{"config", std::move(config)}, {"garage", std::move(garage)}, {"fuel", std::move(fuel)}};
    if (const char* construction = v4TyreConstructionOf(model))
        out["tyreConstruction"] = construction;
    return std::make_shared<const std::string>(out.dump());
}

} // namespace

bool hasOwnCar(std::string_view id) {
    return std::ranges::find(kOwnCars, id, &OwnCar::id) != kOwnCars.end();
}

CarData ownCar(std::string_view id) {
    CarData out = car(ownProfile(id));
    out.v4Registration = v4ModelRegistration(id);
    return out;
}

CarData wholeCar(std::string_view file) {
    try {
        return car(Json::parse(file));
    } catch (const Json::exception& error) {
        throw std::runtime_error(std::string("The car's file isn't JSON: ") + error.what());
    }
}

std::vector<std::string> physicsFileProblems(std::string_view id, std::string_view physics) {
    Json own = ownProfile(id);
    own.erase("tables");
    std::vector<std::string> problems;
    patchedProfile(own, Json::parse(physics), problems);
    return problems;
}

CarData changedCar(std::string_view id, std::string_view physics, BodyPlan plan) {
    Json own = ownProfile(id);
    Json tables = own.at("tables");
    // Nobody has measured the changed car, but its pace is taken for its base's
    tables["baseLimits"] = tables.at("limits");
    tables.erase("limits");
    own.erase("tables");
    std::vector<std::string> problems;
    Json profile;
    Json file;
    try {
        file = Json::parse(physics);
        profile = patchedProfile(own, file, problems);
    } catch (const Json::exception& error) {
        throw std::runtime_error(std::string("The car's physics file isn't JSON: ") + error.what());
    }
    for (const char* name : {"ers", "performanceModes"})
        if (profile.at("config").at(name) != own.at("config").at(name))
            problems.push_back(std::string("profile.config.") + name +
                               ": the desktop version can't do this yet");
    if (!problems.empty()) {
        std::string all = "The car's physics file can't be used:";
        for (const std::string& problem : problems)
            all += "\n  " + problem;
        throw std::runtime_error(all);
    }
    const double usualShift = own.at("config").at("gearbox").at("gears").at("upshift_rpm").get<double>();
    profile["tables"] = std::move(tables);
    CarData out = car(profile);
    out.v4Registration = v4ChangedRegistration(id, own, file);
    if (file.contains("desktop")) {
        Fields desktop(file.at("desktop"), "desktop");
        addDesktopParts(out, desktop);
    }
    moveRevLights(out, usualShift);
    if (!plan.empty())
        out.chassis.plan = std::move(plan);
    return out;
}

namespace {

/// A model's entry in the mod.json above it, and the mod's folder; none for a model outside a mod
/// @throws std::runtime_error when the mod.json can't be read
std::optional<std::pair<Json, std::filesystem::path>> modEntryOf(const std::filesystem::path& model) {
    const std::filesystem::path whole = std::filesystem::weakly_canonical(model);
    std::filesystem::path folder = whole.parent_path();
    while (!std::filesystem::exists(folder / "mod.json")) {
        if (folder == folder.parent_path())
            return std::nullopt;
        folder = folder.parent_path();
    }
    try {
        const Json mod = Json::parse(contentsOf(folder / "mod.json"));
        for (const Json& entry : mod.value("cars", Json::array()))
            if (entry.at("model").get<std::string>() == whole.lexically_relative(folder).generic_string())
                return std::pair{entry, folder};
    } catch (const std::exception& error) {
        throw std::runtime_error((folder / "mod.json").string() + ": " + error.what());
    }
    return std::nullopt;
}

/// Runs `read` on a mod's entry, naming the mod.json in what it throws
template <typename Read>
auto fromEntry(const std::pair<Json, std::filesystem::path>& found, Read read) {
    try {
        return read(found.first, found.second);
    } catch (const std::exception& error) {
        throw std::runtime_error((found.second / "mod.json").string() + ": " + error.what());
    }
}

} // namespace

std::optional<CarData> carOfModel(const std::filesystem::path& model) {
    const auto found = modEntryOf(model);
    if (!found)
        return std::nullopt;
    return fromEntry(
        *found, [](const Json& entry, const std::filesystem::path& folder) -> std::optional<CarData> {
            const Json mod = Json::parse(contentsOf(folder / "mod.json"));
            // A setup made for one car on this base isn't another's (the web shares them)
            const auto keepsOwnGarage = [&](CarData& car) {
                if (mod.contains("id") && entry.contains("id"))
                    car.garageKey =
                        "mod:" + mod.at("id").get<std::string>() + "/" + entry.at("id").get<std::string>();
            };
            const Json& physics = entry.at("physics");
            if (physics.is_string()) {
                // Another body on one of the game's cars: it drives as that one does, where this version has
                // it
                const auto base = physics.get<std::string>();
                if (!hasOwnCar(base))
                    return std::nullopt;
                CarData car = ownCar(base);
                if (fullGarageOffered())
                    car.garage.sheet = fullSheet(base, std::move(car.garage.sheet));
                keepsOwnGarage(car);
                return car;
            }
            BodyPlan plan;
            for (const auto& point : entry.value("bodyPlan", std::vector<std::array<double, 2>>{}))
                plan.push_back({point[0], point[1]});
            const auto file = physics.at("file").get<std::string>();
            if (!isInside(file))
                throw std::runtime_error("its physics file isn't in the mod");
            const auto base = physics.at("base").get<std::string>();
            CarData car = changedCar(base, contentsOf(folder / file), std::move(plan));
            if (fullGarageOffered())
                car.garage.sheet = fullSheet(base, std::move(car.garage.sheet));
            keepsOwnGarage(car);
            return car;
        });
}

std::optional<ModSound> modSoundOf(const std::filesystem::path& model) {
    const auto found = modEntryOf(model);
    if (!found)
        return std::nullopt;
    return fromEntry(*found, [](const Json& entry, const std::filesystem::path& folder) -> std::optional<ModSound> {
        const Json& sound = entry.value("sound", Json::object());
        if (!sound.contains("dir"))
            return std::nullopt;
        const auto dir = sound.at("dir").get<std::string>();
        if (!isInside(dir))
            throw std::runtime_error("its sound folder isn't in the mod");
        return ModSound{folder / dir, sound.at("limiterRpm").get<double>()};
    });
}

std::optional<ModCar> modCarOf(const std::filesystem::path& model) {
    const auto found = modEntryOf(model);
    if (!found)
        return std::nullopt;
    return fromEntry(*found, [](const Json& entry, const std::filesystem::path&) -> std::optional<ModCar> {
        ModCar car;
        car.title = entry.at("title").get<std::string>();
        car.classId = entry.value("classId", std::string("road"));
        const Json& physics = entry.value("physics", Json::object());
        if (physics.is_string())
            car.physicsBase = physics.get<std::string>();
        else if (physics.contains("base"))
            car.physicsBase = physics.at("base").get<std::string>();
        for (const Json& skin : entry.value("skins", Json::array()))
            car.skins.push_back({skin.at("name").get<std::string>(),
                                 skin.value("swatch", std::vector<std::string>{})});
        if (entry.contains("look"))
            car.look = carLookOf(entry.at("look").dump());
        return car;
    });
}

std::vector<SetupGroup> setupSheetOf(std::string_view json, const std::string& where) {
    const Json object = Json::parse(json);
    Fields from(object, where);
    std::vector<SetupGroup> out = objects<SetupGroup>(from, "sheet", setupGroup);
    from.done();
    return out;
}

GarageData garageTablesOf(std::string_view json, const std::string& where) {
    const Json object = Json::parse(json);
    Fields from(object, where);
    GarageData out = garage(from);
    from.done();
    return out;
}

} // namespace lcd
