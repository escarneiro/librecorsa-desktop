#include "v4/world/driver_aids.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/brakes.hpp"
#include "v4/drive_laws.hpp"
#include "v4/helpers.hpp"
#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace lcd::v4 {

namespace {

using Json = nlohmann::json;

constexpr double kKbSteerRiseS = 0.22;
constexpr double kKbSteerReturnS = 0.14;
constexpr double kKbSteerSensitivityMin = 0.5;
constexpr double kKbSteerSensitivityMax = 1.5;
constexpr double kKbLowSpeedMs = 60.0 / 3.6;
constexpr double kKbHighSpeedMs = 200.0 / 3.6;

constexpr double kMaxAssistTargetSlip = 0.88;
constexpr double kMaxPadTrialTargetSlip = 0.95;
constexpr double kV4PadDefaultTargetSlip = 0.94;
constexpr double kV4AgaDefaultTargetSlip = 0.95;
constexpr double kV4AgaMaxTargetSlip = 0.98;
constexpr double kBaseAssistTargetSlip = 0.85;
constexpr double kMinAssistTargetSlip = 0.55;
constexpr double kKeyboardRate = 0.5;
constexpr double kStickTakeover = 0.05;
constexpr double kPadYawSteadyFromMs = 120.0 / 3.6;
constexpr double kPadYawSteadyFullMs = 220.0 / 3.6;
constexpr double kPadYawSteadyWashoutS = 0.12;
constexpr double kPadYawSteadyDegPerRadS = 10.0;
constexpr double kPadYawSteadyCapShare = 0.04;
constexpr double kPadYawSteadyUndersteer = 1.44 * kDeg2Rad / kG;
constexpr std::array<double, 2> kPadYawSteadySlipFade{0.7, 1.0};
constexpr std::array<double, 2> kPadFreeWheelSlide{1.0, 1.5};
constexpr double kPadFreeWheelHoldS = 0.5;
constexpr double kPadFreeWheelRate = 4.0;
constexpr double kV4PadFreeWheelRate = 2.2;
constexpr std::array<double, 2> kPadFullLockSpeed{7.5, 17.5};
constexpr std::array<double, 2> kPadRearLimit{0.8, 1.5};
constexpr double kPadFrontHold = 0.6;
constexpr std::array<double, 2> kPadLetGo{1.6, 2.1};
constexpr double kPadRearLimitLeadS = 0.25;
constexpr double kPadLetGoLeadS = 0.2;
constexpr double kPadRearRateS = 0.1;
constexpr std::array<double, 2> kPadRearLimitSpeed{6.0, 14.0};
constexpr std::array<double, 2> kPadPedalSlide{0.95, 0.8};
constexpr double kPadPedalSlideSlip = 0.5;
constexpr double kPadPedalSlideHoldS = 0.3;
constexpr std::array<double, 2> kKeyRearLimit{0.7, 1.3};
constexpr double kKeyFrontHold = 0.4;
constexpr double kKeyRearLimitLeadS = 0.4;
constexpr double kFreeRimSpeedDegS = 1250.0;

constexpr std::array<double, 12> kTcV4LevelPeakShare{1.28, 1.08, 0.88, 0.80, 0.73, 0.67,
                                                     0.61, 0.55, 0.50, 0.45, 0.41, 0.37};
constexpr double kTcWetReleaseShare = 1.0 / 3.0;
constexpr double kTcBlendMs = 40.0 / 3.6;
constexpr double kTcSlideFullFromLevel = 3.0;
constexpr double kTcV4HoldRate = 9.5;
constexpr std::array<std::array<double, 3>, 12> kEnduranceAbsMaps{{
    {1.02, 0.92, 1.22},
    {1.0, 0.9, 1.22},
    {0.98, 0.88, 1.2},
    {0.96, 0.84, 1.1},
    {0.95, 0.83, 1.05},
    {0.94, 0.81, 1.0},
    {0.92, 0.8, 0.92},
    {0.9, 0.78, 0.88},
    {0.88, 0.76, 0.84},
    {1.1, 0.88, 0.95},
    {1.08, 0.86, 0.92},
    {1.05, 0.84, 0.9},
}};
constexpr double kAbsMinSpeedMs = 1.5;
constexpr double kRoadTcFullCloseSlip = 0.12;
constexpr double kRoadTcFloor = 0.1;
constexpr double kRoadTcApplyHz = 10.0;
constexpr double kRoadTcReleaseHz = 2.0;
constexpr double kNfTcStageASlipScale = 0.36;
constexpr double kNfTcStageACutScale = 1.9;
constexpr double kNfTcStageBSlopeScale = 1.4;
constexpr double kNfTcFloorScale = 0.5;
/// The non-factory ABS on V4 (V3's is not ported: a car on V4 never takes it)
constexpr std::array<double, 12> kNfAbsV4PeakShare{1.02, 1.01,  1.0,  0.985, 0.97, 0.955,
                                                   0.94, 0.925, 0.91, 0.895, 0.88, 0.865};
constexpr double kNfAbsV4MaxRateHz = 150.0;
constexpr double kNfAbsV4Reapply = 1.0;
constexpr double kNfAbsV4Independence = 1.0;
constexpr double kNfAbsV4VentDepth = 0.3;
constexpr double kNfAbsV4DecelGateShare = 0.7;
constexpr double kNfAbsMaxRateWet = 240.0;
constexpr double kNfAbsReapplyWet = 1.0;
constexpr double kNfAbsAnticipationDry = 0.65;
constexpr double kNfAbsAnticipationWet = 1.0;
constexpr double kNfAbsIndependenceWet = 1.0;
constexpr double kNfAbsPulseHz = 10.5;
constexpr double kNfAbsVentDuty = 0.28;
constexpr double kFAbsPulseHz = 13.0;
constexpr double kFAbsVentDuty = 0.16;
constexpr double kFAbsAnticipationDry = 0.82;
constexpr double kFAbsAnticipationWet = 1.0;

constexpr double kDriveDownshiftThrottle = 0.05;
constexpr double kDriveDownshiftBraking = 0.05;
constexpr double kDriveDownshiftSpin = 0.14;
constexpr double kDriveDownshiftCornerG = 0.7;
constexpr double kDriveDownshiftSlideTan = 0.0524077792830412;
constexpr double kDriveDownshiftCornerHoldS = 0.5;

double sign(double x) {
    return js::sign(x);
}
double clamp01(double v) {
    return aiClamp(v, 0.0, 1.0);
}
double lerpInvSat(double v, double a, double b) {
    return clamp01((v - a) / (b - a));
}
double signedPow(double x, double y) {
    return sign(x) * aiPow(std::fabs(x), y);
}
/// A dial's whole position, lo..12
double dial(double v, double lo) {
    return aiClamp(js::round(v), lo, 12.0);
}

/// Clamp with quadratic easing into the bounds over `window` (a share of the range)
double clampEased(double v, double lo, double hi, double window) {
    const double w = window * (hi - lo);
    const double half = w * 0.5;
    if (v < lo - half)
        return lo;
    if (v > hi + half)
        return hi;
    if (v < lo + half) {
        const double t = (v - (lo - half)) / w;
        return lo + t * t * half;
    }
    if (v > hi - half) {
        const double t = (v - (hi - half) - w) / w;
        return hi - t * t * half;
    }
    return v;
}

/// The share of a level's slip target a tyre has left for wheelspin (or the brakes) while its slip angle
/// takes `lateral` of its peak
double tcCombinedShare(double share, double lateral) {
    return std::sqrt(js::max(0.0, share * share - lateral * lateral)) / share;
}

double v4DryTcCornerFactor(double tcLv, double cornerShare, double saDriven) {
    const double hi = clamp01((tcLv - 3.0) / 9.0);
    const double saOnset = lerp(1.85, 0.25, aiPow(hi, 0.75));
    const double latWeight = lerp(0.30, 1.45, aiPow(hi, 0.75));
    const double dryFloor = lerp(0.78, 0.16, aiPow(hi, 0.8));
    const double excess = js::max(0.0, js::min(3.5, saDriven) - saOnset) * clamp01(cornerShare);
    return dryFloor + (1.0 - dryFloor) * exact::exp(-latWeight * excess * excess);
}

double v4DryTcHoldRate(double tcLv) {
    return kTcV4HoldRate * aiPow(clamp01((tcLv - 3.0) / 9.0), 0.75);
}

double raceCornerFactor(double level, std::optional<double> dialAt, double angle) {
    const double authority = dialAt ? 0.50 * *dialAt / 12.0 : 0.14;
    const double combined = lerpInvSat(angle, 0.30, 1.20);
    return 1.0 - authority * lerp(0.15, 1.0, clamp01((level - 1.0) / 2.0)) * combined * combined *
                     (3.0 - 2.0 * combined);
}

bool trimLoaded(const VehiclePhysics& v) {
    const auto loaded = [&](std::size_t i) { return v.wheels[i].grounded && v.wheels[i].fz > 100.0; };
    if (!(v.gear > 0 && v.shiftTimer <= 0.0 &&
          v.sinceUpshiftS >= v.config.gearbox.upshiftCutS.value_or(0.0) && v.clutchEngagement >= 0.95))
        return false;
    for (const std::size_t i : v.drivenWheels)
        if (!loaded(i))
            return false;
    if (v.coupledWheels)
        for (const std::size_t i : *v.coupledWheels)
            if (!loaded(i))
                return false;
    return true;
}

double raceTrim(double trim, double level, double wet, double error, double floor, double dt) {
    const double strength = clamp01((level - 1.0) / 2.0);
    const double gain = strength * strength;
    const double ceiling = lerp(0.38 * gain, 1.0 - floor, wet);
    const double dryRate = error < 0.0 ? 10.0 : 8.0 * gain;
    return aiClamp(trim + lerp(dryRate, kTcV4HoldRate, wet) * error * dt, 0.0, ceiling);
}

double v4PadTargetSlip(double raw) {
    const double s = aiClamp(raw, kMinAssistTargetSlip, kMaxPadTrialTargetSlip);
    if (s <= kBaseAssistTargetSlip)
        return lerp(kMinAssistTargetSlip, kV4PadDefaultTargetSlip,
                    (s - kMinAssistTargetSlip) / (kBaseAssistTargetSlip - kMinAssistTargetSlip));
    return lerp(kV4PadDefaultTargetSlip, kMaxPadTrialTargetSlip,
                (s - kBaseAssistTargetSlip) / (kMaxPadTrialTargetSlip - kBaseAssistTargetSlip));
}

double v4AgaPadTargetSlip(double raw) {
    const double s = aiClamp(raw, kMinAssistTargetSlip, kMaxAssistTargetSlip);
    if (s <= kBaseAssistTargetSlip)
        return lerp(kMinAssistTargetSlip, kV4AgaDefaultTargetSlip,
                    (s - kMinAssistTargetSlip) / (kBaseAssistTargetSlip - kMinAssistTargetSlip));
    return lerp(kV4AgaDefaultTargetSlip, kV4AgaMaxTargetSlip,
                (s - kBaseAssistTargetSlip) / (kMaxAssistTargetSlip - kBaseAssistTargetSlip));
}

double steeringRateMult(double speedMs, double lockDeg, double rate, double rateIncreaseWithSpeed) {
    const double speedAdjusted = lockDeg / js::min(65.0 / (js::max(speedMs, 8.0) - 7.3) + 3.5, lockDeg);
    return aiPow(speedAdjusted, rateIncreaseWithSpeed) * rate;
}

double selfSteerDeg(double rearAngleDeg, const DeviceAssist& a, double lockDeg) {
    const double exponent = 1.0 + (1.0 - exact::log10(10.0 * (a.selfSteerResponse * 0.9 + 0.1)));
    const double correction = signedPow(aiClamp(rearAngleDeg / 72.0, -1.0, 1.0), exponent) * 72.0;
    const double cap = js::min(lockDeg, a.maxSelfSteerAngleDeg);
    return clampEased(correction, -cap, cap, 1.0);
}

AxleSlip axleSlipOf(const VehiclePhysics& v) {
    const auto& w = v.wheels;
    const auto load = [&](std::size_t i) { return w[i].grounded ? js::max(0.0, w[i].fz) : 0.0; };
    const auto weighted = [](double a, double b, double wa, double wb) {
        const double s = wa + wb;
        return s > 1e-6 ? (a * wa + b * wb) / s : 0.5 * (a + b);
    };
    const auto onRoad = [&](std::size_t i) {
        return w[i].ground.surface == Surface::Road || w[i].ground.surface == Surface::PitLane;
    };
    const double lfl = load(0);
    const double lfr = load(1);
    const double lrl = load(2);
    const double lrr = load(3);
    AxleSlip s;
    s.frontSlipDeg =
        weighted(std::fabs(w[0].slipAngleRad), std::fabs(w[1].slipAngleRad), lfl, lfr) * kRad2Deg;
    s.frontNdSlip = weighted(w[0].slipOfPeak, w[1].slipOfPeak, lfl, lfr);
    s.rearNdSlip = weighted(w[2].slipOfPeak, w[3].slipOfPeak, lrl, lrr);
    s.rearPeakDeg = weighted(w[2].peakSlipAngleRad, w[3].peakSlipAngleRad, lrl, lrr) * kRad2Deg;
    s.frontSlipRatioAbs = js::max(std::fabs(w[0].slipRatio), std::fabs(w[1].slipRatio));
    s.frontOnRoad = onRoad(0) && onRoad(1);
    s.frontGrounded = lfl > 1.0 || lfr > 1.0;
    return s;
}

// ---- JSON, read as the Rust reads it

class Obj {
public:
    Obj(const Json& v, std::string path) : path_(std::move(path)) {
        if (!v.is_object())
            throw std::runtime_error(path_ + " is not an object");
        map_ = &v;
    }
    const Json* get(const char* key) const {
        const auto it = map_->find(key);
        if (it == map_->end() || it->is_null())
            return nullptr;
        return &*it;
    }
    bool has(const char* key) const { return get(key) != nullptr; }
    std::string at(const char* key) const { return path_ + "." + key; }
    const std::string& path() const { return path_; }
    std::optional<double> num(const char* key) const {
        const Json* v = get(key);
        if (v == nullptr)
            return std::nullopt;
        if (!v->is_number() || !std::isfinite(v->get<double>()))
            throw std::runtime_error(at(key) + " is not a finite number");
        return v->get<double>();
    }
    double numOr(const char* key, double d) const { return num(key).value_or(d); }
    std::optional<bool> flag(const char* key) const {
        const Json* v = get(key);
        if (v == nullptr)
            return std::nullopt;
        if (!v->is_boolean())
            throw std::runtime_error(at(key) + " is not a bool");
        return v->get<bool>();
    }
    std::optional<Obj> obj(const char* key) const {
        const Json* v = get(key);
        if (v == nullptr)
            return std::nullopt;
        return Obj(*v, at(key));
    }
    std::optional<std::array<double, 12>> twelve(const char* key) const {
        const Json* v = get(key);
        if (v == nullptr)
            return std::nullopt;
        if (!v->is_array() || v->size() != 12)
            throw std::runtime_error(at(key) + " is not twelve numbers");
        std::array<double, 12> out{};
        for (std::size_t i = 0; i < 12; i++) {
            const Json& x = (*v)[i];
            if (!x.is_number() || !std::isfinite(x.get<double>()) || !(x.get<double>() >= 0.0))
                throw std::runtime_error(at(key) + " holds a value that is not a slip");
            out[i] = x.get<double>();
        }
        return out;
    }

private:
    const Json* map_ = nullptr;
    std::string path_;
};

DeviceAssist resolvedAssist(const Obj& o, const DeviceAssist& base) {
    DeviceAssist a;
    a.selfSteerResponse = o.numOr("self_steer_response", base.selfSteerResponse);
    a.dampingStrength = o.numOr("damping_strength", base.dampingStrength);
    a.maxSelfSteerAngleDeg = o.numOr("max_self_steer_angle_deg", base.maxSelfSteerAngleDeg);
    a.maxDynamicLimitReduction = o.numOr("max_dynamic_limit_reduction", base.maxDynamicLimitReduction);
    a.countersteerResponse = o.numOr("countersteer_response", base.countersteerResponse);
    a.targetSlip = o.numOr("target_slip", base.targetSlip);
    a.rateIncreaseWithSpeed = o.numOr("rate_increase_with_speed", base.rateIncreaseWithSpeed);
    return a;
}

DeviceAssistTuning sliderTuning(const Obj& o) {
    const DeviceAssistTuning d;
    DeviceAssistTuning t;
    t.selfSteerStrength = o.numOr("self_steer_strength", d.selfSteerStrength);
    t.dampingStrength = o.numOr("damping_strength", d.dampingStrength);
    t.speedSensitivity = o.numOr("speed_sensitivity", d.speedSensitivity);
    t.slipLimitMargin = o.numOr("slip_limit_margin", d.slipLimitMargin);
    t.maxSelfSteerAngleDeg = o.numOr("max_self_steer_angle_deg", d.maxSelfSteerAngleDeg);
    return t;
}

KeyboardSteerProfile keyboardCurve(const Obj& o) {
    const KeyboardSteerProfile d;
    KeyboardSteerProfile p;
    p.lowSpeedRate = o.numOr("low_speed_rate", d.lowSpeedRate);
    p.highSpeedRate = o.numOr("high_speed_rate", d.highSpeedRate);
    p.returnRate = o.numOr("return_rate", d.returnRate);
    if (!(p.lowSpeedRate > 0.0 && p.highSpeedRate > 0.0 && p.returnRate > 0.0))
        throw std::runtime_error(o.path() + ": keyboard rates must be positive");
    return p;
}

void electronicsOf(const Obj& o, Electronics& e) {
    if (const auto t = o.twelve("tc_levels"))
        e.tcLevels = *t;
    if (const auto t = o.twelve("abs_levels"))
        e.absLevels = *t;
    if (const auto s = o.num("tc1_peak_share"))
        e.tc1PeakShare = *s;
    e.tcRateHz = o.numOr("tc_rate_hz", e.tcRateHz);
    e.absRateHz = o.numOr("abs_rate_hz", e.absRateHz);
    if (const auto t = o.obj("tc_lateral_tightening")) {
        const auto d = e.tcLateralTightening;
        e.tcLateralTightening = {t->numOr("gain", d[0]), t->numOr("exponent", d[1]), t->numOr("floor", d[2])};
    }
    if (const auto t = o.obj("tc_dry_rear_slide"))
        e.tcDryRearSlide = std::array<double, 2>{t->numOr("gain", 0.0), t->numOr("from", 0.0)};
    if (const auto t = o.obj("tc_steer_tightening")) {
        const double full = t->numOr("full_at_rim_deg", 90.0);
        if (!(full > 0.0))
            throw std::runtime_error(t->path() + ".full_at_rim_deg must be positive");
        e.tcSteerTightening = std::array<double, 2>{full, t->numOr("floor", 1.0)};
    }
    if (const auto t = o.obj("abs_rear_slip_angle_guard")) {
        const auto d = e.absRearSlipAngleGuard;
        e.absRearSlipAngleGuard = {t->numOr("gain", d[0]), t->numOr("deadband_rad", d[1]),
                                   t->numOr("floor", d[2])};
    }
    if (const auto c = o.obj("control")) {
        const AidControl d = e.control;
        std::array<double, 2> wet = d.tcWetSlide;
        if (const auto w = c->obj("tc_wet_slide"))
            wet = {w->numOr("gain", d.tcWetSlide[0]), w->numOr("from", d.tcWetSlide[1])};
        AidControl n;
        n.tcStageASlip = c->numOr("tc_stage_a_slip", d.tcStageASlip);
        n.tcStageACut = c->numOr("tc_stage_a_cut", d.tcStageACut);
        n.tcStageBSlope = c->numOr("tc_stage_b_slope", d.tcStageBSlope);
        n.tcStageBSlopeTc2 = c->numOr("tc_stage_b_slope_tc2", d.tcStageBSlopeTc2);
        n.tcFloor = c->numOr("tc_floor", d.tcFloor);
        n.tcFloorPerTc2 = c->numOr("tc_floor_per_tc2", d.tcFloorPerTc2);
        n.tcSlipMaxWeight = c->numOr("tc_slip_max_weight", d.tcSlipMaxWeight);
        n.tcSlipMeanWeight = c->numOr("tc_slip_mean_weight", d.tcSlipMeanWeight);
        n.tcReleaseShare = c->numOr("tc_release_share", d.tcReleaseShare);
        n.tcWetSlide = wet;
        n.absGain = c->numOr("abs_gain", d.absGain);
        n.absFloor = c->numOr("abs_floor", d.absFloor);
        n.absApplyShare = c->numOr("abs_apply_share", d.absApplyShare);
        n.absReleaseShare = c->numOr("abs_release_share", d.absReleaseShare);
        n.absAnticipationS = c->numOr("abs_anticipation_s", d.absAnticipationS);
        e.control = n;
    }
    if (const Json* s = o.get("tc_style")) {
        if (s->is_string() && s->get<std::string>() == "road")
            e.tcStyleRoad = true;
        else if (s->is_string() && s->get<std::string>() == "race")
            e.tcStyleRoad = false;
        else
            throw std::runtime_error(o.at("tc_style") + " is not \"race\" or \"road\"");
    }
    if (const auto b = o.flag("tc_style_road"))
        e.tcStyleRoad = *b;
    if (!(e.tcRateHz > 0.0 && e.absRateHz > 0.0))
        throw std::runtime_error(o.path() + ": the TC and ABS rates must be positive");
}

void readWeb(DriverAidsConfig& c, const Obj& top) {
    const double version = top.numOr("version", kDriverAidsVersion);
    if (version != kDriverAidsVersion)
        throw std::runtime_error("driver aids: version " + std::to_string(version) + ", this sim reads 1");
    c.enabled = top.flag("enabled").value_or(true);
    c.autoShift = top.flag("auto_shift");
    c.autoClutch = top.flag("auto_clutch");
    if (const auto l = top.obj("levels")) {
        c.tcLevel = l->numOr("tc", c.tcLevel);
        c.tc2Level = l->numOr("tc2", c.tc2Level);
        if (const auto a = l->num("tc_slip_angle"))
            c.tcSlipAngleLevel = *a;
        c.absLevel = l->numOr("abs", c.absLevel);
    }
    if (const auto s = top.obj("steering")) {
        c.gamepadAssist = s->flag("gamepad_assist").value_or(c.gamepadAssist);
        c.rimSpeedDegS = s->numOr("rim_speed_deg_s", c.rimSpeedDegS);
        c.steerRatio = s->numOr("steer_ratio", c.steerRatio);
        if (const auto l = s->num("rim_lock_deg"))
            c.rimLockDeg = *l;
        if (const auto p = s->obj("controller")) {
            ControllerAssist n;
            n.assist = resolvedAssist(*p, c.controller.assist);
            n.steeringRate = p->numOr("steering_rate", c.controller.steeringRate);
            n.padYawSteady = p->numOr("pad_yaw_steady", c.controller.padYawSteady);
            n.padReturnRatio = p->numOr("pad_return_ratio", c.controller.padReturnRatio);
            n.padFreeWheel = p->numOr("pad_free_wheel", c.controller.padFreeWheel);
            n.padPure = p->flag("pad_pure").value_or(false);
            n.padTargetSlip = c.controller.padTargetSlip;
            if (const auto t = p->num("pad_target_slip"))
                n.padTargetSlip = *t;
            c.controller = n;
        }
        if (const auto k = s->obj("keyboard")) {
            c.keyboardUnsetSelfSteer.reset();
            KeyboardAssist n;
            n.assist = resolvedAssist(*k, c.keyboard.assist);
            n.riseScale = k->numOr("rise_scale", c.keyboard.riseScale);
            n.returnScale = k->numOr("return_scale", c.keyboard.returnScale);
            n.sensitivity = k->numOr("sensitivity", c.keyboard.sensitivity);
            c.keyboard = n;
        }
        if (const auto k = s->obj("keyboard_steer"))
            c.keyboardSteer = keyboardCurve(*k);
    }
    if (const auto car = top.obj("car")) {
        c.enduranceAbsMaps = car->flag("endurance_abs_maps").value_or(false);
        c.tcSlipAngleDial = car->flag("tc_slip_angle_dial").value_or(false);
        c.padLateralMu = car->numOr("pad_lateral_mu", c.padLateralMu);
        // The real car's own aids: its Pro preset's dials, or the flags the serializer writes
        if (const auto dials = car->obj("assist_dials"))
            if (const auto pro = dials->obj("pro")) {
                if (const auto tc = pro->num("tc_level"))
                    c.factoryTc = *tc > 0.0;
                if (const auto abs = pro->num("abs_level"))
                    c.factoryAbs = *abs > 0.0;
            }
        c.factoryTc = car->flag("factory_tc").value_or(c.factoryTc);
        c.factoryAbs = car->flag("factory_abs").value_or(c.factoryAbs);
        if (const auto e = car->obj("electronics"))
            electronicsOf(*e, c.electronics);
    }
}

void readFlat(DriverAidsConfig& c, const Obj& top) {
    c.enabled = top.flag("enabled").value_or(false);
    c.gamepadAssist = top.flag("steering_assist_enabled").value_or(c.gamepadAssist);
    c.tcLevel = top.numOr("tc_level", c.tcLevel);
    c.tc2Level = top.numOr("tc2_level", c.tc2Level);
    c.tcSlipAngleLevel = top.num("tc_slip_angle_level");
    c.absLevel = top.numOr("abs_level", c.absLevel);
    c.autoShift = top.flag("auto_shift");
    c.autoClutch = top.flag("auto_clutch");
    c.rimLockDeg = top.num("rim_lock_deg");
    c.steerRatio = top.numOr("steer_ratio", c.steerRatio);
    c.rimSpeedDegS = top.numOr("rim_speed_deg_s", c.rimSpeedDegS);
    c.padLateralMu = top.numOr("pad_lateral_mu", c.padLateralMu);
    c.factoryTc = !top.flag("is_non_factory_tc").value_or(false);
    c.factoryAbs = !top.flag("is_non_factory_abs").value_or(false);
    c.tcSlipAngleDial = top.flag("tc_slip_angle_dial").value_or(false);
    c.enduranceAbsMaps = top.flag("endurance_abs_maps").value_or(false);
    electronicsOf(top, c.electronics);
    // The keyboard: the sliders, then the ramp (the player's times, or the scales outright), then the car's
    // curve
    const auto kt = top.obj("keyboard_tuning");
    const auto ks = top.obj("keyboard_steer");
    const DeviceAssistTuning kbSliders = kt ? sliderTuning(*kt) : DeviceAssistTuning{};
    if (kt && kt->has("self_steer_strength"))
        c.keyboardUnsetSelfSteer.reset();
    else
        c.keyboardUnsetSelfSteer = kbSliders;
    KeyboardAssist kb = c.keyboard;
    kb.assist = kbSliders.resolve(true);
    if (ks) {
        const auto ramp = keyboardRampScales(ks->numOr("base_rise_s", kKbSteerRiseS),
                                             ks->numOr("base_return_s", kKbSteerReturnS), 1.0);
        kb.riseScale = ramp[0];
        kb.returnScale = ramp[1];
        if (const auto curve = ks->obj("curve"))
            c.keyboardSteer = keyboardCurve(*curve);
    }
    if (kt) {
        kb.riseScale = kt->numOr("rise_scale", kb.riseScale);
        kb.returnScale = kt->numOr("return_scale", kb.returnScale);
        kb.sensitivity = keyboardRampScales(1.0, 1.0, kt->numOr("sensitivity", 1.0))[2];
    }
    c.keyboard = kb;
    const auto pt = top.obj("pad_tuning");
    ControllerAssist pad;
    pad.assist = (pt ? sliderTuning(*pt) : DeviceAssistTuning{}).resolve(false);
    pad.steeringRate = pt ? pt->numOr("steering_rate", 1.0) : 1.0;
    pad.padYawSteady = pt ? pt->numOr("pad_yaw_steady", 0.0) : 0.0;
    pad.padReturnRatio = pt ? pt->numOr("pad_return_ratio", 1.0) : 1.0;
    pad.padFreeWheel = pt ? pt->numOr("pad_free_wheel", 0.0) : 0.0;
    pad.padPure = pt ? pt->flag("pad_pure").value_or(false) : false;
    pad.padTargetSlip = pt ? pt->num("pad_target_slip") : std::nullopt;
    c.controller = pad;
}

} // namespace

// ---- settings

DeviceAssistTuning DeviceAssistTuning::sanitized() const {
    const auto s = [](double v, double lo, double hi, double d) {
        return std::isfinite(v) ? js::min(hi, js::max(lo, v)) : d;
    };
    const DeviceAssistTuning d;
    DeviceAssistTuning t;
    t.selfSteerStrength = s(selfSteerStrength, 0.0, 1.0, d.selfSteerStrength);
    t.dampingStrength = s(dampingStrength, 0.0, 1.0, d.dampingStrength);
    t.speedSensitivity = s(speedSensitivity, 0.0, 1.0, d.speedSensitivity);
    t.slipLimitMargin = s(slipLimitMargin, -0.25, 0.03, d.slipLimitMargin);
    t.maxSelfSteerAngleDeg = s(maxSelfSteerAngleDeg, 5.0, 30.0, d.maxSelfSteerAngleDeg);
    return t;
}

DeviceAssist DeviceAssistTuning::resolve(bool keyboard) const {
    const DeviceAssistTuning t = sanitized();
    const double s = t.selfSteerStrength;
    const double d = t.dampingStrength;
    const double spd = t.speedSensitivity;
    DeviceAssist a;
    a.rateIncreaseWithSpeed = (1.0 - spd) * 0.2 - (keyboard ? 0.35 : 0.1);
    a.selfSteerResponse = s * 0.5 + 0.12;
    a.dampingStrength = d * 0.5 + 0.12;
    a.maxSelfSteerAngleDeg = t.maxSelfSteerAngleDeg;
    a.maxDynamicLimitReduction = 3.0 * s + 3.5;
    a.countersteerResponse = (1.0 - s) * 0.2 + 0.1;
    a.targetSlip =
        js::max(kMinAssistTargetSlip,
                js::min(kMaxAssistTargetSlip, kBaseAssistTargetSlip - (s - 0.5) * 0.04 + t.slipLimitMargin));
    return a;
}

double KeyboardSteerProfile::speedRate(double speedMs) const {
    const double lo = lowSpeedRate;
    const double hi = highSpeedRate;
    if (lo == hi)
        return lo;
    const double u = js::min(1.0, js::max(0.0, (speedMs - kKbLowSpeedMs) / (kKbHighSpeedMs - kKbLowSpeedMs)));
    const double s = u * u * (3.0 - 2.0 * u);
    return lo * aiPow(hi / lo, s);
}

std::array<double, 3> keyboardRampScales(double riseS, double returnS, double sensitivity) {
    const auto scale = [](double def, double s) { return std::isfinite(s) && s > 0.0 ? def / s : 1.0; };
    const double sens = std::isfinite(sensitivity)
                            ? js::min(kKbSteerSensitivityMax, js::max(kKbSteerSensitivityMin, sensitivity))
                            : 1.0;
    return {scale(kKbSteerRiseS, riseS), scale(kKbSteerReturnS, returnS), sens};
}

DriverAidsConfig::DriverAidsConfig() {
    const DeviceAssistTuning t;
    controller.assist = t.resolve(false);
    keyboard.assist = t.resolve(true);
    keyboardUnsetSelfSteer = t;
}

DriverAidsConfig DriverAidsConfig::fromJson(const std::string& json) {
    Json v;
    try {
        v = Json::parse(json);
    } catch (const Json::parse_error& e) {
        throw std::runtime_error(std::string("driver aids: ") + e.what());
    }
    const Obj top(v, "driver_aids");
    DriverAidsConfig c;
    if (top.has("version") || top.has("levels") || top.has("steering") || top.has("car"))
        readWeb(c, top);
    else
        readFlat(c, top);
    c.tcLevel = dial(c.tcLevel, 0.0);
    c.tc2Level = dial(c.tc2Level, 1.0);
    c.absLevel = dial(c.absLevel, 0.0);
    if (c.tcSlipAngleLevel)
        c.tcSlipAngleLevel = dial(*c.tcSlipAngleLevel, 0.0);
    if (!(c.rimSpeedDegS > 0.0 && c.steerRatio > 0.0 && (!c.rimLockDeg || *c.rimLockDeg > 0.0) &&
          c.padLateralMu > 0.0))
        throw std::runtime_error(
            "driver aids: the rim speed, steering ratio, rim lock and pad grip must be positive");
    if (!(c.controller.padYawSteady >= 0.0 && c.controller.padYawSteady <= 1.0 &&
          c.controller.padReturnRatio > 0.0 && std::isfinite(c.controller.padReturnRatio)))
        throw std::runtime_error("driver aids: pad_yaw_steady must be 0..1 and pad_return_ratio positive");
    if (!(c.controller.padFreeWheel >= 0.0 && c.controller.padFreeWheel <= 1.0))
        throw std::runtime_error("driver aids: pad_free_wheel must be 0..1");
    if (c.controller.padTargetSlip && !(*c.controller.padTargetSlip >= kMinAssistTargetSlip &&
                                        *c.controller.padTargetSlip <= kMaxPadTrialTargetSlip))
        throw std::runtime_error("driver aids: pad_target_slip must be 0.55..0.95");
    return c;
}

// ---- the steering assist

double SmoothTowards::get(double target, double dt, double rateMult) {
    const double lin2 = linearity * linearity;
    const double r = ((rate * rateMult) / (1.0 - 1.0 / (lin2 + 1.0 / 0.75))) * 0.5;
    const double diff = std::fabs((target - state) / range);
    const double adjusted = (diff * (1.0 - lin2) + lin2) * r;
    state += sign(target - state) * js::min(diff, dt * adjusted) * range;
    return state;
}

double PeakSlipEstimator::update(double base, const AxleSlip& slip, double initial, double fwdMs, double dt) {
    if (!(std::fabs(base - baseDeg) < 1e-6)) {
        baseDeg = base;
        smoother.state = base;
        fastLearningS = 0.0;
    }
    learn(slip, initial, fwdMs, dt);
    return smoother.state;
}

double PeakSlipEstimator::updateLive(double base, const AxleSlip& slip, double initial, double fwdMs,
                                     double dt) {
    const double offset = std::isfinite(baseDeg) ? smoother.state - baseDeg : 0.0;
    baseDeg = base;
    smoother.state = base + offset;
    learn(slip, initial, fwdMs, dt);
    smoother.state = aiClamp(smoother.state, 0.85 * base, 1.15 * base);
    return smoother.state;
}

void PeakSlipEstimator::learn(const AxleSlip& slip, double initial, double fwdMs, double dt) {
    if (slip.frontNdSlip > 0.25 && slip.frontNdSlip < 1.5 && fwdMs > 8.0 && slip.rearNdSlip > 0.1 &&
        slip.rearNdSlip < 1.5 && slip.frontOnRoad && slip.frontGrounded && std::fabs(initial) > 0.6 &&
        slip.frontSlipRatioAbs < 0.03) {
        double rateMult = 1.0;
        if (fastLearningS < 1.5) {
            fastLearningS += dt;
            rateMult = 4.0;
        }
        const double ideal = aiClamp(slip.frontSlipDeg / slip.frontNdSlip, 4.0, 14.0);
        smoother.get(ideal, dt, rateMult);
    }
}

SteeringInputs DriverDevices::steeringInputs(std::optional<SteeringSource> last) const {
    SteeringInputs base;
    base.steerLeft = steerLeft;
    base.steerRight = steerRight;
    SteeringInputs s = base;
    if (rim) {
        s.analog = steer;
        s.rim = true;
        return s;
    }
    if (kbSteer != 0.0) {
        s.keys = kbSteer;
        s.pad = padSteer;
        return s;
    }
    if (padSteer != 0.0) {
        s.pad = padSteer;
        s.keys = 0.0;
        return s;
    }
    if (steer != 0.0) {
        s.analog = steer;
        return s;
    }
    if (last == SteeringSource::Keyboard) {
        s.keys = 0.0;
        s.pad = 0.0;
    } else if (last == SteeringSource::Controller) {
        s.pad = 0.0;
    } else {
        s.analog = 0.0;
    }
    return s;
}

void SteeringAssist::reset() {
    engaged_ = false;
    keyboard_.reset();
    steering_.reset();
    absSteering_.reset();
    selfSteer_.reset();
    limit_.reset();
    grounded_.reset();
    counterIndicator_.reset();
    slideCatch_.reset();
    yawWashed_ = 0.0;
    steerWashed_ = 0.0;
    sliding_ = 0.0;
    handsOff_ = 0.0;
    counterRim_.reset();
    counterDemand_.reset();
    rearLast_.reset();
    rearRate_ = 0.0;
    pedalSlide_ = 0.0;
}

double SteeringAssist::steerStart(const SteeringInputs& inputs, bool controllerAssist, SteeringSource& source,
                                  double& keys) {
    keys = sign(inputs.keys.value_or(0.0));
    source = pickSource(keys, inputs);
    source_ = source;
    counterRim_.reset();
    counterDemand_.reset();
    if (source == SteeringSource::Direct || (source == SteeringSource::Controller && !controllerAssist)) {
        engaged_ = false;
        handsOff_ = 0.0;
        return source == SteeringSource::Controller
                   ? inputs.pad.value_or(0.0)
                   : inputs.analog.value_or(inputs.steerRight - inputs.steerLeft);
    }
    if (!engaged_)
        reset();
    engaged_ = true;
    return 0.0;
}

SteeringSource SteeringAssist::pickSource(double keys, const SteeringInputs& inputs) const {
    if (keys != 0.0)
        return SteeringSource::Keyboard;
    const bool keyboardBefore = source_ == SteeringSource::Keyboard && inputs.keys.has_value();
    if (keyboardBefore && std::fabs(keyboard_.state) > 1e-4)
        return SteeringSource::Keyboard;
    if (inputs.analog)
        return SteeringSource::Direct;
    if (inputs.pad)
        return keyboardBefore && std::fabs(*inputs.pad) <= kStickTakeover ? SteeringSource::Keyboard
                                                                          : SteeringSource::Controller;
    return inputs.keys ? SteeringSource::Keyboard : SteeringSource::Direct;
}

double SteeringAssist::update(double stick, double keys, SteeringSource source, const AssistCarState& car,
                              const DriverAidsConfig& cfg, double dt) {
    const ControllerAssist& controller = cfg.controller;
    const KeyboardAssist& keyboard = cfg.keyboard;
    const bool keyboardSteers = source == SteeringSource::Keyboard;
    const double lockDeg = car.maxSteerAngleRad * kRad2Deg;
    const double wbFactor = car.wheelbaseM / 2.5;
    const double speed = jsHypot(car.vxMs, car.vyMs);

    // The keys: a linear ramp, quicker back to centre than out of it, at the car's own pace
    const double kbDir = sign(keys);
    const KeyboardSteerProfile kbCar = cfg.keyboardSteer.value_or(KeyboardSteerProfile{});
    const double kbBaseMult =
        steeringRateMult(speed, lockDeg, kKeyboardRate, keyboard.assist.rateIncreaseWithSpeed);
    const double kbInMult = kbBaseMult * kbCar.speedRate(speed) * keyboard.sensitivity;
    const double kbOutMult = kbBaseMult * kbCar.returnRate;
    const double kbState = keyboard_.state;
    const bool kbCentring = std::fabs(kbState) - sign(kbState) * kbDir > 0.0;
    const double kb = keyboard_.get(
        kbDir, dt, kbCentring ? kbOutMult * (1.5 * keyboard.returnScale) : kbInMult * keyboard.riseScale);

    // Then the rounded smoother both share
    const double raw = aiClamp(stick + kb, -1.0, 1.0);
    const double st = steering_.state;
    const bool towardCentre = sign(raw) != sign(st) || std::fabs(raw) < std::fabs(st);
    const double rateMult = keyboardSteers ? (towardCentre ? kbOutMult * keyboard.returnScale : kbInMult)
                                           : steeringRateMult(speed, lockDeg, controller.steeringRate,
                                                              controller.assist.rateIncreaseWithSpeed);
    double centringRate = 1.0;
    if (rateMult > 0.0 && rateMult < 0.5 && towardCentre)
        centringRate = (rateMult * 0.5 + 0.25) / rateMult;
    if (!keyboardSteers && towardCentre && controller.padReturnRatio != 1.0)
        centringRate *= controller.padReturnRatio;
    double initial = steering_.get(raw, dt, rateMult * centringRate);
    double absInitial = absSteering_.get(std::fabs(raw), dt, rateMult * centringRate);

    // The axles' directions of travel in the body frame (deg, + = moving right)
    const double vx = std::fabs(car.vxMs);
    const double vRightFront = -car.vyMs + car.yawRateRadS * car.cgToFrontAxleM;
    const double vRightRear = -car.vyMs - car.yawRateRadS * car.cgToRearAxleM;
    // In a slide the stick counts as it is, held back by the rim's own speed only, unless it turns further
    // into it
    const bool furtherIn = std::fabs(raw) > std::fabs(initial) && sign(raw) != sign(vRightRear);
    if (sliding_ > 0.0 && !furtherIn) {
        initial = lerp(initial, raw, sliding_);
        absInitial = lerp(absInitial, std::fabs(raw), sliding_);
    }
    const double frontAngle = exact::atan2(vRightFront, vx) * kRad2Deg;
    const double rearAngle = exact::atan2(vRightRear, vx) * kRad2Deg;
    const double frontSpeed = jsHypot(car.vxMs, vRightFront);
    const double assistFadeIn = lerpInvSat(frontSpeed, 2.0 * wbFactor, 6.0 * wbFactor);
    const double midSpeedFade = lerpInvSat(speed, 10.0 * wbFactor, 20.0 * wbFactor);
    const double inputSign = sign(initial);

    const double base = car.frontPeakSlipRad * kRad2Deg;
    const double forward = js::max(0.0, car.vxMs);
    const bool v4Pad = car.rearsLimitKeys && !keyboardSteers;
    const double peakDeg = v4Pad ? padPeak_.updateLive(base, car.slip, initial, forward, dt)
                                 : peakSlip_.update(base, car.slip, initial, forward, dt);

    // Self-steer toward the rear axle's travel, with yaw damping
    const DeviceAssist& active = keyboardSteers ? keyboard.assist : controller.assist;
    const double frontGrounded = grounded_.get(car.slip.frontGrounded ? 1.0 : 0.0, dt, 1.0);
    const double selfSteerStrength = js::max(0.25, frontGrounded) * assistFadeIn;
    const double damping = -car.yawRateRadS * active.dampingStrength * 0.15 * (30.0 / lockDeg);
    double turned = selfSteerDeg(rearAngle, active, lockDeg);

    // The pad's free wheel
    const double pastPeak = keyboardSteers || controller.padFreeWheel <= 0.0 || speed < 1.0
                                ? 0.0
                                : lerpInvSat(std::fabs(rearAngle), peakDeg * kPadFreeWheelSlide[0],
                                             peakDeg * kPadFreeWheelSlide[1]);
    sliding_ = keyboardSteers ? 0.0 : js::max(pastPeak, sliding_ - dt / kPadFreeWheelHoldS);
    const double freeShare = sliding_ * controller.padFreeWheel;
    const double rearPeakDeg = car.slip.rearPeakDeg > 0.0 ? car.slip.rearPeakDeg : peakDeg;
    const bool rears = keyboardSteers ? car.rearsLimitKeys : controller.padFreeWheel > 0.0;
    const auto [frontHoldRaw, rearLimited, slides] =
        rearLimit(-inputSign, rearAngle, speed, rearPeakDeg, keyboardSteers, rears, dt);
    // A slide the pedals start is the driver's, stick or keys; full lock in a slide is a stick's alone
    const double pedals =
        pedalSlide(std::fabs(rearAngle) / js::max(1.0, rearPeakDeg), car.slip.rearNdSlip, dt);
    const double handsOffShare = 1.0 - clamp01(absInitial);
    const bool counterThumb = std::fabs(stick) > 1e-6 && sign(stick) == sign(vRightRear);
    const double pedalHandsOff =
        v4Pad && controller.padFreeWheel > 0.0 && !counterThumb ? pedals * handsOffShare : 0.0;
    const double freeAlign = freeShare * (1.0 - 0.65 * pedalHandsOff);
    handsOff_ = freeAlign * handsOffShare * assistFadeIn;
    const double most = js::min(lockDeg, active.maxSelfSteerAngleDeg);
    if (freeAlign > 0.0)
        turned = lerp(turned, aiClamp(frontAngle, -most, most), freeAlign);
    const double effDamping = damping * (1.0 - 0.65 * pedalHandsOff);
    const double freeRate = car.rearsLimitKeys ? kV4PadFreeWheelRate : kPadFreeWheelRate;
    const double ownSteer =
        aiClamp(selfSteer_.get(turned / lockDeg + effDamping, dt, lerp(1.0, freeRate, freeAlign)), -2.0, 2.0);
    const double selfSteer = ownSteer * selfSteerStrength;

    const double frontHold = frontHoldRaw * (1.0 - pedals);
    const double heldIn = keyboardSteers ? 0.0 : lerp(slides, pastPeak, pedals);
    const double atSpeed = lerpInvSat(speed, kPadFullLockSpeed[0], kPadFullLockSpeed[1]);
    const double letGo = heldIn * (1.0 - atSpeed);

    const bool agaDefault = v4Pad && controller.padFreeWheel <= 0.0;

    // The limit that keeps the fronts under their peak slip
    double targetSlip;
    if (!keyboardSteers) {
        if (controller.padTargetSlip && std::isfinite(*controller.padTargetSlip))
            targetSlip = aiClamp(*controller.padTargetSlip, kMinAssistTargetSlip, kMaxPadTrialTargetSlip);
        else if (agaDefault)
            targetSlip = v4AgaPadTargetSlip(active.targetSlip);
        else if (car.rearsLimitKeys)
            targetSlip = v4PadTargetSlip(active.targetSlip);
        else
            targetSlip = aiClamp(active.targetSlip, kMinAssistTargetSlip, kMaxAssistTargetSlip);
    } else {
        targetSlip = aiClamp(active.targetSlip, kMinAssistTargetSlip, kMaxAssistTargetSlip);
    }
    const double targetSlipDeg = peakDeg * targetSlip;
    const double maxLimitReduction =
        lerp(targetSlipDeg * 0.4, targetSlipDeg * 0.75, clamp01(active.maxDynamicLimitReduction / 10.0));
    const double angleSubLimit = lerp(maxLimitReduction, maxLimitReduction * 0.9, car.brake);
    const double easeDeg = angleSubLimit * 0.4;
    const double frontAway = clampEased(-inputSign * frontAngle, -lockDeg - 15.0, angleSubLimit,
                                        easeDeg / (lockDeg + 15.0 + angleSubLimit));

    // Countersteering
    const bool isCountersteering = std::fabs(initial) > 1e-6 && inputSign == sign(vRightRear);
    if (freeShare > 0.0 && isCountersteering && stick * inputSign > 0.0 && selfSteer * inputSign > 0.0) {
        const double target = aiClamp(selfSteer, -1.0, 1.0) * assistFadeIn;
        const double aligned = js::min(std::fabs(stick), std::fabs(initial)) / js::max(1e-6, absInitial);
        const double agreement = clamp01(js::min(aligned, std::fabs(rearAngle) / js::max(1.0, peakDeg)));
        counterRim_ =
            std::array<double, 4>{target, frontAngle / lockDeg, freeShare * assistFadeIn, agreement};
    }
    const double rawCounter =
        isCountersteering ? clampEased((std::fabs(rearAngle) - 4.5) / (10.0 - 4.5), 0.0, 1.0, 0.6) : 0.0;
    const double returnRate = lerp(0.8, 0.3, lerpInvSat(std::fabs(frontAngle - rearAngle), 2.0, 10.0));
    const double counterRate = rawCounter < counterIndicator_.state ? returnRate : 1.0;
    const double counter = counterIndicator_.get(rawCounter, dt, counterRate) * midSpeedFade;

    const double rearToward = inputSign * rearAngle;
    const double counterMult =
        lerp(lerpInvSat(rearToward, 0.0, 30.0) / 3.0 + 2.0 / 3.0, 1.0, active.countersteerResponse);
    // The yaw-rate guard (kept on the keyboard and an explicit free wheel; off on V4's default pad)
    const double yawTowardSteer = inputSign * car.yawRateRadS;
    const double maxYawRate = (1.1 * car.maxLateralAccel) / js::max(5.0, speed);
    const double yawExcessDeg =
        (js::max(0.0, yawTowardSteer - maxYawRate) * car.wheelbaseM * kRad2Deg) / js::max(5.0, speed);
    const double yawReduction = agaDefault ? 0.0 : 2.5 * yawExcessDeg;
    const double targetInward = targetSlipDeg - frontAway - yawReduction;
    const double rawTargetCounter =
        targetSlipDeg * (active.countersteerResponse * counterMult * 0.7 + 0.1) + rearToward;
    const double targetCounter = agaDefault ? rawTargetCounter : js::min(rawTargetCounter, targetInward);
    const double complianceDeg = -inputSign * car.frontComplianceRad * kRad2Deg;
    const double targetAngle = lerp(aiClamp(targetInward + complianceDeg, 0.0, lockDeg),
                                    aiClamp(targetCounter + complianceDeg, 0.0, lockDeg), counter);

    // No limit while sideways or backwards
    const double travelDeg = exact::atan2(car.vyMs, car.vxMs) * kRad2Deg;
    const double halfPi = std::numbers::pi / 2.0;
    const double notForward =
        aiPow(exact::sin(aiClamp(((travelDeg * 2.0) / 3.0) * kDeg2Rad, -halfPi, halfPi)), 16.0);
    double limitDeg = limit_.get(targetAngle, dt, 1.0);
    if (frontHold > 0.0) {
        const double follow = targetSlipDeg * (1.0 - rearLimited) + inputSign * frontAngle + complianceDeg;
        limitDeg = lerp(limitDeg, js::min(limitDeg, follow), frontHold);
    }
    double limit = lerp(limitDeg / lockDeg, 1.0, notForward);
    // Nor, with the pad's free wheel, on a stick held into a donut
    const bool slidingOut = std::fabs(initial) > 1e-6 && inputSign != sign(vRightRear);
    if (slidingOut && letGo > 0.0)
        limit = lerp(limit, 1.0, letGo);

    // The keyboard's slide catch
    const double rawSlide =
        keyboardSteers && slidingOut
            ? clampEased((std::fabs(rearAngle) - peakDeg) / (0.5 * peakDeg), 0.0, 1.0, 0.6)
            : 0.0;
    const double slideRate = rawSlide < slideCatch_.state ? 0.5 : 1.0;
    const double slide = slideCatch_.get(rawSlide, dt, slideRate) * midSpeedFade;

    // The stick takes the self-steer away, all of it at full; in a slide a thumb that only rests on it takes
    // little
    const double taken = lerp(absInitial, absInitial * absInitial, sliding_);
    double assisted = initial * limit * (1.0 - slide) + selfSteer - taken * selfSteer * (1.0 - slide);
    if (car.rearsLimitKeys && slidingOut && freeShare > 0.0 && pedals > 0.0 && atSpeed > 0.0) {
        const double away = -inputSign * frontAngle;
        const double beyond = lerpInvSat(away, angleSubLimit - 0.5 * easeDeg, angleSubLimit + 0.5 * easeDeg);
        const double follow =
            pedals * controller.padFreeWheel * pastPeak * atSpeed * beyond * (1.0 - notForward) * taken;
        const double requested = initial * js::max(0.0, targetSlipDeg - yawReduction);
        const double travel = aiClamp(frontAngle, -most, most) + inputSign * complianceDeg;
        const double held = (taken * travel + requested) / lockDeg + (1.0 - taken) * selfSteer;
        assisted = lerp(assisted, held, follow);
    }
    if (agaDefault && !controller.padPure && most > 0.0) {
        // Look ahead by about one rim reversal; only yaw beyond steady cornering predicts further slip
        const double excess = car.yawRateRadS - aiClamp(car.yawRateRadS, -maxYawRate, maxYawRate);
        const double projected = rearAngle - 0.30 * excess * kRad2Deg;
        const double lockS = cfg.rimLockDeg.value_or(lockDeg * cfg.steerRatio) / cfg.rimSpeedDegS;
        // Slow racks need the same head start as a low-grip surface
        const double early = js::max(clamp01(car.wetness), lerpInvSat(lockS, 0.32, 0.6));
        const double risk = lerpInvSat(std::fabs(projected), lerp(10.0, 3.0, early), lerp(21.0, 9.0, early));
        const double recovery = risk * risk * (3.0 - 2.0 * risk) * midSpeedFade * (1.0 - notForward);
        const double align = aiClamp(frontAngle - 0.08 * excess * kRad2Deg, -most, most) / lockDeg;
        assisted = lerp(assisted, align, recovery);
    }
    double steady = 0.0;
    if (!keyboardSteers && controller.padYawSteady > 0.0) {
        steady = yawSteadying(car, assisted, controller.padYawSteady, speed, lockDeg, absInitial, dt);
        assisted += steady;
    }
    // In a V4 catch the rim already follows the free wheel: the stick adds only the angle left beyond it
    if (car.rearsLimitKeys && counterRim_) {
        const double caught = selfSteer + initial * js::max(0.0, limit - std::fabs(selfSteer));
        counterDemand_ = lerp(initial, aiClamp(caught + steady, -1.0, 1.0), assistFadeIn);
    }
    const double processed = aiClamp(assisted, -1.0, 1.0);
    return aiClamp(lerp(initial, processed, assistFadeIn), -1.0, 1.0);
}

std::array<double, 3> SteeringAssist::rearLimit(double outward, double rearAngle, double speed,
                                                double peakDeg, bool keys, bool on, double dt) {
    if (!on) {
        rearLast_.reset();
        rearRate_ = 0.0;
        return {0.0, 0.0, 0.0};
    }
    const double last = rearLast_.value_or(rearAngle);
    rearLast_ = rearAngle;
    rearRate_ += ((rearAngle - last) / dt - rearRate_) * js::min(1.0, dt / kPadRearRateS);
    const double share = outward * rearAngle / js::max(1.0, peakDeg);
    const double rate = outward * rearRate_ / js::max(1.0, peakDeg);
    const double past = lerpInvSat(share, kPadFreeWheelSlide[0], kPadFreeWheelSlide[1]);
    const double slides =
        js::min(past, lerpInvSat(share + kPadLetGoLeadS * js::max(0.0, rate), kPadLetGo[0], kPadLetGo[1]));
    const double hold = keys ? kKeyFrontHold : kPadFrontHold;
    const std::array<double, 2> lim = keys ? kKeyRearLimit : kPadRearLimit;
    const double lead = keys ? kKeyRearLimitLeadS : kPadRearLimitLeadS;
    const double ahead = share + lead * rate;
    const double fast = lerpInvSat(speed, kPadRearLimitSpeed[0], kPadRearLimitSpeed[1]);
    return {lerpInvSat(ahead, hold, lim[0]) * fast, lerpInvSat(ahead, lim[0], lim[1]), slides};
}

double SteeringAssist::pedalSlide(double sideways, double slip, double dt) {
    const double now = slip > kPadPedalSlideSlip
                           ? lerpInvSat(js::min(1.0, sideways / slip), kPadPedalSlide[0], kPadPedalSlide[1])
                           : 0.0;
    const double kept =
        sideways < kPadRearLimit[0] ? js::max(0.0, pedalSlide_ - dt / kPadPedalSlideHoldS) : pedalSlide_;
    pedalSlide_ = js::max(now, kept);
    return pedalSlide_;
}

double SteeringAssist::yawSteadying(const AssistCarState& car, double steer, double level, double speed,
                                    double lockDeg, double absStick, double dt) {
    const double r = car.yawRateRadS;
    const double delta = steer * car.maxSteerAngleRad;
    const double a = js::min(1.0, dt / kPadYawSteadyWashoutS);
    yawWashed_ += (r - yawWashed_) * a;
    steerWashed_ += (delta - steerWashed_) * a;
    const double v = js::max(speed, 1.0);
    const double gain = v / (car.wheelbaseM + kPadYawSteadyUndersteer * v * v);
    const double swing = (r - yawWashed_) - gain * (delta - steerWashed_);
    const double s = lerpInvSat(speed, kPadYawSteadyFromMs, kPadYawSteadyFullMs);
    const double schedule = s * s * (3.0 - 2.0 * s) * js::max(1.0, speed / kPadYawSteadyFullMs);
    const double fade =
        (1.0 - clamp01(absStick)) *
        (1.0 - lerpInvSat(car.slip.frontNdSlip, kPadYawSteadySlipFade[0], kPadYawSteadySlipFade[1]));
    const double cap = kPadYawSteadyCapShare * lockDeg;
    return aiClamp(-level * schedule * kPadYawSteadyDegPerRadS * swing, -cap, cap) * fade / lockDeg;
}

// ---- the driver layer

DriverAids::DriverAids(DriverAidsConfig c, VehiclePhysics& v) : config(std::move(c)) {
    if (config.keyboardUnsetSelfSteer) {
        DeviceAssistTuning t = *config.keyboardUnsetSelfSteer;
        t.selfSteerStrength = kV4KeyboardSelfSteerStrength;
        config.keyboard.assist = t.resolve(true);
    }
    reset(v);
    syncGearbox(v);
}

void DriverAids::reset(const VehiclePhysics& v) {
    assist_.reset();
    assist_.padPeak_ = PeakSlipEstimator{};
    steerCmd_ = 0.0;
    tcCut_ = 1.0;
    tcTrim_ = 0.0;
    absCut_ = 1.0;
    absWheelCut_ = {1.0, 1.0, 1.0, 1.0};
    absWheelOutCut_ = {1.0, 1.0, 1.0, 1.0};
    absPulsePhase_ = 0.0;
    for (std::size_t i = 0; i < 4; i++)
        prevWheelOmega_[i] = v.wheels[i].omega;
    lastAxMs2_ = 0.0;
    lastAyMs2_ = 0.0;
    driveHoldS_ = 0.0;
    wasBraking_ = false;
    cornerHoldS_ = 0.0;
    brakedOrCornered_ = false;
}

void DriverAids::syncGearbox(VehiclePhysics& v) const {
    if (config.autoShift)
        v.autoShift = *config.autoShift;
    if (config.autoClutch)
        v.autoClutch = *config.autoClutch;
}

double DriverAids::rimLockDeg(const VehiclePhysics& v) const {
    return config.rimLockDeg.value_or(v.config.chassis.maxRoadWheelDeg * config.steerRatio);
}

double DriverAids::rimSpeedDegS() const {
    const double hands = config.rimSpeedDegS;
    return lerp(hands, js::max(hands, kFreeRimSpeedDegS), assist_.handsOff_);
}

double DriverAids::turnRim(double want, double lock, double h) const {
    const double current = steerCmd_;
    const double step = (rimSpeedDegS() / lock) * h;
    const double ordinary = current + aiClamp(want - current, -step, step);
    if (!assist_.counterRim_)
        return ordinary;
    const auto [target, front, share, agreement] = *assist_.counterRim_;
    // Work in the direction of the catch: the stick can ask for more angle, but taking hold mustn't pull the
    // wheel short of where the tyres would put it
    const double dir = sign(target);
    const double remaining = (target - current) * dir;
    const double request = assist_.counterDemand_.value_or(want);
    const double demand = js::max(remaining, (request - current) * dir);
    const double hands = config.rimSpeedDegS;
    const double freeStep = (lerp(hands, js::max(hands, kFreeRimSpeedDegS), share) / lock) * h;
    const double handStep = (hands / lock) * h;
    if (freeStep <= 0.0)
        return ordinary;
    const double alignment = js::min(remaining, (front - current) * dir);
    const double timeFree = clamp01(alignment / freeStep);
    const double timeOrdinary = aiClamp((remaining - timeFree * freeStep) / step, 0.0, 1.0 - timeFree);
    const double travel = lerp(handStep, freeStep, timeFree) + (step - handStep) * timeOrdinary;
    const double caught = current + dir * aiClamp(demand, -step, travel);
    const double blend = js::min(agreement, js::min(std::fabs(target), share) / freeStep);
    return lerp(ordinary, caught, blend);
}

AssistCarState DriverAids::assistState(const VehiclePhysics& v, double brake, double padLateralMu) {
    const auto& td = v.tyre(0).data;
    const double fla = td.modelData.frictionLimitAngle && *td.modelData.frictionLimitAngle > 0.0
                           ? *td.modelData.frictionLimitAngle
                           : kDefaultFrictionLimitAngleDeg;
    const WetTyreTraits& traits = td.wetTraits ? *td.wetTraits : kSlickTraits;
    const auto& w = v.wheels;
    const double wetMu = traits.dryGrip * (v.waterMm > 0.0 ? wetGripFactor(traits, v.waterMm, v.speedMs(),
                                                                           v.realism.wetSeverity,
                                                                           0.5 * (w[0].wear + w[1].wear))
                                                           : 1.0);
    const double fz = w[0].fz + w[1].fz;
    const double frontPeak = fz > 0.0 && w[0].peakSlipAngleRad > 0.0 && w[1].peakSlipAngleRad > 0.0
                                 ? (w[0].fz * w[0].peakSlipAngleRad + w[1].fz * w[1].peakSlipAngleRad) / fz
                                 : fla * kDeg2Rad;
    const double leastBent = std::fabs(w[0].complianceRad) < std::fabs(w[1].complianceRad)
                                 ? w[0].complianceRad
                                 : w[1].complianceRad;
    AssistCarState s;
    s.vxMs = v.velocity.dot(v.ez);
    s.vyMs = v.velocity.dot(v.ex);
    s.yawRateRadS = -v.angularVelocity.dot(v.ey);
    s.cgToFrontAxleM = v.cgToFrontM;
    s.cgToRearAxleM = v.cgToRearM;
    s.wheelbaseM = v.wheelbaseM;
    s.maxSteerAngleRad = v.maxSteerRad;
    s.frontPeakSlipRad = frontPeak;
    s.brake = brake;
    s.maxLateralAccel = padLateralMu * wetMu * (kG + v.telemetry.downforceN / v.totalMassKg);
    s.slip = axleSlipOf(v);
    s.frontComplianceRad = -leastBent;
    s.wetness = v.wetness;
    s.rearsLimitKeys = true;
    return s;
}

void DriverAids::beforeStep(const VehiclePhysics& v) {
    velocityBefore_ = {v.velocity.x, v.velocity.y, v.velocity.z};
}

void DriverAids::afterStep(const VehiclePhysics& v, double dt) {
    if (dt > 0.0) {
        const double dx = v.velocity.x - velocityBefore_[0];
        const double dy = v.velocity.y - velocityBefore_[1];
        const double dz = v.velocity.z - velocityBefore_[2];
        lastAxMs2_ = (dx * v.ez.x + dy * v.ez.y + dz * v.ez.z) / dt;
        lastAyMs2_ = (dx * v.ex.x + dy * v.ex.y + dz * v.ex.z) / dt;
    }
}

bool DriverAids::driveDownshift(VehiclePhysics& v, const VehicleInputs& vin, double h) {
    const bool braking = vin.brake > kDriveDownshiftBraking;
    if (braking && !wasBraking_)
        driveHoldS_ = 0.0;
    wasBraking_ = braking;
    const bool turning =
        std::fabs(lastAyMs2_) > kDriveDownshiftCornerG * kG ||
        std::fabs(v.velocity.dot(v.ex)) > kDriveDownshiftSlideTan * std::fabs(v.velocity.dot(v.ez));
    cornerHoldS_ = turning ? kDriveDownshiftCornerHoldS : js::max(0.0, cornerHoldS_ - h);
    if (vin.brake > kAutoBrakeDownshiftPedal || cornerHoldS_ > 0.0)
        brakedOrCornered_ = true;
    else if (!braking && vin.throttle >= kDriveDownshiftThrottle)
        brakedOrCornered_ = false;
    driveHoldS_ = js::max(0.0, driveHoldS_ - h);
    if (!v.autoShift || driveHoldS_ > 0.0)
        return false;
    if (vin.throttle >= kDriveDownshiftThrottle || vin.shiftUp == true || vin.shiftDown == true ||
        vin.selectGear)
        return false;
    const int gear = v.gear;
    const AutoShiftSchedule sched = v.autoShiftSchedule;
    if (gear < 2 || !(sched.upshiftRpm > 0.0) || v.shiftTimer > 0.0 || v.pendingShift != 0 ||
        v.patternLockS > 0.0)
        return false;
    if (v.sinceUpshiftS < kDriveDownshiftHoldS || v.sinceDownshiftS < kDriveDownshiftAfterDownshiftS ||
        v.clutchEngagement < 0.99)
        return false;
    bool grounded = false;
    double spin = -std::numeric_limits<double>::infinity();
    for (const std::size_t i : v.allDrivenWheels) {
        grounded = grounded || v.wheels[i].fz > 1.0;
        spin = js::max(spin, v.wheels[i].slipRatio);
    }
    if (!grounded || spin > kDriveDownshiftSpin)
        return false;
    v.updateBasis();
    const double speed = v.speedMs();
    const double road = v.roadRpm(gear, std::nullopt);
    const double lower = v.roadRpm(gear - 1, std::nullopt);
    const double ceiling = sched.upshiftRpm - sched.downshiftMarginRpm;
    // Where the gear below will be after the hold, at the car's present acceleration
    const double gain = speed > 1.0 ? 1.0 + js::max(0.0, lastAxMs2_) * kDriveDownshiftHoldS / speed : 1.0;
    if (!(road > 0.0) || !(lower < ceiling) || lower * gain >= ceiling)
        return false;
    const auto powerIn = [&](int g, double rpm) {
        return v.luts.power.evaluate(rpm) * (v.luts.torqueByGear ? v.luts.torqueByGear->evaluate(g) : 1.0);
    };
    const double here = powerIn(gear, road);
    const double below = powerIn(gear - 1, lower);
    if (!(here > 0.0) || below < kDriveDownshiftPowerGain * here)
        return false;
    if (!v.autoDownshiftSuits(braking || brakedOrCornered_) || !v.autoRequestShift(gear - 1))
        return false;
    driveHoldS_ = kDriveDownshiftHoldS;
    return true;
}

VehicleInputs DriverAids::command(const VehiclePhysics& v, const VehicleInputs& raw,
                                  const DriverDevices& devices, double lastSteer, double h) {
    if (assist_.padTyreIndex_ != v.tyreIndex) {
        assist_.padTyreIndex_ = v.tyreIndex;
        assist_.padPeak_ = PeakSlipEstimator{};
    }
    const SteeringInputs inputs = devices.steeringInputs(assist_.source());
    const double mu = config.padLateralMu;
    const double want = aiClamp(assist_.steer(
                                    inputs, raw.brake, config.gamepadAssist, config,
                                    [&](double b) { return assistState(v, b, mu); }, h),
                                -1.0, 1.0);
    // A wheel's rim reaches the rack as the hands turn it; anything else no faster than the rim's speed, but
    // for the share of it the pad's free wheel leaves to the tyres
    double steer =
        inputs.rim && assist_.source() == SteeringSource::Direct ? want : turnRim(want, rimLockDeg(v), h);
    const Aids aids = electronicAids(v, raw.throttle, raw.brake, lastSteer, h);
    if (!std::isfinite(steer))
        steer = 0.0;
    steerCmd_ = steer;
    VehicleInputs out = raw;
    out.throttle = aids.throttle;
    out.ignitionCut = raw.ignitionCut ? js::min(*raw.ignitionCut, aids.ignitionCut) : aids.ignitionCut;
    out.brakeWheelScale = aids.brakeScale;
    out.steer = steer;
    return out;
}

double DriverAids::tcTarget(const VehiclePhysics& v, std::size_t level) const {
    if (config.electronics.tcLevels)
        return (*config.electronics.tcLevels)[12 - level];
    const auto [dl, dr] = v.drivenWheels;
    const double peak = 0.5 * (v.wheels[dl].nominalPeakDriveSlip + v.wheels[dr].nominalPeakDriveSlip);
    return js::round(tcShare(level) * peak * 1000.0) / 1000.0;
}

double DriverAids::tcShare(std::size_t level) const {
    return kTcV4LevelPeakShare[level - 1];
}

DriverAids::Aids DriverAids::electronicAids(const VehiclePhysics& v, double throttleIn, double brake,
                                            double lastSteer, double h) {
    const DriverAidsConfig& cfg = config;
    const Electronics& elec = cfg.electronics;
    const AidControl& ctl = elec.control;
    const auto& w = v.wheels;
    const double speed = v.speedMs();
    double throttle = throttleIn;
    double ignitionCut = 1.0;

    // ---- the two-stage TC
    const double tcLv = cfg.tcLevel;
    const double tcBaseTarget = tcLv > 0.0 ? tcTarget(v, static_cast<std::size_t>(tcLv)) : 0.0;
    if (tcBaseTarget > 0.0) {
        const auto [tightGain, tightExp, tightFloor] = elec.tcLateralTightening;
        const double gLat = std::fabs(lastAyMs2_) / kG;
        const auto& fl = v.tyre(0).data.modelData.frictionLimitAngle;
        const double fla = fl && *fl > 0.0 ? *fl : kDefaultFrictionLimitAngleDeg;
        const double fallbackSa = js::max(0.05, fla * kDeg2Rad);
        const auto [dl, dr] = v.drivenWheels;
        TcDynamicPeakOut peakOut;
        computeTcDynamicPeak(tcBaseTarget, w[dl].peakDriveSlipRatio, w[dr].peakDriveSlipRatio,
                             w[dl].nominalPeakDriveSlip, w[dr].nominalPeakDriveSlip, w[dl].gripState,
                             w[dr].gripState, w[dl].peakSlipAngleRad, w[dr].peakSlipAngleRad, fallbackSa,
                             peakOut);
        const double saDriven =
            js::max(std::fabs(w[dl].slipAngleRad), std::fabs(w[dr].slipAngleRad)) / peakOut.peakSlipAngleRad;
        const std::optional<std::array<double, 2>> slide =
            v.waterMm > 0.0 ? std::optional(ctl.tcWetSlide) : elec.tcDryRearSlide;
        double slideGain = slide ? (*slide)[0] : 0.0;
        double slideFrom = slide ? (*slide)[1] : 0.0;
        const double lightTc = js::min(1.0, (tcLv - 1.0) / (kTcSlideFullFromLevel - 1.0));
        double v4CornerShare = 1.0;
        if (cfg.tcSlipAngleDial) {
            const double lvl = dial(cfg.tcSlipAngleLevel.value_or(tcLv), 0.0);
            const std::array<double, 2> own = slide.value_or(ctl.tcWetSlide);
            const double n = (lvl - 1.0) / 11.0;
            slideGain = lvl > 0.0 ? own[0] * (0.45 + 1.1 * n) : 0.0;
            slideFrom = own[1] * (1.45 - 0.9 * n);
            const double dialTcScale = lerp(0.25, 1.0, lightTc);
            v4CornerShare = lvl > 0.0 ? dialTcScale * (0.40 + 0.60 * n) : 0.0;
        }
        if (!cfg.tcSlipAngleDial)
            slideGain *= lightTc;
        const double slideTerm = slideGain > 0.0 ? slideGain * js::max(0.0, saDriven - slideFrom) : 0.0;
        const double latGFactor = js::max(tightFloor, 1.0 - tightGain * aiPow(gLat, tightExp));
        const double latFactor = js::max(tightFloor, 1.0 - tightGain * aiPow(gLat, tightExp) - slideTerm);
        const double rimDeg = std::fabs(lastSteer) * v.config.chassis.maxRoadWheelDeg * cfg.steerRatio;
        const double steerFactor = elec.tcSteerTightening
                                       ? 1.0 - (1.0 - (*elec.tcSteerTightening)[1]) * lightTc *
                                                   js::min(1.0, rimDeg / (*elec.tcSteerTightening)[0])
                                       : 1.0;
        const double latSteer = js::max(tightFloor, latFactor * steerFactor);
        double tcEffTarget = tcBaseTarget * peakOut.targetScale * latSteer;
        double stageASlip = ctl.tcStageASlip;
        double releaseShare = ctl.tcReleaseShare;
        const bool nonFactory = !cfg.factoryTc && !elec.tcStyleRoad;
        // V4 aims every car's TC at the level's one share
        const double nf = 1.0;
        const double driverWet = aiClamp(v.wetness, 0.0, 1.0);
        {
            const double share = tcShare(static_cast<std::size_t>(tcLv));
            const double live = peakOut.peakDriveSlip;
            const double lowGrip = lowGripSlipScale(js::min(w[dl].gripState, w[dr].gripState));
            const double lateral = js::min(1.0, js::max(0.0, saDriven));
            // V4 dry: slip-ratio-first at TC 1-3, ramping tighter toward TC 12
            double dryCorner;
            if (tcLv <= 3.0 && !elec.tcStyleRoad) {
                // The weighted axle reading understates a spinning inside wheel: reserve up to 16 % of the
                // target as the two wheels diverge
                const double split = std::fabs(w[dl].slipRatio - w[dr].slipRatio) / js::max(0.04, live);
                const double reserve =
                    0.16 * lightTc * lerpInvSat(split, 0.2, 0.65) * clamp01(speed / kTcBlendMs);
                const std::optional<double> setting =
                    cfg.tcSlipAngleDial ? std::optional(dial(cfg.tcSlipAngleLevel.value_or(tcLv), 0.0))
                                        : std::nullopt;
                dryCorner = raceCornerFactor(tcLv, setting, saDriven) * (1.0 - reserve);
            } else {
                dryCorner = v4DryTcCornerFactor(tcLv, v4CornerShare, saDriven);
            }
            const double v4DryLatG = lerp(1.0, latGFactor, aiPow(clamp01((tcLv - 3.0) / 9.0), 0.8));
            tcEffTarget = share * nf * live * lowGrip * v4DryLatG * dryCorner * steerFactor;
            // On a wet road the level is its share of the live peak, less what the slip angle takes
            const double combined = 1.0 - lightTc * (1.0 - tcCombinedShare(share, lateral));
            const double wetTarget = share * nf * live * lowGrip * combined * latSteer;
            tcEffTarget += (wetTarget - tcEffTarget) * driverWet;
            stageASlip *= 1.0 - driverWet * (1.0 - js::min(1.0, (live * share) / tcBaseTarget));
            releaseShare *= 1.0 - driverWet * (1.0 - kTcWetReleaseShare);
        }
        if (nonFactory)
            stageASlip *= kNfTcStageASlipScale;
        // The driven axle's weighted slip (slip speed under `kTcBlendMs`)
        const bool lowSpeed = speed < kTcBlendMs;
        const auto wheelSlip = [&](std::size_t i) {
            return lowSpeed ? js::max(0.0, w[i].omega * w[i].rollingRadius - w[i].vx) / kTcBlendMs
                            : js::max(0.0, w[i].slipRatio);
        };
        const auto axleSlip = [&](std::size_t l, std::size_t r) {
            const double kl = wheelSlip(l);
            const double kr = wheelSlip(r);
            return ctl.tcSlipMaxWeight * js::max(kl, kr) + ctl.tcSlipMeanWeight * (0.5 * (kl + kr));
        };
        double kDriven = axleSlip(dl, dr);
        if (v.coupledWheels)
            kDriven = js::max(kDriven, axleSlip((*v.coupledWheels)[0], (*v.coupledWheels)[1]));
        const double eTc = js::max(0.0, kDriven - tcEffTarget);
        const double tc2 = aiClamp(cfg.tc2Level, 1.0, 12.0);
        const double tc2Norm = (tc2 - 1.0) / 11.0;
        const double stageACutScale = nonFactory ? kNfTcStageACutScale : 1.0;
        const double stageACut =
            js::min(1.0, eTc / stageASlip) * ctl.tcStageACut * stageACutScale * (0.55 + 0.45 * tc2Norm);
        const double peak = js::max(0.04, peakOut.peakDriveSlip);
        const double stageBScale = nonFactory ? kNfTcStageBSlopeScale : 1.0;
        const double stageBCut = eTc > stageASlip
                                     ? ((eTc - stageASlip) / peak) *
                                           (ctl.tcStageBSlope + ctl.tcStageBSlopeTc2 * tc2Norm) * stageBScale
                                     : 0.0;
        const double baseFloor = ctl.tcFloor - ctl.tcFloorPerTc2 * tc2;
        const double minThrottleShare = js::max(0.05, nonFactory ? baseFloor * kNfTcFloorScale : baseFloor);
        if (elec.tcStyleRoad) {
            const double want = eTc > 0.0 ? js::max(kRoadTcFloor, 1.0 - eTc / kRoadTcFullCloseSlip) : 1.0;
            const double rate = want < tcCut_ ? kRoadTcApplyHz : kRoadTcReleaseHz;
            tcCut_ += (want - tcCut_) * js::min(1.0, rate * h);
            throttle = throttleIn * tcCut_;
        } else {
            double want = eTc > 0.0 ? js::max(minThrottleShare, 1.0 - stageACut - stageBCut) : 1.0;
            const double over = aiClamp((kDriven - tcEffTarget) / peak, -1.0, 0.5);
            if (tcLv <= 3.0 && driverWet < 1.0) {
                if (trimLoaded(v))
                    tcTrim_ = raceTrim(tcTrim_, tcLv, driverWet, over, minThrottleShare,
                                       (0.55 + 0.45 * tc2Norm) * h);
            } else {
                const double holdRate = lerp(v4DryTcHoldRate(tcLv), kTcV4HoldRate, driverWet);
                tcTrim_ = aiClamp(tcTrim_ + holdRate * (0.55 + 0.45 * tc2Norm) * over * h, 0.0,
                                  1.0 - minThrottleShare);
            }
            want = js::max(minThrottleShare, want - tcTrim_);
            const double tcRate = elec.tcRateHz;
            const double releaseRate = tcRate * releaseShare;
            const double rate = want < tcCut_ ? tcRate : releaseRate;
            tcCut_ += (want - tcCut_) * js::min(1.0, rate * h);
            ignitionCut = tcCut_;
        }
    } else {
        tcCut_ = 1.0;
        tcTrim_ = 0.0;
    }

    // ---- the four-channel ABS on each tyre's live peak
    const double absLv = cfg.absLevel;
    const auto li = static_cast<std::size_t>(absLv);
    const std::optional<std::array<double, 3>> carMap =
        cfg.enduranceAbsMaps && li > 0 ? std::optional(kEnduranceAbsMaps[li - 1]) : std::nullopt;
    const bool factoryAbs = cfg.factoryAbs;
    const double absWetBlend = aiClamp(js::max(v.wetness, v.waterMm / 1.0), 0.0, 1.0);
    const double minFrontGrip = js::min(w[0].gripState, w[1].gripState);
    const double factoryLowGripBlend = js::max(absWetBlend, aiClamp((0.95 - minFrontGrip) / 0.08, 0.0, 1.0));
    std::optional<std::array<double, 3>> absMap;
    if (li > 0) {
        const double baseShare = kAbsLevelPeakShare[li - 1];
        const double share =
            factoryAbs ? baseShare
                       : kNfAbsV4PeakShare[li - 1] + (baseShare - kNfAbsV4PeakShare[li - 1]) * absWetBlend;
        absMap = carMap ? std::array<double, 3>{share, (share * (*carMap)[1]) / (*carMap)[0], (*carMap)[2]}
                        : std::array<double, 3>{share, share, 1.0};
    }
    if (absCut_ == 1.0) {
        absWheelCut_ = {1.0, 1.0, 1.0, 1.0};
        absWheelOutCut_ = {1.0, 1.0, 1.0, 1.0};
        absPulsePhase_ = 0.0;
    }
    if (absMap && speed > kAbsMinSpeedMs && brake > 0.01) {
        const std::array<double, 3> map = *absMap;
        const double wetBlend = absWetBlend;
        const double absRate =
            factoryAbs ? elec.absRateHz
                       : js::min(elec.absRateHz,
                                 kNfAbsV4MaxRateHz + (kNfAbsMaxRateWet - kNfAbsV4MaxRateHz) * wetBlend);
        const auto [guardGain, guardDeadband, guardFloor] = elec.absRearSlipAngleGuard;
        const double carDecel = js::max(0.0, -lastAxMs2_);
        const double reapply =
            factoryAbs ? map[2]
                       : map[2] * (kNfAbsV4Reapply + (kNfAbsReapplyWet - kNfAbsV4Reapply) * wetBlend);
        const double anticipation =
            factoryAbs
                ? ctl.absAnticipationS * (kFAbsAnticipationDry +
                                          (kFAbsAnticipationWet - kFAbsAnticipationDry) * factoryLowGripBlend)
                : ctl.absAnticipationS *
                      (kNfAbsAnticipationDry + (kNfAbsAnticipationWet - kNfAbsAnticipationDry) * wetBlend);
        const double pulseHz = factoryAbs ? kFAbsPulseHz : kNfAbsPulseHz;
        const double ventDuty = factoryAbs ? kFAbsVentDuty : kNfAbsVentDuty;
        // A car's own ABS on V4 vents as shallowly as the add-on one
        const double ventDepthDry = kNfAbsV4VentDepth;
        const double ventDepth = ventDepthDry * (1.0 - wetBlend);
        const bool inVentWindow =
            pulseHz > 0.0 && ventDepth > 0.0 && absCut_ < 0.995 && absPulsePhase_ < ventDuty;
        double minCut = 1.0;
        // The most pressure a rear gets: what its slip angle leaves of its share
        std::array<double, 4> rearCap{1.0, 1.0, 1.0, 1.0};
        AbsChannelStepOut stepOut;
        for (std::size_t i = 0; i < 4; i++) {
            const WheelState& wi = w[i];
            const double wheelAccel = (wi.omega - prevWheelOmega_[i]) / js::max(1e-4, h);
            const double share = map[i >= 2 ? 1 : 0];
            double rearLatGuard =
                i >= 2 ? js::max(guardFloor,
                                 1.0 - guardGain * js::max(0.0, std::fabs(wi.slipAngleRad) - guardDeadband))
                       : 1.0;
            if (i >= 2 && wi.peakSlipAngleRad > 0.0) {
                const double lateral = js::min(1.0, std::fabs(wi.slipAngleRad) / wi.peakSlipAngleRad);
                rearLatGuard = js::min(rearLatGuard, tcCombinedShare(share, lateral));
                rearCap[i] = js::max(ctl.absFloor, rearLatGuard);
            }
            AbsTargetInput target;
            target.peakBrakeSlip = wi.peakBrakeSlipRatio;
            target.nominalPeakBrakeSlip = wi.nominalPeakBrakeSlip;
            target.gripState = wi.gripState;
            target.rearLatGuard = rearLatGuard;
            target.mapShare = share;
            target.tableTarget = 0.0;
            const double effTarget = computeAbsWheelTarget(target);
            AbsChannelStepInput in;
            in.currentCut = absWheelCut_[i];
            in.slipLock = absWheelSlip(wi.slipRatio, wi.fz, wi.vx, wi.omega, wi.rollingRadius);
            in.wheelAccelRadS2 = wheelAccel;
            in.carDecelRadS2 = carDecel / js::max(0.15, wi.rollingRadius);
            in.rollingRadiusM = wi.rollingRadius;
            in.speedMs = speed;
            in.effTarget = effTarget;
            in.gripState = wi.gripState;
            in.absRateHz = absRate;
            in.absApplyShare = ctl.absApplyShare;
            in.absReleaseShare = ctl.absReleaseShare;
            in.reapplyScale = reapply;
            in.absGain = ctl.absGain;
            in.absFloor = ctl.absFloor;
            in.absAnticipationS = anticipation;
            in.h = h;
            in.decelGateShare = kNfAbsV4DecelGateShare;
            stepAbsChannelValve(in, stepOut);
            // While the outlet vents, the inlet stays shut
            absWheelCut_[i] = inVentWindow && stepOut.cut > absWheelCut_[i] ? absWheelCut_[i] : stepOut.cut;
            minCut = js::min(minCut, absWheelCut_[i]);
        }
        if (pulseHz > 0.0 && minCut < 0.995)
            absPulsePhase_ = std::fmod(absPulsePhase_ + h * pulseHz, 1.0);
        else
            absPulsePhase_ = 0.0;
        const double pulse = ventDepth > 0.0 && minCut < 0.995
                                 ? absSolenoidPulseFactor(absPulsePhase_, ventDuty, ventDepth)
                                 : 1.0;
        const double indep =
            factoryAbs ? 1.0
                       : kNfAbsV4Independence + (kNfAbsIndependenceWet - kNfAbsV4Independence) * wetBlend;
        double minOut = 1.0;
        for (std::size_t i = 0; i < 4; i++) {
            const double cut = absWheelCut_[i];
            const double coupled = !factoryAbs && minCut < 1.0 ? minCut + indep * (cut - minCut) : cut;
            const double modActive = aiClamp((0.995 - coupled) / 0.03, 0.0, 1.0);
            absWheelOutCut_[i] = coupled * (1.0 - modActive * (1.0 - pulse));
            minOut = js::min(minOut, absWheelOutCut_[i]);
        }
        absCut_ = minOut;
        // Not in `absCut_`: a cap a corner sets is not the ABS stepping in
        for (std::size_t i = 2; i < 4; i++)
            absWheelOutCut_[i] = js::min(absWheelOutCut_[i], rearCap[i]);
    } else {
        absCut_ = 1.0;
        absWheelCut_ = {1.0, 1.0, 1.0, 1.0};
        absWheelOutCut_ = {1.0, 1.0, 1.0, 1.0};
        absPulsePhase_ = 0.0;
    }
    for (std::size_t i = 0; i < 4; i++)
        prevWheelOmega_[i] = w[i].omega;
    return {throttle, ignitionCut, absWheelOutCut_};
}

} // namespace lcd::v4
