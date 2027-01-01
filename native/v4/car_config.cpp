// Made by native/tools/v4-config-gen.py from upstream's lc-sim/src/config (revision 10): do not edit by hand
#include "v4/car_config.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

namespace {

using Json = nlohmann::json;

// A number: JSON's, or "Infinity", "-Infinity", "NaN" (the TS's lap energy without a cap)
void read(const Json& j, double& v) {
    if (j.is_string()) {
        const std::string& s = j.get_ref<const std::string&>();
        if (s == "Infinity")
            v = std::numeric_limits<double>::infinity();
        else if (s == "-Infinity")
            v = -std::numeric_limits<double>::infinity();
        else if (s == "NaN")
            v = std::numeric_limits<double>::quiet_NaN();
        else
            throw std::runtime_error("not a number: " + s);
        return;
    }
    v = j.get<double>();
}
void read(const Json& j, bool& v) {
    v = j.get<bool>();
}
void read(const Json& j, std::string& v) {
    v = j.get<std::string>();
}
void read(const Json& j, DrivenAxle& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "front") {
        v = DrivenAxle::Front;
        return;
    }
    if (s == "rear") {
        v = DrivenAxle::Rear;
        return;
    }
    throw std::runtime_error("not a DrivenAxle: " + s);
}
void read(const Json& j, PhysicsTyreCompound& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "PhysicsTyreCompound_F1_SuperSoft") {
        v = PhysicsTyreCompound::F1SuperSoft;
        return;
    }
    if (s == "PhysicsTyreCompound_F1_Soft") {
        v = PhysicsTyreCompound::F1Soft;
        return;
    }
    if (s == "PhysicsTyreCompound_F1_Medium") {
        v = PhysicsTyreCompound::F1Medium;
        return;
    }
    if (s == "PhysicsTyreCompound_F1_Hard") {
        v = PhysicsTyreCompound::F1Hard;
        return;
    }
    if (s == "PhysicsTyreCompound_F1_Intermediate") {
        v = PhysicsTyreCompound::F1Intermediate;
        return;
    }
    if (s == "PhysicsTyreCompound_F1_Wet") {
        v = PhysicsTyreCompound::F1Wet;
        return;
    }
    if (s == "PhysicsTyreCompound_GT3_Soft") {
        v = PhysicsTyreCompound::Gt3Soft;
        return;
    }
    if (s == "PhysicsTyreCompound_GT3_Medium") {
        v = PhysicsTyreCompound::Gt3Medium;
        return;
    }
    if (s == "PhysicsTyreCompound_GT3_Hard") {
        v = PhysicsTyreCompound::Gt3Hard;
        return;
    }
    if (s == "PhysicsTyreCompound_GT3_Intermediate") {
        v = PhysicsTyreCompound::Gt3Intermediate;
        return;
    }
    if (s == "PhysicsTyreCompound_GT3_Wet") {
        v = PhysicsTyreCompound::Gt3Wet;
        return;
    }
    if (s == "PhysicsTyreCompound_Proto_Soft") {
        v = PhysicsTyreCompound::ProtoSoft;
        return;
    }
    if (s == "PhysicsTyreCompound_Proto_Medium") {
        v = PhysicsTyreCompound::ProtoMedium;
        return;
    }
    if (s == "PhysicsTyreCompound_Proto_Hard") {
        v = PhysicsTyreCompound::ProtoHard;
        return;
    }
    if (s == "PhysicsTyreCompound_Proto_Intermediate") {
        v = PhysicsTyreCompound::ProtoIntermediate;
        return;
    }
    if (s == "PhysicsTyreCompound_Proto_Wet") {
        v = PhysicsTyreCompound::ProtoWet;
        return;
    }
    if (s == "PhysicsTyreCompound_Road_Street") {
        v = PhysicsTyreCompound::RoadStreet;
        return;
    }
    if (s == "PhysicsTyreCompound_Kart_Slick") {
        v = PhysicsTyreCompound::KartSlick;
        return;
    }
    throw std::runtime_error("not a PhysicsTyreCompound: " + s);
}
void read(const Json& j, CompoundSlot& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "supersoft") {
        v = CompoundSlot::Supersoft;
        return;
    }
    if (s == "soft") {
        v = CompoundSlot::Soft;
        return;
    }
    if (s == "medium") {
        v = CompoundSlot::Medium;
        return;
    }
    if (s == "hard") {
        v = CompoundSlot::Hard;
        return;
    }
    if (s == "intermediate") {
        v = CompoundSlot::Intermediate;
        return;
    }
    if (s == "wet") {
        v = CompoundSlot::Wet;
        return;
    }
    throw std::runtime_error("not a CompoundSlot: " + s);
}
void read(const Json& j, DiscMaterial& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "carbon-ceramic") {
        v = DiscMaterial::CarbonCeramic;
        return;
    }
    if (s == "endurance-carbon") {
        v = DiscMaterial::EnduranceCarbon;
        return;
    }
    if (s == "endurance-steel") {
        v = DiscMaterial::EnduranceSteel;
        return;
    }
    throw std::runtime_error("not a DiscMaterial: " + s);
}
void read(const Json& j, SuspensionType& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "SuspensionType_DoubleWishbone") {
        v = SuspensionType::DoubleWishbone;
        return;
    }
    if (s == "SuspensionType_DoubleWishboneCoilover") {
        v = SuspensionType::DoubleWishboneCoilover;
        return;
    }
    if (s == "SuspensionType_Strut") {
        v = SuspensionType::Strut;
        return;
    }
    if (s == "SuspensionType_Axle") {
        v = SuspensionType::Axle;
        return;
    }
    if (s == "SuspensionType_Multilink") {
        v = SuspensionType::Multilink;
        return;
    }
    if (s == "SuspensionType_MultilinkNew") {
        v = SuspensionType::MultilinkNew;
        return;
    }
    if (s == "SuspensionType_StrutMultilink") {
        v = SuspensionType::StrutMultilink;
        return;
    }
    throw std::runtime_error("not a SuspensionType: " + s);
}
void read(const Json& j, Actuation& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "pull_rod") {
        v = Actuation::PullRod;
        return;
    }
    if (s == "push_rod") {
        v = Actuation::PushRod;
        return;
    }
    throw std::runtime_error("not a Actuation: " + s);
}
void read(const Json& j, ErsRegulations& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "f1-2026") {
        v = ErsRegulations::Rules2026;
        return;
    }
    if (s == "f1-2025") {
        v = ErsRegulations::Rules2025;
        return;
    }
    throw std::runtime_error("not a ErsRegulations: " + s);
}
void read(const Json& j, ErsRunUp& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "idle") {
        v = ErsRunUp::Idle;
        return;
    }
    if (s == "fill") {
        v = ErsRunUp::Fill;
        return;
    }
    throw std::runtime_error("not a ErsRunUp: " + s);
}
void read(const Json& j, PerformanceModeName& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "PSH") {
        v = PerformanceModeName::Psh;
        return;
    }
    if (s == "RAC") {
        v = PerformanceModeName::Rac;
        return;
    }
    if (s == "BAL") {
        v = PerformanceModeName::Bal;
        return;
    }
    if (s == "LIC") {
        v = PerformanceModeName::Lic;
        return;
    }
    if (s == "CHR") {
        v = PerformanceModeName::Chr;
        return;
    }
    throw std::runtime_error("not a PerformanceModeName: " + s);
}
void read(const Json& j, GearPattern& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "motorcycle") {
        v = GearPattern::Motorcycle;
        return;
    }
    throw std::runtime_error("not a GearPattern: " + s);
}
void read(const Json& j, DifferentialType& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "LSD_Ramp") {
        v = DifferentialType::LsdRamp;
        return;
    }
    throw std::runtime_error("not a DifferentialType: " + s);
}
void read(const Json& j, DeliveryInput& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "throttle") {
        v = DeliveryInput::Throttle;
        return;
    }
    if (s == "brake") {
        v = DeliveryInput::Brake;
        return;
    }
    if (s == "gear") {
        v = DeliveryInput::Gear;
        return;
    }
    if (s == "speedKmh") {
        v = DeliveryInput::SpeedKmh;
        return;
    }
    if (s == "rpm") {
        v = DeliveryInput::Rpm;
        return;
    }
    if (s == "slipRatioMax") {
        v = DeliveryInput::SlipRatioMax;
        return;
    }
    if (s == "slipRatioAvg") {
        v = DeliveryInput::SlipRatioAvg;
        return;
    }
    if (s == "latG") {
        v = DeliveryInput::LatG;
        return;
    }
    if (s == "steer") {
        v = DeliveryInput::Steer;
        return;
    }
    if (s == "oversteer") {
        v = DeliveryInput::Oversteer;
        return;
    }
    if (s == "frontSlipAngleMax") {
        v = DeliveryInput::FrontSlipAngleMax;
        return;
    }
    if (s == "frontSlipAngleAvg") {
        v = DeliveryInput::FrontSlipAngleAvg;
        return;
    }
    if (s == "rearSlipAngleMax") {
        v = DeliveryInput::RearSlipAngleMax;
        return;
    }
    if (s == "rearSlipAngleAvg") {
        v = DeliveryInput::RearSlipAngleAvg;
        return;
    }
    if (s == "rearSpeedRatio") {
        v = DeliveryInput::RearSpeedRatio;
        return;
    }
    if (s == "none") {
        v = DeliveryInput::None;
        return;
    }
    throw std::runtime_error("not a DeliveryInput: " + s);
}
void read(const Json& j, DeliveryCombine& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "add") {
        v = DeliveryCombine::Add;
        return;
    }
    if (s == "mult") {
        v = DeliveryCombine::Mult;
        return;
    }
    throw std::runtime_error("not a DeliveryCombine: " + s);
}
void read(const Json& j, WingName& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "FRONT_WING") {
        v = WingName::FrontWing;
        return;
    }
    if (s == "VENTURI_FLOOR") {
        v = WingName::VenturiFloor;
        return;
    }
    if (s == "REAR_WING") {
        v = WingName::RearWing;
        return;
    }
    throw std::runtime_error("not a WingName: " + s);
}
void read(const Json& j, HeightRef& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "front") {
        v = HeightRef::Front;
        return;
    }
    if (s == "rear") {
        v = HeightRef::Rear;
        return;
    }
    if (s == "mean") {
        v = HeightRef::Mean;
        return;
    }
    throw std::runtime_error("not a HeightRef: " + s);
}
void read(const Json& j, TyreCurve& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "magic") {
        v = TyreCurve::Magic;
        return;
    }
    if (s == "brush") {
        v = TyreCurve::Brush;
        return;
    }
    throw std::runtime_error("not a TyreCurve: " + s);
}
void read(const Json& j, TyreShortName& v) {
    const std::string& s = j.get_ref<const std::string&>();
    if (s == "SS") {
        v = TyreShortName::Ss;
        return;
    }
    if (s == "S") {
        v = TyreShortName::S;
        return;
    }
    if (s == "M") {
        v = TyreShortName::M;
        return;
    }
    if (s == "H") {
        v = TyreShortName::H;
        return;
    }
    if (s == "I") {
        v = TyreShortName::I;
        return;
    }
    if (s == "W") {
        v = TyreShortName::W;
        return;
    }
    throw std::runtime_error("not a TyreShortName: " + s);
}
void read(const Json& j, CompoundSlots& v);
void read(const Json& j, GearSet& v);
void read(const Json& j, AeroCoolingCouplingData& v);
void read(const Json& j, ActiveAero& v);
void read(const Json& j, AeroRideHeightMap& v);
void read(const Json& j, AeroWakeCarSensitivity& v);
void read(const Json& j, ExponentialPlankData& v);
void read(const Json& j, Plank& v);
void read(const Json& j, PlankOutlinePoint& v);
void read(const Json& j, PlankOutlineData& v);
void read(const Json& j, WingDrs& v);
void read(const Json& j, WingData& v);
void read(const Json& j, AeroData& v);
void read(const Json& j, AwdCentre& v);
void read(const Json& j, DifferentialSettingsUnits& v);
void read(const Json& j, AwdData& v);
void read(const Json& j, BrakeDiscSize& v);
void read(const Json& j, BrakeDiscGeometry& v);
void read(const Json& j, BrakeMigration& v);
void read(const Json& j, DiscThickness& v);
void read(const Json& j, BrakesData& v);
void read(const Json& j, ChassisInertia& v);
void read(const Json& j, ChassisTorsionData& v);
void read(const Json& j, FuelTank& v);
void read(const Json& j, PowerSteeringData& v);
void read(const Json& j, ChassisData& v);
void read(const Json& j, ClutchData& v);
void read(const Json& j, BrakeLockStage& v);
void read(const Json& j, BrakeLock& v);
void read(const Json& j, Halfshaft& v);
void read(const Json& j, DifferentialData& v);
void read(const Json& j, EAxleBattery& v);
void read(const Json& j, EAxleData& v);
void read(const Json& j, ElectricDriveAccounting& v);
void read(const Json& j, DeliveryStage& v);
void read(const Json& j, ElectricDriveMode& v);
void read(const Json& j, ElectricDriveData& v);
void read(const Json& j, EnduranceHybridDialsData& v);
void read(const Json& j, OutputPowerCap& v);
void read(const Json& j, TorqueResponse& v);
void read(const Json& j, AntiLag& v);
void read(const Json& j, TurboData& v);
void read(const Json& j, EngineData& v);
void read(const Json& j, LiftHarvestEveryGear& v);
void read(const Json& j, MguDemandFilter& v);
void read(const Json& j, MguHData& v);
void read(const Json& j, PitLaneElectric& v);
void read(const Json& j, ErsData& v);
void read(const Json& j, DownshiftBlip& v);
void read(const Json& j, Downshift& v);
void read(const Json& j, GearShiftPoints& v);
void read(const Json& j, UpshiftClutch& v);
void read(const Json& j, GearBoxData& v);
void read(const Json& j, EnergyManagementData& v);
void read(const Json& j, PerformanceModeData& v);
void read(const Json& j, PerformanceModes& v);
void read(const Json& j, HardStop& v);
void read(const Json& j, BumpStopSettingsUnits& v);
void read(const Json& j, HeaveSpringData& v);
void read(const Json& j, SuspensionSettingUnits& v);
void read(const Json& j, AxleSuspensionData& v);
void read(const Json& j, DamperSettingsUnits& v);
void read(const Json& j, DamperControllerData& v);
void read(const Json& j, DampersController& v);
void read(const Json& j, SuspensionsData& v);
void read(const Json& j, TyreWear& v);
void read(const Json& j, TyresCamberDataPartial& v);
void read(const Json& j, TyresModelDataPartial& v);
void read(const Json& j, TyresPressureDataPartial& v);
void read(const Json& j, PressureHeat& v);
void read(const Json& j, RimGasCavityThermalDataPartial& v);
void read(const Json& j, TreadData& v);
void read(const Json& j, TyresThermalPatchDataPartial& v);
void read(const Json& j, RearOverride& v);
void read(const Json& j, TyreGeometry& v);
void read(const Json& j, TyresCamberData& v);
void read(const Json& j, TyresModelData& v);
void read(const Json& j, TyresPressureData& v);
void read(const Json& j, TyresThermalPatchData& v);
void read(const Json& j, WetTyreTraits& v);
void read(const Json& j, TyresCompoundData& v);
void read(const Json& j, CarPhysicsConfig& v);
template <typename T> void read(const Json& j, std::optional<T>& v);
template <typename T> void read(const Json& j, std::vector<T>& v);
template <typename T, std::size_t N> void read(const Json& j, std::array<T, N>& v);
template <typename K, typename T> void read(const Json& j, std::map<K, T>& v);
template <typename T> void read(const Json& j, std::optional<T>& v) {
    if (j.is_null()) {
        v.reset();
        return;
    }
    v.emplace();
    read(j, *v);
}
template <typename T> void read(const Json& j, std::vector<T>& v) {
    v.clear();
    for (const Json& x : j) {
        v.emplace_back();
        read(x, v.back());
    }
}
template <typename T, std::size_t N> void read(const Json& j, std::array<T, N>& v) {
    if (j.size() != N)
        throw std::runtime_error("a list of the wrong length");
    for (std::size_t i = 0; i < N; ++i)
        read(j[i], v[i]);
}
template <typename K, typename T> void read(const Json& j, std::map<K, T>& v) {
    v.clear();
    for (const auto& [key, x] : j.items()) {
        K k{};
        read(Json(key), k);
        read(x, v[k]);
    }
}
/// A field of an object: an optional one may be missing
template <typename T> void field(const Json& j, const char* name, T& v) {
    const auto at = j.find(name);
    if (at == j.end())
        throw std::runtime_error(std::string("missing: ") + name);
    read(*at, v);
}
template <typename T> void field(const Json& j, const char* name, std::optional<T>& v) {
    const auto at = j.find(name);
    if (at == j.end()) {
        v.reset();
        return;
    }
    read(*at, v);
}
/// No field the struct doesn't know (serde's `deny_unknown_fields`)
void known(const Json& j, std::initializer_list<const char*> names) {
    for (const auto& [key, x] : j.items()) {
        bool found = false;
        for (const char* n : names)
            found = found || key == n;
        if (!found)
            throw std::runtime_error("unknown field: " + key);
    }
}
void read(const Json& j, CompoundSlots& v) {
    known(j, {"soft", "medium", "hard", "intermediate", "wet", "supersoft"});
    field(j, "soft", v.soft);
    field(j, "medium", v.medium);
    field(j, "hard", v.hard);
    field(j, "intermediate", v.intermediate);
    field(j, "wet", v.wet);
    field(j, "supersoft", v.supersoft);
}
void read(const Json& j, GearSet& v) {
    known(j, {"label", "ratios", "reverse", "finalDrive"});
    field(j, "label", v.label);
    field(j, "ratios", v.ratios);
    field(j, "reverse", v.reverse);
    field(j, "finalDrive", v.finalDrive);
}
void read(const Json& j, AeroCoolingCouplingData& v) {
    known(j, {"brakeDuctFrontCdAPerStep", "brakeDuctFrontClAPerStep", "brakeDuctRearCdAPerStep",
              "brakeDuctRearClAPerStep", "radiatorCdAPerStep", "radiatorClAPerStep"});
    field(j, "brakeDuctFrontCdAPerStep", v.brakeDuctFrontCdAPerStep);
    field(j, "brakeDuctFrontClAPerStep", v.brakeDuctFrontClAPerStep);
    field(j, "brakeDuctRearCdAPerStep", v.brakeDuctRearCdAPerStep);
    field(j, "brakeDuctRearClAPerStep", v.brakeDuctRearClAPerStep);
    field(j, "radiatorCdAPerStep", v.radiatorCdAPerStep);
    field(j, "radiatorClAPerStep", v.radiatorClAPerStep);
}
void read(const Json& j, ActiveAero& v) {
    known(j, {"dClAFront", "dClARear", "dCdA"});
    field(j, "dClAFront", v.dClAFront);
    field(j, "dClARear", v.dClARear);
    field(j, "dCdA", v.dCdA);
}
void read(const Json& j, AeroRideHeightMap& v) {
    known(j, {"clA", "cdA", "frontPickupY", "rearPickupY", "rearRh", "frontRh", "cl", "cd", "balance",
              "rollCl", "rollCd", "rollBalance", "yawCl", "yawCd", "yawBalance", "frontDelayS", "rearDelayS",
              "dragDelayS", "activeAero"});
    field(j, "clA", v.clA);
    field(j, "cdA", v.cdA);
    field(j, "frontPickupY", v.frontPickupY);
    field(j, "rearPickupY", v.rearPickupY);
    field(j, "rearRh", v.rearRh);
    field(j, "frontRh", v.frontRh);
    field(j, "cl", v.cl);
    field(j, "cd", v.cd);
    field(j, "balance", v.balance);
    field(j, "rollCl", v.rollCl);
    field(j, "rollCd", v.rollCd);
    field(j, "rollBalance", v.rollBalance);
    field(j, "yawCl", v.yawCl);
    field(j, "yawCd", v.yawCd);
    field(j, "yawBalance", v.yawBalance);
    field(j, "frontDelayS", v.frontDelayS);
    field(j, "rearDelayS", v.rearDelayS);
    field(j, "dragDelayS", v.dragDelayS);
    field(j, "activeAero", v.activeAero);
}
void read(const Json& j, AeroWakeCarSensitivity& v) {
    known(j, {"damageDragMult", "frontLiftWakeMult", "diffuserDraftLiftMult"});
    field(j, "damageDragMult", v.damageDragMult);
    field(j, "frontLiftWakeMult", v.frontLiftWakeMult);
    field(j, "diffuserDraftLiftMult", v.diffuserDraftLiftMult);
}
void read(const Json& j, ExponentialPlankData& v) {
    known(j, {"kLinearNm", "kExpNm", "betaPerM", "dampNsPerM", "frictionMu", "initialWearMarginMm",
              "wearMmPerMJ"});
    field(j, "kLinearNm", v.kLinearNm);
    field(j, "kExpNm", v.kExpNm);
    field(j, "betaPerM", v.betaPerM);
    field(j, "dampNsPerM", v.dampNsPerM);
    field(j, "frictionMu", v.frictionMu);
    field(j, "initialWearMarginMm", v.initialWearMarginMm);
    field(j, "wearMmPerMJ", v.wearMmPerMj);
}
void read(const Json& j, Plank& v) {
    known(j, {"y", "frontZ", "rearZ"});
    field(j, "y", v.y);
    field(j, "frontZ", v.frontZ);
    field(j, "rearZ", v.rearZ);
}
void read(const Json& j, PlankOutlinePoint& v) {
    known(j, {"x", "z", "skid"});
    field(j, "x", v.x);
    field(j, "z", v.z);
    field(j, "skid", v.skid);
}
void read(const Json& j, PlankOutlineData& v) {
    known(j, {"y", "points"});
    field(j, "y", v.y);
    field(j, "points", v.points);
}
void read(const Json& j, WingDrs& v) {
    known(j, {"clMult", "cdMult"});
    field(j, "clMult", v.clMult);
    field(j, "cdMult", v.cdMult);
}
void read(const Json& j, WingData& v) {
    known(j, {"name", "area", "positionZ", "angleDeg", "heightRef", "lutAOA_CL", "lutAOA_CD", "lutGH_CL_mult",
              "lutGH_CD_mult", "drs", "lutYaw_CL_mult", "lutYaw_CD_mult", "dragY"});
    field(j, "name", v.name);
    field(j, "area", v.area);
    field(j, "positionZ", v.positionZ);
    field(j, "angleDeg", v.angleDeg);
    field(j, "heightRef", v.heightRef);
    field(j, "lutAOA_CL", v.lutAoaCl);
    field(j, "lutAOA_CD", v.lutAoaCd);
    field(j, "lutGH_CL_mult", v.lutGhClMult);
    field(j, "lutGH_CD_mult", v.lutGhCdMult);
    field(j, "drs", v.drs);
    field(j, "lutYaw_CL_mult", v.lutYawClMult);
    field(j, "lutYaw_CD_mult", v.lutYawCdMult);
    field(j, "dragY", v.dragY);
}
void read(const Json& j, AeroData& v) {
    known(j, {"front_lift",
              "rear_lift",
              "drag",
              "dragCentreY",
              "wings",
              "liftNormalToAir",
              "front_target_height",
              "rear_target_height",
              "floorOffsetY",
              "plank",
              "plankPhysics",
              "plankOutline",
              "cooling",
              "wakeSensitivity",
              "towDragMult",
              "drsTransitionS",
              "drsCloseThrottle",
              "airDensity",
              "rhMap",
              "sideForceSlopeArea",
              "sideForcePosZ"});
    field(j, "front_lift", v.frontLift);
    field(j, "rear_lift", v.rearLift);
    field(j, "drag", v.drag);
    field(j, "dragCentreY", v.dragCentreY);
    field(j, "wings", v.wings);
    field(j, "liftNormalToAir", v.liftNormalToAir);
    field(j, "front_target_height", v.frontTargetHeight);
    field(j, "rear_target_height", v.rearTargetHeight);
    field(j, "floorOffsetY", v.floorOffsetY);
    field(j, "plank", v.plank);
    field(j, "plankPhysics", v.plankPhysics);
    field(j, "plankOutline", v.plankOutline);
    field(j, "cooling", v.cooling);
    field(j, "wakeSensitivity", v.wakeSensitivity);
    field(j, "towDragMult", v.towDragMult);
    field(j, "drsTransitionS", v.drsTransitionS);
    field(j, "drsCloseThrottle", v.drsCloseThrottle);
    field(j, "airDensity", v.airDensity);
    field(j, "rhMap", v.rhMap);
    field(j, "sideForceSlopeArea", v.sideForceSlopeArea);
    field(j, "sideForcePosZ", v.sideForcePosZ);
}
void read(const Json& j, AwdCentre& v) {
    known(j, {"rampNmPerRadS", "maxTorqueNm", "maxTorqueByGear", "overrunTorqueNm"});
    field(j, "rampNmPerRadS", v.rampNmPerRadS);
    field(j, "maxTorqueNm", v.maxTorqueNm);
    field(j, "maxTorqueByGear", v.maxTorqueByGear);
    field(j, "overrunTorqueNm", v.overrunTorqueNm);
}
void read(const Json& j, DifferentialSettingsUnits& v) {
    known(j, {"power", "coast", "preload", "friction_faces", "power_ramp_deg", "coast_ramp_deg"});
    field(j, "power", v.power);
    field(j, "coast", v.coast);
    field(j, "preload", v.preload);
    field(j, "friction_faces", v.frictionFaces);
    field(j, "power_ramp_deg", v.powerRampDeg);
    field(j, "coast_ramp_deg", v.coastRampDeg);
}
void read(const Json& j, AwdData& v) {
    known(j, {"centre", "secondaryDiff"});
    field(j, "centre", v.centre);
    field(j, "secondaryDiff", v.secondaryDiff);
}
void read(const Json& j, BrakeDiscSize& v) {
    known(j, {"diameterMm", "thicknessMm", "vented", "duct"});
    field(j, "diameterMm", v.diameterMm);
    field(j, "thicknessMm", v.thicknessMm);
    field(j, "vented", v.vented);
    field(j, "duct", v.duct);
}
void read(const Json& j, BrakeDiscGeometry& v) {
    known(j, {"front", "rear"});
    field(j, "front", v.front);
    field(j, "rear", v.rear);
}
void read(const Json& j, BrakeMigration& v) {
    known(j, {"amount", "rampStart", "exponent"});
    field(j, "amount", v.amount);
    field(j, "rampStart", v.rampStart);
    field(j, "exponent", v.exponent);
}
void read(const Json& j, DiscThickness& v) {
    known(j, {"front", "rear"});
    field(j, "front", v.front);
    field(j, "rear", v.rear);
}
void read(const Json& j, BrakesData& v) {
    known(j, {"maxTorqueNm", "brakeByWire", "front_bias", "handbrakeTorqueNm", "ebbStep", "discMaterial",
              "padMuCurve", "discStartTempC", "garageDiscTempC", "discThicknessMm", "rearDuctShare",
              "ductShare", "discGeometry", "migration"});
    field(j, "maxTorqueNm", v.maxTorqueNm);
    field(j, "brakeByWire", v.brakeByWire);
    field(j, "front_bias", v.frontBias);
    field(j, "handbrakeTorqueNm", v.handbrakeTorqueNm);
    field(j, "ebbStep", v.ebbStep);
    field(j, "discMaterial", v.discMaterial);
    field(j, "padMuCurve", v.padMuCurve);
    field(j, "discStartTempC", v.discStartTempC);
    field(j, "garageDiscTempC", v.garageDiscTempC);
    field(j, "discThicknessMm", v.discThicknessMm);
    field(j, "rearDuctShare", v.rearDuctShare);
    field(j, "ductShare", v.ductShare);
    field(j, "discGeometry", v.discGeometry);
    field(j, "migration", v.migration);
}
void read(const Json& j, ChassisInertia& v) {
    known(j, {"pitch", "roll", "yaw"});
    field(j, "pitch", v.pitch);
    field(j, "roll", v.roll);
    field(j, "yaw", v.yaw);
}
void read(const Json& j, ChassisTorsionData& v) {
    known(j, {"torsionalStiffnessNmPerDeg", "torsionalDampingNmsPerDeg", "frontRollInertiaShare",
              "maxTwistDeg"});
    field(j, "torsionalStiffnessNmPerDeg", v.torsionalStiffnessNmPerDeg);
    field(j, "torsionalDampingNmsPerDeg", v.torsionalDampingNmsPerDeg);
    field(j, "frontRollInertiaShare", v.frontRollInertiaShare);
    field(j, "maxTwistDeg", v.maxTwistDeg);
}
void read(const Json& j, FuelTank& v) {
    known(j, {"y", "z"});
    field(j, "y", v.y);
    field(j, "z", v.z);
}
void read(const Json& j, PowerSteeringData& v) {
    known(j, {"steeringRatio", "deadbandNm", "rampNm", "maxRatio", "speedFadeMs"});
    field(j, "steeringRatio", v.steeringRatio);
    field(j, "deadbandNm", v.deadbandNm);
    field(j, "rampNm", v.rampNm);
    field(j, "maxRatio", v.maxRatio);
    field(j, "speedFadeMs", v.speedFadeMs);
}
void read(const Json& j, ChassisData& v) {
    known(j, {"totalMassKg",       "frontWeightFraction",
              "wheelbase",         "trackWidthFront",
              "trackWidthRear",    "cgHeight",
              "inertia",           "unsprungMassFront",
              "unsprungMassRear",  "fuelTank",
              "wheelInertiaFront", "wheelInertiaRear",
              "maxRoadWheelDeg",   "ffbMechanicalTrailM",
              "ffbReferenceNm",    "steerComplianceDegPerKN",
              "powerSteering",     "bodyPlan",
              "chassisTorsion",    "unsprungInertiaAtHubs"});
    field(j, "totalMassKg", v.totalMassKg);
    field(j, "frontWeightFraction", v.frontWeightFraction);
    field(j, "wheelbase", v.wheelbase);
    field(j, "trackWidthFront", v.trackWidthFront);
    field(j, "trackWidthRear", v.trackWidthRear);
    field(j, "cgHeight", v.cgHeight);
    field(j, "inertia", v.inertia);
    field(j, "unsprungMassFront", v.unsprungMassFront);
    field(j, "unsprungMassRear", v.unsprungMassRear);
    field(j, "fuelTank", v.fuelTank);
    field(j, "wheelInertiaFront", v.wheelInertiaFront);
    field(j, "wheelInertiaRear", v.wheelInertiaRear);
    field(j, "maxRoadWheelDeg", v.maxRoadWheelDeg);
    field(j, "ffbMechanicalTrailM", v.ffbMechanicalTrailM);
    field(j, "ffbReferenceNm", v.ffbReferenceNm);
    field(j, "steerComplianceDegPerKN", v.steerComplianceDegPerKn);
    field(j, "powerSteering", v.powerSteering);
    field(j, "bodyPlan", v.bodyPlan);
    field(j, "chassisTorsion", v.chassisTorsion);
    field(j, "unsprungInertiaAtHubs", v.unsprungInertiaAtHubs);
}
void read(const Json& j, ClutchData& v) {
    known(j, {"maxTorqueNm", "biteRpm", "lockRpm", "launchRpm", "antiStall"});
    field(j, "maxTorqueNm", v.maxTorqueNm);
    field(j, "biteRpm", v.biteRpm);
    field(j, "lockRpm", v.lockRpm);
    field(j, "launchRpm", v.launchRpm);
    field(j, "antiStall", v.antiStall);
}
void read(const Json& j, BrakeLockStage& v) {
    known(j, {"torqueNm", "deadZone", "fullSpin"});
    field(j, "torqueNm", v.torqueNm);
    field(j, "deadZone", v.deadZone);
    field(j, "fullSpin", v.fullSpin);
}
void read(const Json& j, BrakeLock& v) {
    known(j, {"power", "coast"});
    field(j, "power", v.power);
    field(j, "coast", v.coast);
}
void read(const Json& j, Halfshaft& v) {
    known(j, {"stiffnessNmPerRad", "dampingNmsPerRad"});
    field(j, "stiffnessNmPerRad", v.stiffnessNmPerRad);
    field(j, "dampingNmsPerRad", v.dampingNmsPerRad);
}
void read(const Json& j, DifferentialData& v) {
    known(j, {"type", "settings", "halfshaft", "brakeLock", "coastBraking", "threePhase", "diffEntryLevel",
              "diffMidLevel", "diffExitLevel", "hiSpdSwitchKmh"});
    field(j, "type", v.kind);
    field(j, "settings", v.settings);
    field(j, "halfshaft", v.halfshaft);
    field(j, "brakeLock", v.brakeLock);
    field(j, "coastBraking", v.coastBraking);
    field(j, "threePhase", v.threePhase);
    field(j, "diffEntryLevel", v.diffEntryLevel);
    field(j, "diffMidLevel", v.diffMidLevel);
    field(j, "diffExitLevel", v.diffExitLevel);
    field(j, "hiSpdSwitchKmh", v.hiSpdSwitchKmh);
}
void read(const Json& j, EAxleBattery& v) {
    known(j, {"dischargeS", "engineChargeW"});
    field(j, "dischargeS", v.dischargeS);
    field(j, "engineChargeW", v.engineChargeW);
}
void read(const Json& j, EAxleData& v) {
    known(j, {"torqueLut", "battery", "vectoring"});
    field(j, "torqueLut", v.torqueLut);
    field(j, "battery", v.battery);
    field(j, "vectoring", v.vectoring);
}
void read(const Json& j, ElectricDriveAccounting& v) {
    known(j, {"crankDischargeS", "axleDischargeS", "chargePerJ", "recovery", "brakeRearCorrectionNm",
              "heatChargePerS", "buttonOverride", "brakeChargeOnly", "aiButton"});
    field(j, "crankDischargeS", v.crankDischargeS);
    field(j, "axleDischargeS", v.axleDischargeS);
    field(j, "chargePerJ", v.chargePerJ);
    field(j, "recovery", v.recovery);
    field(j, "brakeRearCorrectionNm", v.brakeRearCorrectionNm);
    field(j, "heatChargePerS", v.heatChargePerS);
    field(j, "buttonOverride", v.buttonOverride);
    field(j, "brakeChargeOnly", v.brakeChargeOnly);
    field(j, "aiButton", v.aiButton);
}
void read(const Json& j, DeliveryStage& v) {
    known(j, {"input", "combine", "lut", "min", "max", "filterS"});
    field(j, "input", v.input);
    field(j, "combine", v.combine);
    field(j, "lut", v.lut);
    field(j, "min", v.min);
    field(j, "max", v.max);
    field(j, "filterS", v.filterS);
}
void read(const Json& j, ElectricDriveMode& v) {
    known(j, {"name", "crank", "axle", "engineChargeW", "holdCharge"});
    field(j, "name", v.name);
    field(j, "crank", v.crank);
    field(j, "axle", v.axle);
    field(j, "engineChargeW", v.engineChargeW);
    field(j, "holdCharge", v.holdCharge);
}
void read(const Json& j, ElectricDriveData& v) {
    known(j, {"modes", "defaultMode", "deployPerLapJ", "electricOnly", "regenMaxG", "accounting"});
    field(j, "modes", v.modes);
    field(j, "defaultMode", v.defaultMode);
    field(j, "deployPerLapJ", v.deployPerLapJ);
    field(j, "electricOnly", v.electricOnly);
    field(j, "regenMaxG", v.regenMaxG);
    field(j, "accounting", v.accounting);
}
void read(const Json& j, EnduranceHybridDialsData& v) {
    known(j, {"deployStepsKw", "defaultDeployIndex", "regenStepsKw", "defaultRegenIndex", "minDeploySpeedKmh",
              "socTarget"});
    field(j, "deployStepsKw", v.deployStepsKw);
    field(j, "defaultDeployIndex", v.defaultDeployIndex);
    field(j, "regenStepsKw", v.regenStepsKw);
    field(j, "defaultRegenIndex", v.defaultRegenIndex);
    field(j, "minDeploySpeedKmh", v.minDeploySpeedKmh);
    field(j, "socTarget", v.socTarget);
}
void read(const Json& j, OutputPowerCap& v) {
    known(j, {"curve", "vsSpeedKmh"});
    field(j, "curve", v.curve);
    field(j, "vsSpeedKmh", v.vsSpeedKmh);
}
void read(const Json& j, TorqueResponse& v) {
    known(j, {"rise", "fall"});
    field(j, "rise", v.rise);
    field(j, "fall", v.fall);
}
void read(const Json& j, AntiLag& v) {
    known(j, {"boost", "belowPlate", "minRpm"});
    field(j, "boost", v.boost);
    field(j, "belowPlate", v.belowPlate);
    field(j, "minRpm", v.minRpm);
}
void read(const Json& j, TurboData& v) {
    known(j, {"maxBoost", "referenceRpm", "gamma", "spoolUpS", "spoolRefRpm", "spoolDownS",
              "displayMaxBoostBar", "throttleInBoostLaw", "gasCurve", "antiLag"});
    field(j, "maxBoost", v.maxBoost);
    field(j, "referenceRpm", v.referenceRpm);
    field(j, "gamma", v.gamma);
    field(j, "spoolUpS", v.spoolUpS);
    field(j, "spoolRefRpm", v.spoolRefRpm);
    field(j, "spoolDownS", v.spoolDownS);
    field(j, "displayMaxBoostBar", v.displayMaxBoostBar);
    field(j, "throttleInBoostLaw", v.throttleInBoostLaw);
    field(j, "gasCurve", v.gasCurve);
    field(j, "antiLag", v.antiLag);
}
void read(const Json& j, EngineData& v) {
    known(j, {"powerCurve", "coastCurve", "throttleResponseCurve", "torqueResponseS", "wetPedalMap", "turbo",
              "extraTurbos", "outputPowerCap", "ramAirGainPerKPa", "torqueByGear", "idleRpm", "inertia",
              "limiterCutS", "airDensitySensitivity"});
    field(j, "powerCurve", v.powerCurve);
    field(j, "coastCurve", v.coastCurve);
    field(j, "throttleResponseCurve", v.throttleResponseCurve);
    field(j, "torqueResponseS", v.torqueResponseS);
    field(j, "wetPedalMap", v.wetPedalMap);
    field(j, "turbo", v.turbo);
    field(j, "extraTurbos", v.extraTurbos);
    field(j, "outputPowerCap", v.outputPowerCap);
    field(j, "ramAirGainPerKPa", v.ramAirGainPerKpa);
    field(j, "torqueByGear", v.torqueByGear);
    field(j, "idleRpm", v.idleRpm);
    field(j, "inertia", v.inertia);
    field(j, "limiterCutS", v.limiterCutS);
    field(j, "airDensitySensitivity", v.airDensitySensitivity);
}
void read(const Json& j, LiftHarvestEveryGear& v) {
    known(j, {"maxAxleTorqueNm"});
    field(j, "maxAxleTorqueNm", v.maxAxleTorqueNm);
}
void read(const Json& j, MguDemandFilter& v) {
    known(j, {"maxHz", "belowKmh"});
    field(j, "maxHz", v.maxHz);
    field(j, "belowKmh", v.belowKmh);
}
void read(const Json& j, MguHData& v) {
    known(j, {"maxHarvestW", "harvestCurve", "motorMaxW", "spoolUpS", "liftFloorBoostFraction"});
    field(j, "maxHarvestW", v.maxHarvestW);
    field(j, "harvestCurve", v.harvestCurve);
    field(j, "motorMaxW", v.motorMaxW);
    field(j, "spoolUpS", v.spoolUpS);
    field(j, "liftFloorBoostFraction", v.liftFloorBoostFraction);
}
void read(const Json& j, PitLaneElectric& v) {
    known(j, {"cruiseKmh", "cruiseS", "maxKmh", "minSoc"});
    field(j, "cruiseKmh", v.cruiseKmh);
    field(j, "cruiseS", v.cruiseS);
    field(j, "maxKmh", v.maxKmh);
    field(j, "minSoc", v.minSoc);
}
void read(const Json& j, ErsData& v) {
    known(j, {"torqueLut", "coastLut", "ERS_MAX_DEPLOY", "maxHarvestW", "ERS_MAX_CHARGE", "deployPerLapJ",
              "harvestPerLapJ", "deployEfficiency", "harvestEfficiency", "liftThrottle",
              "topGearLiftHarvestW", "liftHarvestEveryGear", "deployVsGear", "regulations", "runUp", "mguH",
              "standingStartLockoutKmh", "mguDemandFilter", "pitLaneElectric"});
    field(j, "torqueLut", v.torqueLut);
    field(j, "coastLut", v.coastLut);
    field(j, "ERS_MAX_DEPLOY", v.ersMaxDeploy);
    field(j, "maxHarvestW", v.maxHarvestW);
    field(j, "ERS_MAX_CHARGE", v.ersMaxCharge);
    field(j, "deployPerLapJ", v.deployPerLapJ);
    field(j, "harvestPerLapJ", v.harvestPerLapJ);
    field(j, "deployEfficiency", v.deployEfficiency);
    field(j, "harvestEfficiency", v.harvestEfficiency);
    field(j, "liftThrottle", v.liftThrottle);
    field(j, "topGearLiftHarvestW", v.topGearLiftHarvestW);
    field(j, "liftHarvestEveryGear", v.liftHarvestEveryGear);
    field(j, "deployVsGear", v.deployVsGear);
    field(j, "regulations", v.regulations);
    field(j, "runUp", v.runUp);
    field(j, "mguH", v.mguH);
    field(j, "standingStartLockoutKmh", v.standingStartLockoutKmh);
    field(j, "mguDemandFilter", v.mguDemandFilter);
    field(j, "pitLaneElectric", v.pitLaneElectric);
}
void read(const Json& j, DownshiftBlip& v) {
    known(j, {"level", "riseS"});
    field(j, "level", v.level);
    field(j, "riseS", v.riseS);
}
void read(const Json& j, Downshift& v) {
    known(j, {"neutralS", "clutchReleaseS", "clutchHomeS", "blip", "overRevRpm"});
    field(j, "neutralS", v.neutralS);
    field(j, "clutchReleaseS", v.clutchReleaseS);
    field(j, "clutchHomeS", v.clutchHomeS);
    field(j, "blip", v.blip);
    field(j, "overRevRpm", v.overRevRpm);
}
void read(const Json& j, GearShiftPoints& v) {
    known(j, {"redline_rpm", "upshift_rpm", "downshift_rpm", "brake_downshift_rpm", "spin_upshift"});
    field(j, "redline_rpm", v.redlineRpm);
    field(j, "upshift_rpm", v.upshiftRpm);
    field(j, "downshift_rpm", v.downshiftRpm);
    field(j, "brake_downshift_rpm", v.brakeDownshiftRpm);
    field(j, "spin_upshift", v.spinUpshift);
}
void read(const Json& j, UpshiftClutch& v) {
    known(j, {"releaseS", "homeS"});
    field(j, "releaseS", v.releaseS);
    field(j, "homeS", v.homeS);
}
void read(const Json& j, GearBoxData& v) {
    known(j, {"ratios", "reverse", "finalDrive", "shiftTimeS", "downshiftTimeS", "shiftTorqueFraction",
              "upshiftCutS", "upshiftNeutralS", "upshiftClutch", "upshiftCutLift", "downshift", "pattern",
              "efficiency", "gears"});
    field(j, "ratios", v.ratios);
    field(j, "reverse", v.reverse);
    field(j, "finalDrive", v.finalDrive);
    field(j, "shiftTimeS", v.shiftTimeS);
    field(j, "downshiftTimeS", v.downshiftTimeS);
    field(j, "shiftTorqueFraction", v.shiftTorqueFraction);
    field(j, "upshiftCutS", v.upshiftCutS);
    field(j, "upshiftNeutralS", v.upshiftNeutralS);
    field(j, "upshiftClutch", v.upshiftClutch);
    field(j, "upshiftCutLift", v.upshiftCutLift);
    field(j, "downshift", v.downshift);
    field(j, "pattern", v.pattern);
    field(j, "efficiency", v.efficiency);
    field(j, "gears", v.gears);
}
void read(const Json& j, EnergyManagementData& v) {
    known(j, {"deployAboveSPerMJ", "superclipBelowSPerMJ"});
    field(j, "deployAboveSPerMJ", v.deployAboveSPerMj);
    field(j, "superclipBelowSPerMJ", v.superclipBelowSPerMj);
}
void read(const Json& j, PerformanceModeData& v) {
    known(j, {"performance_mode_name", "deployFraction", "deployVsSpeed", "socFloor", "brakeHarvestScale",
              "liftHarvestScale", "topGearClipHarvestW", "partThrottleHarvestW", "energyManagement",
              "coastTorqueScale", "ebbOffset"});
    field(j, "performance_mode_name", v.performanceModeName);
    field(j, "deployFraction", v.deployFraction);
    field(j, "deployVsSpeed", v.deployVsSpeed);
    field(j, "socFloor", v.socFloor);
    field(j, "brakeHarvestScale", v.brakeHarvestScale);
    field(j, "liftHarvestScale", v.liftHarvestScale);
    field(j, "topGearClipHarvestW", v.topGearClipHarvestW);
    field(j, "partThrottleHarvestW", v.partThrottleHarvestW);
    field(j, "energyManagement", v.energyManagement);
    field(j, "coastTorqueScale", v.coastTorqueScale);
    field(j, "ebbOffset", v.ebbOffset);
}
void read(const Json& j, PerformanceModes& v) {
    known(j, {"PSH", "RAC", "BAL", "LIC", "CHR"});
    field(j, "PSH", v.psh);
    field(j, "RAC", v.rac);
    field(j, "BAL", v.bal);
    field(j, "LIC", v.lic);
    field(j, "CHR", v.chr);
}
void read(const Json& j, HardStop& v) {
    known(j, {"range", "rate"});
    field(j, "range", v.range);
    field(j, "rate", v.rate);
}
void read(const Json& j, BumpStopSettingsUnits& v) {
    known(j, {"range", "rate", "progression", "hardStop", "packerGap", "damper", "risingDamper",
              "reboundElasticShare", "reboundDamperShare"});
    field(j, "range", v.range);
    field(j, "rate", v.rate);
    field(j, "progression", v.progression);
    field(j, "hardStop", v.hardStop);
    field(j, "packerGap", v.packerGap);
    field(j, "damper", v.damper);
    field(j, "risingDamper", v.risingDamper);
    field(j, "reboundElasticShare", v.reboundElasticShare);
    field(j, "reboundDamperShare", v.reboundDamperShare);
}
void read(const Json& j, HeaveSpringData& v) {
    known(j, {"rate", "gap", "packerGap", "packerRate", "progressiveRate"});
    field(j, "rate", v.rate);
    field(j, "gap", v.gap);
    field(j, "packerGap", v.packerGap);
    field(j, "packerRate", v.packerRate);
    field(j, "progressiveRate", v.progressiveRate);
}
void read(const Json& j, SuspensionSettingUnits& v) {
    known(j, {"wheel_rate", "helper_rate", "helper_range", "progressiveRate"});
    field(j, "wheel_rate", v.wheelRate);
    field(j, "helper_rate", v.helperRate);
    field(j, "helper_range", v.helperRange);
    field(j, "progressiveRate", v.progressiveRate);
}
void read(const Json& j, AxleSuspensionData& v) {
    known(j, {"type", "actuation", "staticCamber", "camberGainKinematic", "springs", "heave", "bumpStop",
              "droopTravel", "rollCentreHeight", "arb", "allowNoArb", "rockerProgressivityPerM",
              "steerJacking", "hardpoints", "camberComplianceDegPerKN", "latToeComplianceDegPerKN",
              "longToeComplianceDegPerKN"});
    field(j, "type", v.kind);
    field(j, "actuation", v.actuation);
    field(j, "staticCamber", v.staticCamber);
    field(j, "camberGainKinematic", v.camberGainKinematic);
    field(j, "springs", v.springs);
    field(j, "heave", v.heave);
    field(j, "bumpStop", v.bumpStop);
    field(j, "droopTravel", v.droopTravel);
    field(j, "rollCentreHeight", v.rollCentreHeight);
    field(j, "arb", v.arb);
    field(j, "allowNoArb", v.allowNoArb);
    field(j, "rockerProgressivityPerM", v.rockerProgressivityPerM);
    field(j, "steerJacking", v.steerJacking);
    field(j, "hardpoints", v.hardpoints);
    field(j, "camberComplianceDegPerKN", v.camberComplianceDegPerKn);
    field(j, "latToeComplianceDegPerKN", v.latToeComplianceDegPerKn);
    field(j, "longToeComplianceDegPerKN", v.longToeComplianceDegPerKn);
}
void read(const Json& j, DamperSettingsUnits& v) {
    known(j, {"slow_bump", "fast_bump", "slow_rebound", "fast_rebound"});
    field(j, "slow_bump", v.slowBump);
    field(j, "fast_bump", v.fastBump);
    field(j, "slow_rebound", v.slowRebound);
    field(j, "fast_rebound", v.fastRebound);
}
void read(const Json& j, DamperControllerData& v) {
    known(j, {"base", "heave", "roll", "pitch", "fastThresholdMs", "fastReboundThresholdMs",
              "heaveFastThresholdMs", "heaveFastReboundThresholdMs"});
    field(j, "base", v.base);
    field(j, "heave", v.heave);
    field(j, "roll", v.roll);
    field(j, "pitch", v.pitch);
    field(j, "fastThresholdMs", v.fastThresholdMs);
    field(j, "fastReboundThresholdMs", v.fastReboundThresholdMs);
    field(j, "heaveFastThresholdMs", v.heaveFastThresholdMs);
    field(j, "heaveFastReboundThresholdMs", v.heaveFastReboundThresholdMs);
}
void read(const Json& j, DampersController& v) {
    known(j, {"front", "rear"});
    field(j, "front", v.front);
    field(j, "rear", v.rear);
}
void read(const Json& j, SuspensionsData& v) {
    known(j, {"front", "rear", "dampers_controller"});
    field(j, "front", v.front);
    field(j, "rear", v.rear);
    field(j, "dampers_controller", v.dampersController);
}
void read(const Json& j, TyreWear& v) {
    known(j, {"curve", "loadScaled", "loadRefN"});
    field(j, "curve", v.curve);
    field(j, "loadScaled", v.loadScaled);
    field(j, "loadRefN", v.loadRefN);
}
void read(const Json& j, TyresCamberDataPartial& v) {
    known(j, {"camberGain", "contact_camber_c1", "contact_camber_c2", "dcamber0", "dcamber1", "dcamberLut",
              "dcamber0_x", "dcamber1_x"});
    field(j, "camberGain", v.camberGain);
    field(j, "contact_camber_c1", v.contactCamberC1);
    field(j, "contact_camber_c2", v.contactCamberC2);
    field(j, "dcamber0", v.dcamber0);
    field(j, "dcamber1", v.dcamber1);
    field(j, "dcamberLut", v.dcamberLut);
    field(j, "dcamber0_x", v.dcamber0X);
    field(j, "dcamber1_x", v.dcamber1X);
}
void read(const Json& j, TyresModelDataPartial& v) {
    known(j, {"Dy0",
              "Dx0",
              "lsExpY",
              "lsExpX",
              "Fz0",
              "friction_limit_angle",
              "pKy2",
              "slip_ratio_limit",
              "new_combined",
              "fx_shift_SA",
              "fx_scale_SA",
              "fy_shift_SR",
              "fy_scale_SR",
              "use_slip_falloff",
              "falloff_level",
              "falloff_slope",
              "relaxationLengthX",
              "relaxationLengthY",
              "rollingResistance",
              "rollingResistanceSpeedSq",
              "rollingResistanceSlipGain",
              "rollingResistanceSlipMax",
              "verticalDamping",
              "trailShare",
              "dyCurve",
              "dxCurve",
              "curve",
              "curveFullness",
              "peakSlipLoadGain",
              "peakSlipLoadRefN",
              "peakSlipPressureGain",
              "combinedExponent",
              "longStiffnessMult",
              "speedSensitivity",
              "brakeDxMod"});
    field(j, "Dy0", v.dy0);
    field(j, "Dx0", v.dx0);
    field(j, "lsExpY", v.lsExpY);
    field(j, "lsExpX", v.lsExpX);
    field(j, "Fz0", v.fz0);
    field(j, "friction_limit_angle", v.frictionLimitAngle);
    field(j, "pKy2", v.pKy2);
    field(j, "slip_ratio_limit", v.slipRatioLimit);
    field(j, "new_combined", v.newCombined);
    field(j, "fx_shift_SA", v.fxShiftSa);
    field(j, "fx_scale_SA", v.fxScaleSa);
    field(j, "fy_shift_SR", v.fyShiftSr);
    field(j, "fy_scale_SR", v.fyScaleSr);
    field(j, "use_slip_falloff", v.useSlipFalloff);
    field(j, "falloff_level", v.falloffLevel);
    field(j, "falloff_slope", v.falloffSlope);
    field(j, "relaxationLengthX", v.relaxationLengthX);
    field(j, "relaxationLengthY", v.relaxationLengthY);
    field(j, "rollingResistance", v.rollingResistance);
    field(j, "rollingResistanceSpeedSq", v.rollingResistanceSpeedSq);
    field(j, "rollingResistanceSlipGain", v.rollingResistanceSlipGain);
    field(j, "rollingResistanceSlipMax", v.rollingResistanceSlipMax);
    field(j, "verticalDamping", v.verticalDamping);
    field(j, "trailShare", v.trailShare);
    field(j, "dyCurve", v.dyCurve);
    field(j, "dxCurve", v.dxCurve);
    field(j, "curve", v.curve);
    field(j, "curveFullness", v.curveFullness);
    field(j, "peakSlipLoadGain", v.peakSlipLoadGain);
    field(j, "peakSlipLoadRefN", v.peakSlipLoadRefN);
    field(j, "peakSlipPressureGain", v.peakSlipPressureGain);
    field(j, "combinedExponent", v.combinedExponent);
    field(j, "longStiffnessMult", v.longStiffnessMult);
    field(j, "speedSensitivity", v.speedSensitivity);
    field(j, "brakeDxMod", v.brakeDxMod);
}
void read(const Json& j, TyresPressureDataPartial& v) {
    known(j, {"optimalPsi", "setPsi", "pressureSpringCurve", "pressureRollingGain", "pressureGripSensitivity",
              "pressureGripLossPerPsi", "coldRefC", "blanketC"});
    field(j, "optimalPsi", v.optimalPsi);
    field(j, "setPsi", v.setPsi);
    field(j, "pressureSpringCurve", v.pressureSpringCurve);
    field(j, "pressureRollingGain", v.pressureRollingGain);
    field(j, "pressureGripSensitivity", v.pressureGripSensitivity);
    field(j, "pressureGripLossPerPsi", v.pressureGripLossPerPsi);
    field(j, "coldRefC", v.coldRefC);
    field(j, "blanketC", v.blanketC);
}
void read(const Json& j, PressureHeat& v) {
    known(j, {"slipGain", "crownGain"});
    field(j, "slipGain", v.slipGain);
    field(j, "crownGain", v.crownGain);
}
void read(const Json& j, RimGasCavityThermalDataPartial& v) {
    known(j, {"rimHeatCapacityJK", "rimBrakeOverlapAreaM2", "discToRimEmissivity", "discToRimConvectionWK",
              "rimToAmbientConvectionWK", "rimToGasConductanceWK", "carcassToGasConductanceWK",
              "gasHeatCapacityJK", "carcassVolumeStretchPerPsi"});
    field(j, "rimHeatCapacityJK", v.rimHeatCapacityJk);
    field(j, "rimBrakeOverlapAreaM2", v.rimBrakeOverlapAreaM2);
    field(j, "discToRimEmissivity", v.discToRimEmissivity);
    field(j, "discToRimConvectionWK", v.discToRimConvectionWk);
    field(j, "rimToAmbientConvectionWK", v.rimToAmbientConvectionWk);
    field(j, "rimToGasConductanceWK", v.rimToGasConductanceWk);
    field(j, "carcassToGasConductanceWK", v.carcassToGasConductanceWk);
    field(j, "gasHeatCapacityJK", v.gasHeatCapacityJk);
    field(j, "carcassVolumeStretchPerPsi", v.carcassVolumeStretchPerPsi);
}
void read(const Json& j, TreadData& v) {
    known(j, {"grainGain", "grainGamma", "blisterGain", "blisterGamma", "wearOffWithSlip"});
    field(j, "grainGain", v.grainGain);
    field(j, "grainGamma", v.grainGamma);
    field(j, "blisterGain", v.blisterGain);
    field(j, "blisterGamma", v.blisterGamma);
    field(j, "wearOffWithSlip", v.wearOffWithSlip);
}
void read(const Json& j, TyresThermalPatchDataPartial& v) {
    known(j, {"thermalPerformanceCurve",
              "v4ThermalPerformanceCurve",
              "optimalTempC",
              "surfaceHeatCapacity",
              "coreHeatCapacity",
              "slipHeatShare",
              "hysteresis",
              "surfaceToCore",
              "surfaceCooling",
              "coreCooling",
              "slipHeatAtPeak",
              "surfaceHysteresis",
              "roadConductance",
              "stripCamberShift",
              "thermalVerticalK",
              "thermalVerticalRefC",
              "tread",
              "pressureHeat",
              "subsurfaceHeatCapacity",
              "surfaceToSubsurfaceTransfer",
              "subsurfaceToCoreTransfer",
              "frictionHeatToSubsurface",
              "rollingHeatToSubsurface",
              "dryOverheatSensitivity",
              "rimGas",
              "heatHistoryLoss"});
    field(j, "thermalPerformanceCurve", v.thermalPerformanceCurve);
    field(j, "v4ThermalPerformanceCurve", v.v4ThermalPerformanceCurve);
    field(j, "optimalTempC", v.optimalTempC);
    field(j, "surfaceHeatCapacity", v.surfaceHeatCapacity);
    field(j, "coreHeatCapacity", v.coreHeatCapacity);
    field(j, "slipHeatShare", v.slipHeatShare);
    field(j, "hysteresis", v.hysteresis);
    field(j, "surfaceToCore", v.surfaceToCore);
    field(j, "surfaceCooling", v.surfaceCooling);
    field(j, "coreCooling", v.coreCooling);
    field(j, "slipHeatAtPeak", v.slipHeatAtPeak);
    field(j, "surfaceHysteresis", v.surfaceHysteresis);
    field(j, "roadConductance", v.roadConductance);
    field(j, "stripCamberShift", v.stripCamberShift);
    field(j, "thermalVerticalK", v.thermalVerticalK);
    field(j, "thermalVerticalRefC", v.thermalVerticalRefC);
    field(j, "tread", v.tread);
    field(j, "pressureHeat", v.pressureHeat);
    field(j, "subsurfaceHeatCapacity", v.subsurfaceHeatCapacity);
    field(j, "surfaceToSubsurfaceTransfer", v.surfaceToSubsurfaceTransfer);
    field(j, "subsurfaceToCoreTransfer", v.subsurfaceToCoreTransfer);
    field(j, "frictionHeatToSubsurface", v.frictionHeatToSubsurface);
    field(j, "rollingHeatToSubsurface", v.rollingHeatToSubsurface);
    field(j, "dryOverheatSensitivity", v.dryOverheatSensitivity);
    field(j, "rimGas", v.rimGas);
    field(j, "heatHistoryLoss", v.heatHistoryLoss);
}
void read(const Json& j, RearOverride& v) {
    known(j, {"modelData", "camberData", "pressureData", "thermalData", "wear"});
    field(j, "modelData", v.modelData);
    field(j, "camberData", v.camberData);
    field(j, "pressureData", v.pressureData);
    field(j, "thermalData", v.thermalData);
    field(j, "wear", v.wear);
}
void read(const Json& j, TyreGeometry& v) {
    known(j, {"width", "radius", "rimRadius", "verticalRateScale", "radiusGrowthPerRadS"});
    field(j, "width", v.width);
    field(j, "radius", v.radius);
    field(j, "rimRadius", v.rimRadius);
    field(j, "verticalRateScale", v.verticalRateScale);
    field(j, "radiusGrowthPerRadS", v.radiusGrowthPerRadS);
}
void read(const Json& j, TyresCamberData& v) {
    known(j, {"camberGain", "contact_camber_c1", "contact_camber_c2", "dcamber0", "dcamber1", "dcamberLut",
              "dcamber0_x", "dcamber1_x"});
    field(j, "camberGain", v.camberGain);
    field(j, "contact_camber_c1", v.contactCamberC1);
    field(j, "contact_camber_c2", v.contactCamberC2);
    field(j, "dcamber0", v.dcamber0);
    field(j, "dcamber1", v.dcamber1);
    field(j, "dcamberLut", v.dcamberLut);
    field(j, "dcamber0_x", v.dcamber0X);
    field(j, "dcamber1_x", v.dcamber1X);
}
void read(const Json& j, TyresModelData& v) {
    known(j, {"Dy0",
              "Dx0",
              "lsExpY",
              "lsExpX",
              "Fz0",
              "friction_limit_angle",
              "pKy2",
              "slip_ratio_limit",
              "new_combined",
              "fx_shift_SA",
              "fx_scale_SA",
              "fy_shift_SR",
              "fy_scale_SR",
              "use_slip_falloff",
              "falloff_level",
              "falloff_slope",
              "relaxationLengthX",
              "relaxationLengthY",
              "rollingResistance",
              "rollingResistanceSpeedSq",
              "rollingResistanceSlipGain",
              "rollingResistanceSlipMax",
              "verticalDamping",
              "trailShare",
              "dyCurve",
              "dxCurve",
              "curve",
              "curveFullness",
              "peakSlipLoadGain",
              "peakSlipLoadRefN",
              "peakSlipPressureGain",
              "combinedExponent",
              "longStiffnessMult",
              "speedSensitivity",
              "brakeDxMod"});
    field(j, "Dy0", v.dy0);
    field(j, "Dx0", v.dx0);
    field(j, "lsExpY", v.lsExpY);
    field(j, "lsExpX", v.lsExpX);
    field(j, "Fz0", v.fz0);
    field(j, "friction_limit_angle", v.frictionLimitAngle);
    field(j, "pKy2", v.pKy2);
    field(j, "slip_ratio_limit", v.slipRatioLimit);
    field(j, "new_combined", v.newCombined);
    field(j, "fx_shift_SA", v.fxShiftSa);
    field(j, "fx_scale_SA", v.fxScaleSa);
    field(j, "fy_shift_SR", v.fyShiftSr);
    field(j, "fy_scale_SR", v.fyScaleSr);
    field(j, "use_slip_falloff", v.useSlipFalloff);
    field(j, "falloff_level", v.falloffLevel);
    field(j, "falloff_slope", v.falloffSlope);
    field(j, "relaxationLengthX", v.relaxationLengthX);
    field(j, "relaxationLengthY", v.relaxationLengthY);
    field(j, "rollingResistance", v.rollingResistance);
    field(j, "rollingResistanceSpeedSq", v.rollingResistanceSpeedSq);
    field(j, "rollingResistanceSlipGain", v.rollingResistanceSlipGain);
    field(j, "rollingResistanceSlipMax", v.rollingResistanceSlipMax);
    field(j, "verticalDamping", v.verticalDamping);
    field(j, "trailShare", v.trailShare);
    field(j, "dyCurve", v.dyCurve);
    field(j, "dxCurve", v.dxCurve);
    field(j, "curve", v.curve);
    field(j, "curveFullness", v.curveFullness);
    field(j, "peakSlipLoadGain", v.peakSlipLoadGain);
    field(j, "peakSlipLoadRefN", v.peakSlipLoadRefN);
    field(j, "peakSlipPressureGain", v.peakSlipPressureGain);
    field(j, "combinedExponent", v.combinedExponent);
    field(j, "longStiffnessMult", v.longStiffnessMult);
    field(j, "speedSensitivity", v.speedSensitivity);
    field(j, "brakeDxMod", v.brakeDxMod);
}
void read(const Json& j, TyresPressureData& v) {
    known(j, {"optimalPsi", "setPsi", "pressureSpringCurve", "pressureRollingGain", "pressureGripSensitivity",
              "pressureGripLossPerPsi", "coldRefC", "blanketC"});
    field(j, "optimalPsi", v.optimalPsi);
    field(j, "setPsi", v.setPsi);
    field(j, "pressureSpringCurve", v.pressureSpringCurve);
    field(j, "pressureRollingGain", v.pressureRollingGain);
    field(j, "pressureGripSensitivity", v.pressureGripSensitivity);
    field(j, "pressureGripLossPerPsi", v.pressureGripLossPerPsi);
    field(j, "coldRefC", v.coldRefC);
    field(j, "blanketC", v.blanketC);
}
void read(const Json& j, TyresThermalPatchData& v) {
    known(j, {"thermalPerformanceCurve",
              "v4ThermalPerformanceCurve",
              "optimalTempC",
              "surfaceHeatCapacity",
              "coreHeatCapacity",
              "slipHeatShare",
              "hysteresis",
              "surfaceToCore",
              "surfaceCooling",
              "coreCooling",
              "slipHeatAtPeak",
              "surfaceHysteresis",
              "roadConductance",
              "stripCamberShift",
              "thermalVerticalK",
              "thermalVerticalRefC",
              "tread",
              "pressureHeat",
              "subsurfaceHeatCapacity",
              "surfaceToSubsurfaceTransfer",
              "subsurfaceToCoreTransfer",
              "frictionHeatToSubsurface",
              "rollingHeatToSubsurface",
              "dryOverheatSensitivity",
              "rimGas",
              "heatHistoryLoss"});
    field(j, "thermalPerformanceCurve", v.thermalPerformanceCurve);
    field(j, "v4ThermalPerformanceCurve", v.v4ThermalPerformanceCurve);
    field(j, "optimalTempC", v.optimalTempC);
    field(j, "surfaceHeatCapacity", v.surfaceHeatCapacity);
    field(j, "coreHeatCapacity", v.coreHeatCapacity);
    field(j, "slipHeatShare", v.slipHeatShare);
    field(j, "hysteresis", v.hysteresis);
    field(j, "surfaceToCore", v.surfaceToCore);
    field(j, "surfaceCooling", v.surfaceCooling);
    field(j, "coreCooling", v.coreCooling);
    field(j, "slipHeatAtPeak", v.slipHeatAtPeak);
    field(j, "surfaceHysteresis", v.surfaceHysteresis);
    field(j, "roadConductance", v.roadConductance);
    field(j, "stripCamberShift", v.stripCamberShift);
    field(j, "thermalVerticalK", v.thermalVerticalK);
    field(j, "thermalVerticalRefC", v.thermalVerticalRefC);
    field(j, "tread", v.tread);
    field(j, "pressureHeat", v.pressureHeat);
    field(j, "subsurfaceHeatCapacity", v.subsurfaceHeatCapacity);
    field(j, "surfaceToSubsurfaceTransfer", v.surfaceToSubsurfaceTransfer);
    field(j, "subsurfaceToCoreTransfer", v.subsurfaceToCoreTransfer);
    field(j, "frictionHeatToSubsurface", v.frictionHeatToSubsurface);
    field(j, "rollingHeatToSubsurface", v.rollingHeatToSubsurface);
    field(j, "dryOverheatSensitivity", v.dryOverheatSensitivity);
    field(j, "rimGas", v.rimGas);
    field(j, "heatHistoryLoss", v.heatHistoryLoss);
}
void read(const Json& j, WetTyreTraits& v) {
    known(j, {"dryGrip", "wetGrip", "clearMm", "treadDepthMm", "tempShiftC", "dryWearScale", "dryHeatScale",
              "wetWearScale"});
    field(j, "dryGrip", v.dryGrip);
    field(j, "wetGrip", v.wetGrip);
    field(j, "clearMm", v.clearMm);
    field(j, "treadDepthMm", v.treadDepthMm);
    field(j, "tempShiftC", v.tempShiftC);
    field(j, "dryWearScale", v.dryWearScale);
    field(j, "dryHeatScale", v.dryHeatScale);
    field(j, "wetWearScale", v.wetWearScale);
}
void read(const Json& j, TyresCompoundData& v) {
    known(j, {"name", "shortName", "tyre_compound", "wetTraits", "wear", "flatSpotSoftness", "front", "rear",
              "modelData", "thermalData", "pressureData", "camberData", "rearOverride"});
    field(j, "name", v.name);
    field(j, "shortName", v.shortName);
    field(j, "tyre_compound", v.tyreCompound);
    field(j, "wetTraits", v.wetTraits);
    field(j, "wear", v.wear);
    field(j, "flatSpotSoftness", v.flatSpotSoftness);
    field(j, "front", v.front);
    field(j, "rear", v.rear);
    field(j, "modelData", v.modelData);
    field(j, "thermalData", v.thermalData);
    field(j, "pressureData", v.pressureData);
    field(j, "camberData", v.camberData);
    field(j, "rearOverride", v.rearOverride);
}
void read(const Json& j, CarPhysicsConfig& v) {
    known(j, {"screenName",       "drivenAxle",     "awd",         "eAxle",
              "electricDrive",    "chassis",        "engine",      "ers",
              "performanceModes", "gearbox",        "clutch",      "differential",
              "brakes",           "suspensions",    "aero",        "tyreCompounds",
              "compoundSlots",    "qualifyingSlot", "hybridDials", "gearSets"});
    field(j, "screenName", v.screenName);
    field(j, "drivenAxle", v.drivenAxle);
    field(j, "awd", v.awd);
    field(j, "eAxle", v.eAxle);
    field(j, "electricDrive", v.electricDrive);
    field(j, "chassis", v.chassis);
    field(j, "engine", v.engine);
    field(j, "ers", v.ers);
    field(j, "performanceModes", v.performanceModes);
    field(j, "gearbox", v.gearbox);
    field(j, "clutch", v.clutch);
    field(j, "differential", v.differential);
    field(j, "brakes", v.brakes);
    field(j, "suspensions", v.suspensions);
    field(j, "aero", v.aero);
    field(j, "tyreCompounds", v.tyreCompounds);
    field(j, "compoundSlots", v.compoundSlots);
    field(j, "qualifyingSlot", v.qualifyingSlot);
    field(j, "hybridDials", v.hybridDials);
    field(j, "gearSets", v.gearSets);
}

} // namespace

std::string_view nameOf(DrivenAxle v) {
    switch (v) {
    case DrivenAxle::Front:
        return "front";
    case DrivenAxle::Rear:
        return "rear";
    }
    return "";
}
std::string_view nameOf(PhysicsTyreCompound v) {
    switch (v) {
    case PhysicsTyreCompound::F1SuperSoft:
        return "PhysicsTyreCompound_F1_SuperSoft";
    case PhysicsTyreCompound::F1Soft:
        return "PhysicsTyreCompound_F1_Soft";
    case PhysicsTyreCompound::F1Medium:
        return "PhysicsTyreCompound_F1_Medium";
    case PhysicsTyreCompound::F1Hard:
        return "PhysicsTyreCompound_F1_Hard";
    case PhysicsTyreCompound::F1Intermediate:
        return "PhysicsTyreCompound_F1_Intermediate";
    case PhysicsTyreCompound::F1Wet:
        return "PhysicsTyreCompound_F1_Wet";
    case PhysicsTyreCompound::Gt3Soft:
        return "PhysicsTyreCompound_GT3_Soft";
    case PhysicsTyreCompound::Gt3Medium:
        return "PhysicsTyreCompound_GT3_Medium";
    case PhysicsTyreCompound::Gt3Hard:
        return "PhysicsTyreCompound_GT3_Hard";
    case PhysicsTyreCompound::Gt3Intermediate:
        return "PhysicsTyreCompound_GT3_Intermediate";
    case PhysicsTyreCompound::Gt3Wet:
        return "PhysicsTyreCompound_GT3_Wet";
    case PhysicsTyreCompound::ProtoSoft:
        return "PhysicsTyreCompound_Proto_Soft";
    case PhysicsTyreCompound::ProtoMedium:
        return "PhysicsTyreCompound_Proto_Medium";
    case PhysicsTyreCompound::ProtoHard:
        return "PhysicsTyreCompound_Proto_Hard";
    case PhysicsTyreCompound::ProtoIntermediate:
        return "PhysicsTyreCompound_Proto_Intermediate";
    case PhysicsTyreCompound::ProtoWet:
        return "PhysicsTyreCompound_Proto_Wet";
    case PhysicsTyreCompound::RoadStreet:
        return "PhysicsTyreCompound_Road_Street";
    case PhysicsTyreCompound::KartSlick:
        return "PhysicsTyreCompound_Kart_Slick";
    }
    return "";
}
std::string_view nameOf(CompoundSlot v) {
    switch (v) {
    case CompoundSlot::Supersoft:
        return "supersoft";
    case CompoundSlot::Soft:
        return "soft";
    case CompoundSlot::Medium:
        return "medium";
    case CompoundSlot::Hard:
        return "hard";
    case CompoundSlot::Intermediate:
        return "intermediate";
    case CompoundSlot::Wet:
        return "wet";
    }
    return "";
}
std::string_view nameOf(DiscMaterial v) {
    switch (v) {
    case DiscMaterial::CarbonCeramic:
        return "carbon-ceramic";
    case DiscMaterial::EnduranceCarbon:
        return "endurance-carbon";
    case DiscMaterial::EnduranceSteel:
        return "endurance-steel";
    }
    return "";
}
std::string_view nameOf(SuspensionType v) {
    switch (v) {
    case SuspensionType::DoubleWishbone:
        return "SuspensionType_DoubleWishbone";
    case SuspensionType::DoubleWishboneCoilover:
        return "SuspensionType_DoubleWishboneCoilover";
    case SuspensionType::Strut:
        return "SuspensionType_Strut";
    case SuspensionType::Axle:
        return "SuspensionType_Axle";
    case SuspensionType::Multilink:
        return "SuspensionType_Multilink";
    case SuspensionType::MultilinkNew:
        return "SuspensionType_MultilinkNew";
    case SuspensionType::StrutMultilink:
        return "SuspensionType_StrutMultilink";
    }
    return "";
}
std::string_view nameOf(Actuation v) {
    switch (v) {
    case Actuation::PullRod:
        return "pull_rod";
    case Actuation::PushRod:
        return "push_rod";
    }
    return "";
}
std::string_view nameOf(ErsRegulations v) {
    switch (v) {
    case ErsRegulations::Rules2026:
        return "f1-2026";
    case ErsRegulations::Rules2025:
        return "f1-2025";
    }
    return "";
}
std::string_view nameOf(ErsRunUp v) {
    switch (v) {
    case ErsRunUp::Idle:
        return "idle";
    case ErsRunUp::Fill:
        return "fill";
    }
    return "";
}
std::string_view nameOf(PerformanceModeName v) {
    switch (v) {
    case PerformanceModeName::Psh:
        return "PSH";
    case PerformanceModeName::Rac:
        return "RAC";
    case PerformanceModeName::Bal:
        return "BAL";
    case PerformanceModeName::Lic:
        return "LIC";
    case PerformanceModeName::Chr:
        return "CHR";
    }
    return "";
}
std::string_view nameOf(GearPattern v) {
    switch (v) {
    case GearPattern::Motorcycle:
        return "motorcycle";
    }
    return "";
}
std::string_view nameOf(DifferentialType v) {
    switch (v) {
    case DifferentialType::LsdRamp:
        return "LSD_Ramp";
    }
    return "";
}
std::string_view nameOf(DeliveryInput v) {
    switch (v) {
    case DeliveryInput::Throttle:
        return "throttle";
    case DeliveryInput::Brake:
        return "brake";
    case DeliveryInput::Gear:
        return "gear";
    case DeliveryInput::SpeedKmh:
        return "speedKmh";
    case DeliveryInput::Rpm:
        return "rpm";
    case DeliveryInput::SlipRatioMax:
        return "slipRatioMax";
    case DeliveryInput::SlipRatioAvg:
        return "slipRatioAvg";
    case DeliveryInput::LatG:
        return "latG";
    case DeliveryInput::Steer:
        return "steer";
    case DeliveryInput::Oversteer:
        return "oversteer";
    case DeliveryInput::FrontSlipAngleMax:
        return "frontSlipAngleMax";
    case DeliveryInput::FrontSlipAngleAvg:
        return "frontSlipAngleAvg";
    case DeliveryInput::RearSlipAngleMax:
        return "rearSlipAngleMax";
    case DeliveryInput::RearSlipAngleAvg:
        return "rearSlipAngleAvg";
    case DeliveryInput::RearSpeedRatio:
        return "rearSpeedRatio";
    case DeliveryInput::None:
        return "none";
    }
    return "";
}
std::string_view nameOf(DeliveryCombine v) {
    switch (v) {
    case DeliveryCombine::Add:
        return "add";
    case DeliveryCombine::Mult:
        return "mult";
    }
    return "";
}
std::string_view nameOf(WingName v) {
    switch (v) {
    case WingName::FrontWing:
        return "FRONT_WING";
    case WingName::VenturiFloor:
        return "VENTURI_FLOOR";
    case WingName::RearWing:
        return "REAR_WING";
    }
    return "";
}
std::string_view nameOf(HeightRef v) {
    switch (v) {
    case HeightRef::Front:
        return "front";
    case HeightRef::Rear:
        return "rear";
    case HeightRef::Mean:
        return "mean";
    }
    return "";
}
std::string_view nameOf(TyreCurve v) {
    switch (v) {
    case TyreCurve::Magic:
        return "magic";
    case TyreCurve::Brush:
        return "brush";
    }
    return "";
}
std::string_view nameOf(TyreShortName v) {
    switch (v) {
    case TyreShortName::Ss:
        return "SS";
    case TyreShortName::S:
        return "S";
    case TyreShortName::M:
        return "M";
    case TyreShortName::H:
        return "H";
    case TyreShortName::I:
        return "I";
    case TyreShortName::W:
        return "W";
    }
    return "";
}
TyresCamberData merged(const TyresCamberData& base, const TyresCamberDataPartial* over) {
    TyresCamberData v = base;
    if (!over)
        return v;
    if (over->camberGain)
        v.camberGain = *over->camberGain;
    if (over->contactCamberC1)
        v.contactCamberC1 = *over->contactCamberC1;
    if (over->contactCamberC2)
        v.contactCamberC2 = *over->contactCamberC2;
    if (over->dcamber0)
        v.dcamber0 = *over->dcamber0;
    if (over->dcamber1)
        v.dcamber1 = *over->dcamber1;
    if (over->dcamberLut)
        v.dcamberLut = over->dcamberLut;
    if (over->dcamber0X)
        v.dcamber0X = *over->dcamber0X;
    if (over->dcamber1X)
        v.dcamber1X = *over->dcamber1X;
    return v;
}
TyresModelData merged(const TyresModelData& base, const TyresModelDataPartial* over) {
    TyresModelData v = base;
    if (!over)
        return v;
    if (over->dy0)
        v.dy0 = *over->dy0;
    if (over->dx0)
        v.dx0 = *over->dx0;
    if (over->lsExpY)
        v.lsExpY = *over->lsExpY;
    if (over->lsExpX)
        v.lsExpX = *over->lsExpX;
    if (over->fz0)
        v.fz0 = *over->fz0;
    if (over->frictionLimitAngle)
        v.frictionLimitAngle = over->frictionLimitAngle;
    if (over->pKy2)
        v.pKy2 = *over->pKy2;
    if (over->slipRatioLimit)
        v.slipRatioLimit = *over->slipRatioLimit;
    if (over->newCombined)
        v.newCombined = *over->newCombined;
    if (over->fxShiftSa)
        v.fxShiftSa = *over->fxShiftSa;
    if (over->fxScaleSa)
        v.fxScaleSa = *over->fxScaleSa;
    if (over->fyShiftSr)
        v.fyShiftSr = *over->fyShiftSr;
    if (over->fyScaleSr)
        v.fyScaleSr = *over->fyScaleSr;
    if (over->useSlipFalloff)
        v.useSlipFalloff = *over->useSlipFalloff;
    if (over->falloffLevel)
        v.falloffLevel = *over->falloffLevel;
    if (over->falloffSlope)
        v.falloffSlope = *over->falloffSlope;
    if (over->relaxationLengthX)
        v.relaxationLengthX = *over->relaxationLengthX;
    if (over->relaxationLengthY)
        v.relaxationLengthY = *over->relaxationLengthY;
    if (over->rollingResistance)
        v.rollingResistance = *over->rollingResistance;
    if (over->rollingResistanceSpeedSq)
        v.rollingResistanceSpeedSq = over->rollingResistanceSpeedSq;
    if (over->rollingResistanceSlipGain)
        v.rollingResistanceSlipGain = over->rollingResistanceSlipGain;
    if (over->rollingResistanceSlipMax)
        v.rollingResistanceSlipMax = over->rollingResistanceSlipMax;
    if (over->verticalDamping)
        v.verticalDamping = *over->verticalDamping;
    if (over->trailShare)
        v.trailShare = over->trailShare;
    if (over->dyCurve)
        v.dyCurve = over->dyCurve;
    if (over->dxCurve)
        v.dxCurve = over->dxCurve;
    if (over->curve)
        v.curve = over->curve;
    if (over->curveFullness)
        v.curveFullness = over->curveFullness;
    if (over->peakSlipLoadGain)
        v.peakSlipLoadGain = over->peakSlipLoadGain;
    if (over->peakSlipLoadRefN)
        v.peakSlipLoadRefN = over->peakSlipLoadRefN;
    if (over->peakSlipPressureGain)
        v.peakSlipPressureGain = over->peakSlipPressureGain;
    if (over->combinedExponent)
        v.combinedExponent = over->combinedExponent;
    if (over->longStiffnessMult)
        v.longStiffnessMult = over->longStiffnessMult;
    if (over->speedSensitivity)
        v.speedSensitivity = over->speedSensitivity;
    if (over->brakeDxMod)
        v.brakeDxMod = over->brakeDxMod;
    return v;
}
TyresPressureData merged(const TyresPressureData& base, const TyresPressureDataPartial* over) {
    TyresPressureData v = base;
    if (!over)
        return v;
    if (over->optimalPsi)
        v.optimalPsi = *over->optimalPsi;
    if (over->setPsi)
        v.setPsi = over->setPsi;
    if (over->pressureSpringCurve)
        v.pressureSpringCurve = *over->pressureSpringCurve;
    if (over->pressureRollingGain)
        v.pressureRollingGain = over->pressureRollingGain;
    if (over->pressureGripSensitivity)
        v.pressureGripSensitivity = *over->pressureGripSensitivity;
    if (over->pressureGripLossPerPsi)
        v.pressureGripLossPerPsi = over->pressureGripLossPerPsi;
    if (over->coldRefC)
        v.coldRefC = *over->coldRefC;
    if (over->blanketC)
        v.blanketC = over->blanketC;
    return v;
}
TyresThermalPatchData merged(const TyresThermalPatchData& base, const TyresThermalPatchDataPartial* over) {
    TyresThermalPatchData v = base;
    if (!over)
        return v;
    if (over->thermalPerformanceCurve)
        v.thermalPerformanceCurve = *over->thermalPerformanceCurve;
    if (over->v4ThermalPerformanceCurve)
        v.v4ThermalPerformanceCurve = over->v4ThermalPerformanceCurve;
    if (over->optimalTempC)
        v.optimalTempC = *over->optimalTempC;
    if (over->surfaceHeatCapacity)
        v.surfaceHeatCapacity = *over->surfaceHeatCapacity;
    if (over->coreHeatCapacity)
        v.coreHeatCapacity = *over->coreHeatCapacity;
    if (over->slipHeatShare)
        v.slipHeatShare = *over->slipHeatShare;
    if (over->hysteresis)
        v.hysteresis = *over->hysteresis;
    if (over->surfaceToCore)
        v.surfaceToCore = *over->surfaceToCore;
    if (over->surfaceCooling)
        v.surfaceCooling = *over->surfaceCooling;
    if (over->coreCooling)
        v.coreCooling = *over->coreCooling;
    if (over->slipHeatAtPeak)
        v.slipHeatAtPeak = over->slipHeatAtPeak;
    if (over->surfaceHysteresis)
        v.surfaceHysteresis = over->surfaceHysteresis;
    if (over->roadConductance)
        v.roadConductance = over->roadConductance;
    if (over->stripCamberShift)
        v.stripCamberShift = over->stripCamberShift;
    if (over->thermalVerticalK)
        v.thermalVerticalK = *over->thermalVerticalK;
    if (over->thermalVerticalRefC)
        v.thermalVerticalRefC = *over->thermalVerticalRefC;
    if (over->tread)
        v.tread = over->tread;
    if (over->pressureHeat)
        v.pressureHeat = over->pressureHeat;
    if (over->subsurfaceHeatCapacity)
        v.subsurfaceHeatCapacity = over->subsurfaceHeatCapacity;
    if (over->surfaceToSubsurfaceTransfer)
        v.surfaceToSubsurfaceTransfer = over->surfaceToSubsurfaceTransfer;
    if (over->subsurfaceToCoreTransfer)
        v.subsurfaceToCoreTransfer = over->subsurfaceToCoreTransfer;
    if (over->frictionHeatToSubsurface)
        v.frictionHeatToSubsurface = over->frictionHeatToSubsurface;
    if (over->rollingHeatToSubsurface)
        v.rollingHeatToSubsurface = over->rollingHeatToSubsurface;
    if (over->dryOverheatSensitivity)
        v.dryOverheatSensitivity = over->dryOverheatSensitivity;
    if (over->rimGas)
        v.rimGas = over->rimGas;
    if (over->heatHistoryLoss)
        v.heatHistoryLoss = over->heatHistoryLoss;
    return v;
}

CarPhysicsConfig readCarConfig(const nlohmann::json& j) {
    CarPhysicsConfig c;
    read(j, c);
    return c;
}

} // namespace lcd::v4
