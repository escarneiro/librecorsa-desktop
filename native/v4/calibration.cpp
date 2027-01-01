// Upstream's `lc-ai/src/v4_calibration.rs` and `v4_underside.rs`, line for line (its notes say where each
// value is from)
#include "v4/calibration.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/helpers.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>

namespace lcd::v4::calibration {

namespace {

using C = PhysicsTyreCompound;

bool oneOf(std::string_view id, std::initializer_list<std::string_view> ids) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool isWetWeather(PhysicsTyreCompound c) {
    return c == C::F1Intermediate || c == C::F1Wet || c == C::Gt3Intermediate || c == C::Gt3Wet ||
           c == C::ProtoIntermediate || c == C::ProtoWet;
}

CureParams f1Hard() {
    CureParams p;
    p.preExponential = 1.9e8;
    p.onset = 105.0;
    p.agedLoss = 0.03;
    return p;
}

constexpr double kGteTyre = 1.18;
constexpr double kGt3Tyre = 1.10;
constexpr double kKitAngleDeg = 80.0;
constexpr double kKitOffBelowDeg = 70.0;
/// lc-sim's `wake_v4::DF_DECAY_M`
constexpr double kDfDecayM = 56.0;

const LutPoints kAmgGt3SoftDxFront{{0.0, 2.3745},    {500.0, 2.3745},  {1000.0, 2.2007},  {1500.0, 2.0307},
                                   {2000.0, 1.9181}, {2500.0, 1.8351}, {3000.0, 1.7699},  {3500.0, 1.7166},
                                   {4000.0, 1.6718}, {4500.0, 1.6332}, {5000.0, 1.5994},  {6000.0, 1.5426},
                                   {7500.0, 1.4731}, {9000.0, 1.4144}, {11000.0, 1.3487}, {14000.0, 1.2675}};
const LutPoints kAmgGt3SoftDxRear{{0.0, 2.3512},    {500.0, 2.3512},  {1000.0, 2.2028},  {1500.0, 2.0431},
                                  {2000.0, 1.9369}, {2500.0, 1.8583}, {3000.0, 1.7965},  {3500.0, 1.7458},
                                  {4000.0, 1.7031}, {4500.0, 1.6663}, {5000.0, 1.634},   {6000.0, 1.5796},
                                  {7500.0, 1.5127}, {9000.0, 1.4558}, {11000.0, 1.3917}, {14000.0, 1.3119}};

/// The (load N, friction) points past `c.kneeN` on its power law from the curve's own value at the knee
void reshapePoints(std::optional<LutPoints>& points, LoadCurve c) {
    if (!points) {
        return;
    }
    LutPoints& p = *points;
    std::size_t i = 0;
    while (i < p.size() && !(p[i][0] >= c.kneeN)) {
        ++i;
    }
    if (i == p.size()) {
        return;
    }
    double atKnee = p[0][1];
    if (i > 0) {
        const auto a = p[i - 1];
        const auto b = p[i];
        atKnee = a[1] + (b[1] - a[1]) * (c.kneeN - a[0]) / (b[0] - a[0]);
    }
    for (auto& q : p) {
        if (q[0] > c.kneeN) {
            q[1] = atKnee * exact::pow(q[0] / c.kneeN, c.exponent);
        }
    }
}

void applyLoadCurve(std::string_view id, CarPhysicsConfig& config) {
    const auto c = tyreLoadCurve(id);
    if (!c) {
        return;
    }
    for (auto& [compound, data] : config.tyreCompounds) {
        if (isWetWeather(compound)) {
            continue;
        }
        reshapePoints(data.modelData.dyCurve, *c);
        reshapePoints(data.modelData.dxCurve, *c);
        if (data.rearOverride && data.rearOverride->modelData) {
            reshapePoints(data.rearOverride->modelData->dyCurve, *c);
            reshapePoints(data.rearOverride->modelData->dxCurve, *c);
        }
    }
}

/// The rear override's model data, made empty where there is none
TyresModelDataPartial& rearModel(TyresCompoundData& data) {
    if (!data.rearOverride) {
        data.rearOverride.emplace();
    }
    if (!data.rearOverride->modelData) {
        data.rearOverride->modelData.emplace();
    }
    return *data.rearOverride->modelData;
}

const TyresCompoundData* firstDry(const CarPhysicsConfig& config) {
    for (const auto& [c, d] : config.tyreCompounds) {
        if (!isWetWeather(c)) {
            return &d;
        }
    }
    return nullptr;
}

void applyDxCurve(std::string_view id, CarPhysicsConfig& config) {
    const auto curves = tyreDxCurve(id);
    if (!curves) {
        return;
    }
    const TyresCompoundData* dry = firstDry(config);
    if (dry == nullptr) {
        return;
    }
    const double dxDry = dry->modelData.dx0;
    for (auto& [compound, data] : config.tyreCompounds) {
        const double k = data.modelData.dx0 / dxDry;
        const auto scaled = [k](const LutPoints& c) {
            LutPoints out;
            out.reserve(c.size());
            for (const auto& p : c) {
                out.push_back({p[0], p[1] * k});
            }
            return out;
        };
        data.modelData.dxCurve = scaled(*(*curves)[0]);
        data.modelData.brakeDxMod = 0.0;
        rearModel(data).dxCurve = scaled(*(*curves)[1]);
    }
}

double rearRelaxation(const TyresCompoundData& d) {
    if (d.rearOverride && d.rearOverride->modelData && d.rearOverride->modelData->relaxationLengthY) {
        return *d.rearOverride->modelData->relaxationLengthY;
    }
    return d.modelData.relaxationLengthY;
}

void applyRelaxation(std::string_view id, CarPhysicsConfig& config) {
    const auto lengths = relaxationLengthY(id);
    if (!lengths) {
        return;
    }
    const TyresCompoundData* dry = firstDry(config);
    if (dry == nullptr) {
        return;
    }
    const double f0 = dry->modelData.relaxationLengthY;
    const double r0 = rearRelaxation(*dry);
    for (auto& [compound, data] : config.tyreCompounds) {
        const double r = (*lengths)[0] * (data.modelData.relaxationLengthY / f0);
        const double rr = (*lengths)[1] * (rearRelaxation(data) / r0);
        data.modelData.relaxationLengthY = r;
        rearModel(data).relaxationLengthY = rr;
    }
}

void applyColdPressure(std::string_view id, CarPhysicsConfig& config) {
    const auto psi = coldPressurePsi(id);
    if (!psi) {
        return;
    }
    for (auto& [compound, data] : config.tyreCompounds) {
        if (isWetWeather(compound)) {
            continue;
        }
        data.pressureData.setPsi = (*psi)[0];
        if (!data.rearOverride) {
            data.rearOverride.emplace();
        }
        if (!data.rearOverride->pressureData) {
            data.rearOverride->pressureData.emplace();
        }
        data.rearOverride->pressureData->setPsi = (*psi)[1];
    }
}

void applyGtCamberGrip(std::string_view id, CarPhysicsConfig& config) {
    const auto grip = gtCamberGrip(id);
    if (!grip) {
        return;
    }
    for (auto& [compound, data] : config.tyreCompounds) {
        TyresCamberData& c = data.camberData;
        c.dcamber0 = (*grip)[0];
        c.dcamber1 = (*grip)[1];
        c.dcamberLut.reset();
        if (data.rearOverride && data.rearOverride->camberData) {
            TyresCamberDataPartial& r = *data.rearOverride->camberData;
            r.dcamber0.reset();
            r.dcamber1.reset();
            r.dcamberLut.reset();
        }
    }
}

void scalePoints(std::optional<LutPoints>& points, double k) {
    if (points) {
        for (auto& p : *points) {
            p[1] *= k;
        }
    }
}

void scaleModel(TyresModelData& m, GripScale k) {
    m.dy0 *= k.lateral;
    m.dx0 *= k.longitudinal;
    scalePoints(m.dyCurve, k.lateral);
    scalePoints(m.dxCurve, k.longitudinal);
}

void scalePartial(TyresModelDataPartial& m, GripScale k) {
    if (m.dy0) {
        *m.dy0 *= k.lateral;
    }
    if (m.dx0) {
        *m.dx0 *= k.longitudinal;
    }
    scalePoints(m.dyCurve, k.lateral);
    scalePoints(m.dxCurve, k.longitudinal);
}

/// How a dry compound's tyre changes at one axle: its friction, and where its force peaks
struct TyreChange {
    GripScale mu;
    double tanPeak = 1.0;
    double longStiffness = 1.0;

    static std::optional<TyreChange> dry(std::string_view id, PhysicsTyreCompound compound, std::size_t axle,
                                         std::array<double, 2> mu, SlickPeak peak) {
        const auto scale = gripScale(id);
        std::optional<GripScale> m = scale ? scale : gtTyreScale(id, compound, mu);
        if (!m) {
            return std::nullopt;
        }
        std::optional<GripScale> over = scale;
        if (!over) {
            if (const auto k = gtTyre(id)) {
                over = GripScale{*k, *k};
            }
        }
        if (!over) {
            return std::nullopt;
        }
        const auto peaks = slickPeaks(id);
        const SlickPeak data = peaks ? (*peaks)[axle] : peak;
        TyreChange t;
        t.mu = *m;
        t.tanPeak =
            over->lateral * exact::tan(data.angleDeg * kDeg2Rad) / exact::tan(peak.angleDeg * kDeg2Rad);
        t.longStiffness = data.longStiffness / peak.longStiffness * over->lateral / over->longitudinal;
        return t;
    }

    SlickPeak peak(SlickPeak p) const {
        return {exact::atan(exact::tan(p.angleDeg * kDeg2Rad) * tanPeak) / kDeg2Rad,
                p.longStiffness * longStiffness};
    }
};

struct AxleTyre {
    std::array<double, 2> mu;
    SlickPeak peak;
};

std::array<AxleTyre, 2> axleTyres(const TyresCompoundData& data) {
    const TyresModelData& m = data.modelData;
    const double angleDeg = m.frictionLimitAngle && *m.frictionLimitAngle > 0.0
                                ? *m.frictionLimitAngle
                                : kDefaultFrictionLimitAngleDeg;
    const double longStiffness =
        m.longStiffnessMult ? *m.longStiffnessMult : exact::tan(angleDeg * kDeg2Rad) / m.slipRatioLimit;
    const AxleTyre front{{m.dy0, m.dx0}, {angleDeg, longStiffness}};
    AxleTyre rear = front;
    if (data.rearOverride && data.rearOverride->modelData) {
        const TyresModelDataPartial& r = *data.rearOverride->modelData;
        rear = {{r.dy0.value_or(m.dy0), r.dx0.value_or(m.dx0)},
                {r.frictionLimitAngle.value_or(angleDeg), r.longStiffnessMult.value_or(longStiffness)}};
    }
    return {front, rear};
}

void changeTyres(TyresCompoundData& data, const std::array<TyreChange, 2>& change) {
    const auto axles = axleTyres(data);
    TyresModelData& m = data.modelData;
    scaleModel(m, change[0].mu);
    const SlickPeak p = change[0].peak(axles[0].peak);
    m.frictionLimitAngle = p.angleDeg;
    m.longStiffnessMult = p.longStiffness;
    if (data.rearOverride && data.rearOverride->modelData) {
        TyresModelDataPartial& r = *data.rearOverride->modelData;
        scalePartial(r, change[1].mu);
        const SlickPeak q = change[1].peak(axles[1].peak);
        r.frictionLimitAngle = q.angleDeg;
        r.longStiffnessMult = q.longStiffness;
    }
}

/// Linear between points, the end's value past either end
double valueAt(const LutPoints& points, double x) {
    std::size_t i = 0;
    while (i < points.size() && points[i][0] < x) {
        ++i;
    }
    if (i > 0 && i < points.size()) {
        const auto [x0, y0] = points[i - 1];
        const auto [x1, y1] = points[i];
        return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
    }
    if (i > 0) {
        return points[i - 1][1];
    }
    if (i < points.size()) {
        return points[i][1];
    }
    return 0.0;
}

void applyTorqueAnchors(std::string_view id, CarPhysicsConfig& config) {
    const auto anchors = torqueAnchors(id);
    if (!anchors) {
        return;
    }
    const LutPoints& curve = config.engine.powerCurve;
    LutPoints factors;
    for (const auto& [rpm, nm] : *anchors) {
        factors.push_back({rpm, nm * rpm * std::numbers::pi / 30'000.0 / valueAt(curve, rpm)});
    }
    LutPoints points = curve;
    for (const auto& a : *anchors) {
        if (std::none_of(curve.begin(), curve.end(), [&](const auto& p) { return p[0] == a[0]; })) {
            points.push_back({a[0], valueAt(curve, a[0])});
        }
    }
    // Rust's stable sort by `total_cmp`: the x are finite
    std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
    for (auto& p : points) {
        p[1] *= valueAt(factors, p[0]);
    }
    config.engine.powerCurve = points;
}

void applyGearRatios(std::string_view id, CarPhysicsConfig& config) {
    const auto own = gearRatios(id);
    if (!own) {
        return;
    }
    const std::vector<double> wasRatios = config.gearbox.ratios;
    const double wasReverse = config.gearbox.reverse;
    const double wasFinal = config.gearbox.finalDrive;
    const auto regear = [&](std::vector<double>& ratios, double& reverse, double& finalDrive) {
        const std::size_t n = std::min({ratios.size(), wasRatios.size(), own->ratios.size()});
        for (std::size_t i = 0; i < n; ++i) {
            ratios[i] = own->ratios[i] * (ratios[i] / wasRatios[i]);
        }
        reverse =
            own->reverse ? *own->reverse * (reverse / wasReverse) : reverse * (wasFinal / own->finalDrive);
        finalDrive = own->finalDrive * (finalDrive / wasFinal);
    };
    regear(config.gearbox.ratios, config.gearbox.reverse, config.gearbox.finalDrive);
    if (config.gearSets) {
        for (GearSet& set : *config.gearSets) {
            regear(set.ratios, set.reverse, set.finalDrive);
        }
    }
}

void applyAeroKit(std::string_view id, CarPhysicsConfig& config) {
    const auto k = aeroKit(id);
    if (!k) {
        return;
    }
    const double l = config.chassis.wheelbase;
    const double b = l * config.chassis.frontWeightFraction;
    const LutPoints flat{{0.0, 1.0}, {1.0, 1.0}};
    const auto lut = [](double v) {
        return LutPoints{{-2.0, 0.0}, {kKitOffBelowDeg, 0.0}, {kKitAngleDeg, v}, {101.0, v}};
    };
    WingData w;
    w.name = WingName::RearWing;
    w.area = 1.0;
    w.positionZ = k->frontShare * l - b;
    w.angleDeg = kKitAngleDeg;
    w.heightRef = HeightRef::Mean;
    w.lutAoaCl = lut(k->clA);
    w.lutAoaCd = lut(k->cdA);
    w.lutGhClMult = flat;
    w.lutGhCdMult = flat;
    w.dragY = 0.2;
    config.aero.wings.push_back(w);
}

void applyLift(std::string_view id, CarPhysicsConfig& config) {
    if (const auto k = liftScale(id)) {
        config.aero.frontLift *= *k;
        config.aero.rearLift *= *k;
        for (WingData& w : config.aero.wings) {
            for (auto& p : w.lutAoaCl) {
                p[1] *= *k;
            }
        }
    }
}

void applyAeroYaw(std::string_view id, CarPhysicsConfig& config) {
    if (const auto gain = aeroYawGain(id)) {
        for (WingData& w : config.aero.wings) {
            LutPoints lut;
            for (const double deg : {0.0, 2.0, 5.0, 10.0, 20.0, 30.0}) {
                lut.push_back({deg, 1.0 + *gain * deg * kDeg2Rad});
            }
            w.lutYawClMult = lut;
        }
    }
}

void applyDrag(std::string_view id, CarPhysicsConfig& config) {
    if (const auto k = dragScale(id)) {
        config.aero.drag *= *k;
        for (WingData& w : config.aero.wings) {
            for (auto& p : w.lutAoaCd) {
                p[1] *= *k;
            }
        }
    }
}

void scalePower(CarPhysicsConfig& config, double k) {
    for (auto& p : config.engine.powerCurve) {
        p[1] *= k;
    }
    if (config.engine.outputPowerCap) {
        for (auto& p : config.engine.outputPowerCap->curve) {
            p[1] *= k;
        }
    }
}

V4Underside splitter(std::array<double, 3> nose, std::array<double, 3> sillFront,
                     std::array<double, 3> sillRear, std::array<double, 3> tail) {
    return {nose, sillFront, sillRear, tail, kSplitter};
}

V4Underside wing(std::array<double, 3> nose, std::array<double, 3> sillFront, std::array<double, 3> sillRear,
                 std::array<double, 3> tail) {
    return {nose, sillFront, sillRear, tail, kFrontWing};
}

} // namespace

std::string_view physicsModel(std::string_view carId) {
    return carId == "bmw-m4-gt3" ? "amg-gt3" : carId;
}

TyreSize TyreSize::marked(double widthMm, double aspect, double rimIn) {
    const double rimRadius = rimIn * 0.0254 / 2.0;
    return {widthMm / 1000.0, rimRadius + widthMm / 1000.0 * aspect / 100.0, rimRadius};
}

std::vector<std::pair<PhysicsTyreCompound, CureParams>> cureLaws(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "lc26") {
        return {{C::F1Hard, f1Hard()}, {C::F1Medium, f1Hard()}, {C::F1Soft, f1Hard()}};
    }
    if (id == "lc25") {
        return {{C::F1Hard, f1Hard()}, {C::F1Medium, f1Hard()}};
    }
    if (id == "amg-gt3") {
        CureParams p;
        p.agedLoss = 0.04;
        return {{C::Gt3Medium, p}};
    }
    if (id == "lc-lmdh") {
        CureParams p;
        p.agedLoss = 0.015;
        return {{C::ProtoMedium, p}};
    }
    return {};
}

std::optional<double> gtTyre(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (oneOf(id, {"porsche-911-rsr", "ferrari-488-gte", "aston-vantage-gte"})) {
        return kGteTyre;
    }
    if (oneOf(id, {"amg-gt3", "lc-gt3", "bmw-m6-gt3"})) {
        return kGt3Tyre;
    }
    return std::nullopt;
}

std::optional<GripScale> gtTyreScale(std::string_view carId, PhysicsTyreCompound compound,
                                     std::array<double, 2> mu) {
    const auto cls = gtTyre(carId);
    if (!cls) {
        return std::nullopt;
    }
    const double k = *cls;
    const std::string_view id = physicsModel(carId);
    if (oneOf(id, {"amg-gt3", "lc-gt3"}) &&
        (compound == C::Gt3Soft || compound == C::Gt3Medium || compound == C::Gt3Hard)) {
        const double data = compound == C::Gt3Soft ? 1.58 : compound == C::Gt3Medium ? 1.56 : 1.54;
        return GripScale{k * data / mu[0], k * data / mu[1]};
    }
    if (id == "porsche-911-rsr") {
        return GripScale{k / 1.13, k / 1.13};
    }
    if (id == "aston-vantage-gte") {
        return GripScale{k / 1.12, k / 1.12};
    }
    return GripScale{k, k};
}

std::optional<std::array<SlickPeak, 2>> slickPeaks(std::string_view carId) {
    if (oneOf(physicsModel(carId), {"amg-gt3", "lc-gt3"})) {
        return std::array<SlickPeak, 2>{SlickPeak{6.12, 1.05}, SlickPeak{6.06, 1.05}};
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> gtCamberGrip(std::string_view carId) {
    if (gtTyre(carId)) {
        return std::array<double, 2>{1.65, -14.0};
    }
    return std::nullopt;
}

std::optional<double> steerComplianceDegPerKn(std::string_view carId) {
    if (oneOf(physicsModel(carId), {"amg-gt3", "lc-gt3"})) {
        return 0.22;
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> coldPressurePsi(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "porsche-911-rsr") {
        return std::array<double, 2>{17.5, 19.0};
    }
    if (id == "ferrari-488-gte") {
        return std::array<double, 2>{18.0, 18.5};
    }
    if (id == "aston-vantage-gte") {
        return std::array<double, 2>{18.0, 19.0};
    }
    if (id == "bmw-m6-gt3") {
        return std::array<double, 2>{18.0, 20.0};
    }
    return std::nullopt;
}

std::optional<double> aeroYawGain(std::string_view carId) {
    if (oneOf(physicsModel(carId), {"amg-gt3", "lc-gt3"})) {
        return -0.10;
    }
    return std::nullopt;
}

std::optional<GripScale> gripScale(std::string_view carId) {
    if (physicsModel(carId) == "lc-lmdh") {
        return GripScale{0.95, 1.00};
    }
    return std::nullopt;
}

std::optional<LoadCurve> tyreLoadCurve(std::string_view carId) {
    if (physicsModel(carId) == "oreca-07") {
        return LoadCurve{4000.0, -0.07};
    }
    return std::nullopt;
}

std::optional<double> brakeTorqueNm(std::string_view carId) {
    static const std::array<std::pair<std::string_view, double>, 16> kTorques{{
        {"porsche-911-rsr", 4630.0},
        {"ferrari-488-gte", 5000.0},
        {"aston-vantage-gte", 4740.0},
        {"bmw-m6-gt3", 4830.0},
        {"oreca-07", 5500.0},
        {"f1-2007", 5000.0},
        {"ligier-jsp4", 4726.0},
        {"nissan-r32-jtcc", 4313.0},
        {"nissan-r33-jgtc", 6882.0},
        {"copa-montana", 4240.0},
        {"zonda-c12r", 6330.0},
        {"mx5-cup", 2570.0},
        {"mclaren-mp4-13", 4430.0},
        {"fr35-2014", 4430.0},
        {"euronascar", 3680.0},
        {"legends-car", 1205.0},
    }};
    const std::string_view id = physicsModel(carId);
    for (const auto& [name, nm] : kTorques) {
        if (name == id) {
            return nm;
        }
    }
    return std::nullopt;
}

std::optional<DiscMaterial> brakeDiscMaterial(std::string_view carId) {
    if (oneOf(physicsModel(carId), {"oreca-07", "vanwall-680"})) {
        return DiscMaterial::EnduranceCarbon;
    }
    return std::nullopt;
}

std::optional<double> brakeDiscStartTempC(std::string_view carId) {
    if (physicsModel(carId) == "lc26") {
        return 300.0;
    }
    return std::nullopt;
}

std::optional<double> brakeFrontShare(std::string_view carId) {
    static const std::array<std::pair<std::string_view, double>, 10> kShares{{
        {"zonda-c12r", 0.673},
        {"copa-montana", 0.635},
        {"porsche-911-rsr", 0.69},
        {"ferrari-488-gte", 0.65},
        {"f12026-car", 0.565},
        {"mclaren-mp4-13", 0.565},
        {"fr35-2014", 0.57},
        {"legends-car", 0.655},
        {"mx5-cup", 0.73},
        {"euronascar", 0.705},
    }};
    const std::string_view id = physicsModel(carId);
    for (const auto& [name, share] : kShares) {
        if (name == id) {
            return share;
        }
    }
    return std::nullopt;
}

std::optional<std::array<const LutPoints*, 2>> tyreDxCurve(std::string_view carId) {
    if (physicsModel(carId) == "zonda-c12r") {
        return std::array<const LutPoints*, 2>{&kAmgGt3SoftDxFront, &kAmgGt3SoftDxRear};
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> relaxationLengthY(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "ligier-jsp4") {
        return std::array<double, 2>{0.15239, 0.14912};
    }
    if (id == "mx5-gt4") {
        return std::array<double, 2>{0.13226, 0.13599};
    }
    if (id == "copa-montana") {
        return std::array<double, 2>{0.13060, 0.13102};
    }
    if (id == "mclaren-mp4-13") {
        return std::array<double, 2>{0.18059, 0.16801};
    }
    if (id == "fr35-2014") {
        return std::array<double, 2>{0.16867, 0.16203};
    }
    if (id == "mx5-cup") {
        return std::array<double, 2>{0.13198, 0.13678};
    }
    return std::nullopt;
}

std::optional<double> chassisMassKg(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "amg-gt3" || id == "lc-gt3") {
        return 1390.0 + 80.0;
    }
    if (id == "ferrari-488-gte") {
        return 1255.0 + 80.0;
    }
    if (id == "aston-vantage-gte") {
        return 1250.0 + 80.0;
    }
    if (id == "bmw-m6-gt3") {
        return 1325.0 + 80.0;
    }
    if (id == "f1-2007") {
        return 605.0;
    }
    if (id == "liana") {
        return 1130.0;
    }
    if (id == "vw-scirocco-gtx") {
        return 963.0;
    }
    if (id == "cat04") {
        return 229.0 + 75.0;
    }
    if (id == "porsche-934-rsr") {
        return 1120.0 + 75.0;
    }
    if (id == "legends-car") {
        return 558.0;
    }
    if (id == "mx5-cup") {
        return 2475.0 * 0.453'592'37;
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> trackWidthsM(std::string_view carId) {
    if (physicsModel(carId) == "porsche-934-rsr") {
        return std::array<double, 2>{1.481, 1.506};
    }
    return std::nullopt;
}

std::optional<double> wheelbaseM(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "nissan-gtr-gt1") {
        return 2.78;
    }
    if (id == "porsche-934-rsr") {
        return 2.27;
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> unsprungMassKg(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (oneOf(id, {"vw-scirocco-gtx", "liana"})) {
        return std::array<double, 2>{36.0, 27.0};
    }
    if (oneOf(id, {"chaparral-2d", "chaparral-2d-67"})) {
        return std::array<double, 2>{40.0, 47.0};
    }
    return std::nullopt;
}

std::optional<std::array<double, 3>> bodyBoxM(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "zonda-c12r") {
        return std::array<double, 3>{4.395, 2.055, 1.151};
    }
    if (id == "ligier-jsp4") {
        return std::array<double, 3>{4.680, 1.900, 1.180};
    }
    if (id == "copa-montana") {
        return std::array<double, 3>{4.62, 1.83, 1.578};
    }
    return std::nullopt;
}

std::optional<std::array<double, 3>> wholeCarInertiaKgM2(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "vw-scirocco-gtx") {
        return std::array<double, 3>{1393.0, 1420.0, 293.0};
    }
    if (id == "bmw-m6-gt3") {
        return std::array<double, 3>{2585.0, 2814.0, 615.0};
    }
    return std::nullopt;
}

std::optional<DirtyAirV4> dirtyAir(std::string_view carId) {
    const auto through = [](double at10, double at20) {
        return DirtyAirV4{at10, 10.0 / exact::log(at10 / at20)};
    };
    const std::string_view id = physicsModel(carId);
    if (oneOf(id, {"lc26", "f12026-car"})) {
        return through(0.20, 0.10);
    }
    if (id == "lc25") {
        return DirtyAirV4{0.20 * exact::exp(10.0 / kDfDecayM), kDfDecayM};
    }
    if (oneOf(id, {"f1-2007", "mclaren-mp4-13"})) {
        return through(0.45, 0.35);
    }
    return std::nullopt;
}

bool inertersBanned(std::string_view carId) {
    return oneOf(physicsModel(carId),
                 {"lc26", "f12026-car", "lc25", "lc-lmdh", "oreca-07", "vanwall-680", "fr35-2014"});
}

std::optional<std::array<double, 2>> diffShare(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "lc-lmdh") {
        return std::array<double, 2>{0.5, 0.5};
    }
    if (oneOf(id, {"aston-vantage-gte",
                   "nissan-gtr-gt1",
                   "audi-r8-hit",
                   "bmw-m6-gt3",
                   "mtr-496r",
                   "nissan-r32-jtcc",
                   "nissan-r33-jgtc",
                   "bmw-m1-procar",
                   "porsche-934-rsr",
                   "vw-scirocco-gtx",
                   "liana",
                   "chaparral-2d",
                   "chaparral-2d-67",
                   "ferrari-488-gte",
                   "oreca-07",
                   "porsche-911-rsr",
                   "vanwall-680",
                   "legends-car",
                   "amg-gt3",
                   "lc-gt3",
                   "f1-2007",
                   "mclaren-mp4-13",
                   "fr35-2014",
                   "euronascar",
                   "copa-montana",
                   "ligier-jsp4",
                   "zonda-c12r",
                   "lamborghini-diablo-se30-jota",
                   "mx5-gt4",
                   "mx5-cup",
                   "cat04",
                   "f12026-car",
                   "lc25"})) {
        return std::array<double, 2>{0.5, 1.0};
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> diffCoastPreload(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (oneOf(id, {"amg-gt3", "lc-gt3"})) {
        return std::array<double, 2>{0.45, 98.0};
    }
    if (id == "aston-vantage-gte") {
        return std::array<double, 2>{0.6, 100.0};
    }
    return std::nullopt;
}

std::optional<double> engineSizeL(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "cat04") {
        return 0.6;
    }
    if (oneOf(id, {"lc26", "f12026-car", "lc25", "liana"})) {
        return 1.6;
    }
    if (id == "vw-scirocco-gtx") {
        return 1.8;
    }
    if (oneOf(id, {"mx5-gt4", "mx5-cup"})) {
        return 2.0;
    }
    if (id == "audi-r8-hit") {
        return 2.1;
    }
    if (id == "f1-2007") {
        return 2.4;
    }
    if (id == "nissan-r32-jtcc") {
        return 2.6;
    }
    if (oneOf(id, {"mclaren-mp4-13", "porsche-934-rsr"})) {
        return 3.0;
    }
    if (id == "fr35-2014") {
        return 3.4;
    }
    if (id == "bmw-m1-procar") {
        return 3.5;
    }
    if (id == "ferrari-488-gte") {
        return 3.9;
    }
    if (oneOf(id, {"porsche-911-rsr", "mtr-496r"})) {
        return 4.0;
    }
    if (id == "bmw-m6-gt3") {
        return 4.4;
    }
    if (id == "lc-lmdh") {
        return 4.6;
    }
    if (oneOf(id, {"lc-gt3", "chaparral-2d"})) {
        return 5.4;
    }
    if (id == "nissan-gtr-gt1") {
        return 5.6;
    }
    if (id == "lamborghini-diablo-se30-jota") {
        return 5.7;
    }
    if (id == "amg-gt3") {
        return 6.2;
    }
    if (id == "chaparral-2d-67") {
        return 7.0;
    }
    return std::nullopt;
}

std::optional<double> upshiftClutchNm(std::string_view carId) {
    if (physicsModel(carId) == "f1-2007") {
        return 400.0;
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> upshiftClutchS(std::string_view carId) {
    if (physicsModel(carId) == "cat04") {
        return std::array<double, 2>{0.13, 0.23};
    }
    return std::nullopt;
}

std::optional<double> upshiftRampS(std::string_view carId) {
    if (physicsModel(carId) == "f1-2007") {
        return 0.02;
    }
    return std::nullopt;
}

std::optional<double> fuelTankAheadM(std::string_view carId) {
    if (physicsModel(carId) == "porsche-911-rsr") {
        return 1.35;
    }
    return std::nullopt;
}

MassFigures massFigures(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    MassFigures m;
    m.wholeCarBalance = oneOf(
        id, {"aston-vantage-gte", "nissan-gtr-gt1",  "audi-r8-hit",     "bmw-m6-gt3",      "mtr-496r",
             "nissan-r32-jtcc",   "bmw-m1-procar",   "porsche-934-rsr", "vw-scirocco-gtx", "liana",
             "chaparral-2d",      "chaparral-2d-67", "ferrari-488-gte", "oreca-07",        "porsche-911-rsr",
             "euronascar",        "legends-car",     "vanwall-680",     "nissan-r33-jgtc", "mx5-gt4",
             "copa-montana",      "ligier-jsp4",     "zonda-c12r",      "f1-2007",         "cat04",
             "mclaren-mp4-13",    "fr35-2014",       "mx5-cup"});
    m.inertia = oneOf(id, {"lc-lmdh", "vw-scirocco-gtx", "bmw-m6-gt3"}) ? InertiaFigure::WholeCar
                : id == "ka100"                                         ? InertiaFigure::BodyWithHubYaw
                                                                        : InertiaFigure::Body;
    return m;
}

std::optional<double> dragScale(std::string_view carId) {
    static const std::array<std::pair<std::string_view, double>, 8> kScales{{
        {"lc-lmdh", 0.88},
        {"amg-gt3", 1.07},
        {"lc-gt3", 1.07},
        {"liana", 1.09},
        {"mx5-cup", 0.91},
        {"vw-scirocco-gtx", 2.02},
        {"zonda-c12r", 1.049},
        {"legends-car", 0.90},
    }};
    const std::string_view id = physicsModel(carId);
    for (const auto& [name, k] : kScales) {
        if (name == id) {
            return k;
        }
    }
    return std::nullopt;
}

std::optional<double> liftScale(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "zonda-c12r") {
        return 0.477;
    }
    if (id == "porsche-911-rsr") {
        return 1.20;
    }
    return std::nullopt;
}

std::optional<double> powerScale(std::string_view carId) {
    static const std::array<std::pair<std::string_view, double>, 11> kScales{{
        {"bmw-m1-procar", 1.046},
        {"ligier-jsp4", 1.045},
        {"ka100", 1.096},
        {"chaparral-2d", 1.108},
        {"ferrari-488-gte", 0.92},
        {"oreca-07", 0.959},
        {"nissan-r32-jtcc", 1.048},
        {"mclaren-mp4-13", 1.046},
        {"fr35-2014", 0.976},
        {"euronascar", 1.064},
        {"legends-car", 0.937},
    }};
    const std::string_view id = physicsModel(carId);
    for (const auto& [name, k] : kScales) {
        if (name == id) {
            return k;
        }
    }
    return std::nullopt;
}

std::optional<LutPoints> torqueAnchors(std::string_view carId) {
    if (physicsModel(carId) == "porsche-934-rsr") {
        return LutPoints{{5400.0, 588.0}, {7000.0, 357'000.0 * 30.0 / (std::numbers::pi * 7000.0)}};
    }
    return std::nullopt;
}

std::optional<BrakeDiscGeometry> discGeometry(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    const auto disc = [](double diameterMm, double thicknessMm, bool vented, std::optional<double> duct) {
        BrakeDiscSize d;
        d.diameterMm = diameterMm;
        d.thicknessMm = thicknessMm;
        d.vented = vented;
        d.duct = duct;
        return d;
    };
    BrakeDiscGeometry g;
    if (oneOf(id, {"chaparral-2d", "chaparral-2d-67"})) {
        g.front = disc(12.0 * 25.4, 5.0 / 8.0 * 25.4, false, std::nullopt);
        g.rear = disc(11.9 * 25.4, 5.0 / 8.0 * 25.4, false, std::nullopt);
        return g;
    }
    if (id == "mx5-cup") {
        g.front = disc(310.0, 28.0, true, std::nullopt);
        g.rear = disc(280.0, 9.5, false, std::nullopt);
        return g;
    }
    if (id == "euronascar") {
        g.front = disc(330.0, 31.75, true, std::nullopt);
        g.rear = g.front;
        return g;
    }
    if (id == "legends-car") {
        g.front = disc(254.0, 9.5, false, 0.0);
        g.rear = disc(228.6, 24.0, false, 0.0);
        return g;
    }
    return std::nullopt;
}

std::optional<GearRatios> gearRatios(std::string_view carId) {
    const auto on = [](double finalDrive) {
        return GearRatios{{3.0, 2.125, 1.667, 1.381, 1.208, 1.083}, finalDrive, std::nullopt};
    };
    const std::string_view id = physicsModel(carId);
    if (id == "amg-gt3") {
        return on(3.1);
    }
    if (id == "lc-gt3") {
        return on(3.1 * 8000.0 / 7450.0);
    }
    if (id == "porsche-934-rsr") {
        return GearRatios{{1.6, 1.12, 0.929, 0.688}, 4.0, 2.4375};
    }
    return std::nullopt;
}

std::optional<double> coastScale(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "mx5-cup") {
        return 0.896;
    }
    if (id == "porsche-934-rsr") {
        return 0.751;
    }
    return std::nullopt;
}

std::optional<double> redlineRpm(std::string_view carId) {
    if (physicsModel(carId) == "porsche-934-rsr") {
        return 7000.0;
    }
    return std::nullopt;
}

std::optional<double> upshiftRpm(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "liana") {
        return 6200.0;
    }
    if (id == "porsche-934-rsr") {
        return 6900.0;
    }
    return std::nullopt;
}

std::optional<LutPoints> throttleMap(std::string_view carId) {
    if (physicsModel(carId) == "porsche-911-rsr") {
        return LutPoints{{0.0, 0.0}, {1.0, 1.0}};
    }
    return std::nullopt;
}

bool crankTorqueData(std::string_view carId) {
    return oneOf(physicsModel(carId), {"vw-scirocco-gtx", "liana", "mx5-cup"});
}

std::optional<std::array<TyreSize, 2>> tyreSize(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    const auto both = [](TyreSize t) { return std::array<TyreSize, 2>{t, t}; };
    if (id == "vw-scirocco-gtx") {
        return both(TyreSize::marked(185.0, 60.0, 14.0));
    }
    if (id == "nissan-r32-jtcc") {
        return both({0.265, 0.350, 0.2286});
    }
    if (id == "cat04") {
        return both(TyreSize::marked(205.0, 55.0, 13.0));
    }
    if (id == "oreca-07") {
        return std::array<TyreSize, 2>{TyreSize{0.30, 0.340, 0.2286}, TyreSize{0.31, 0.355, 0.2286}};
    }
    if (id == "ka100") {
        return std::array<TyreSize, 2>{TyreSize{0.13, 0.1335, 0.0635}, TyreSize{0.20, 0.145, 0.0635}};
    }
    if (id == "euronascar") {
        return both({0.33, 0.35, 0.1905});
    }
    if (id == "mx5-cup") {
        return both({0.215, 0.305, 0.2159});
    }
    if (id == "porsche-934-rsr") {
        return std::array<TyreSize, 2>{TyreSize{0.275, 0.299, 0.2032}, TyreSize{0.38, 0.31, 0.2032}};
    }
    return std::nullopt;
}

std::optional<RotatingInertia> rotatingInertia(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "ka100") {
        return RotatingInertia{0.019, 0.042, 0.003};
    }
    if (id == "f12026-car") {
        return RotatingInertia{1.38, 1.63, std::nullopt};
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> tyreMassKg(std::string_view carId) {
    if (physicsModel(carId) == "ka100") {
        return std::array<double, 2>{1.23, 2.04};
    }
    return std::nullopt;
}

TyreConstruction tyreConstruction(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (oneOf(id, {"bmw-m1-procar", "porsche-934-rsr", "chaparral-2d", "chaparral-2d-67", "ka100"})) {
        return TyreConstruction::BiasSlick;
    }
    if (oneOf(id, {"f1-2007", "lc25", "lc26", "f12026-car", "mclaren-mp4-13"})) {
        return TyreConstruction::F1Slick;
    }
    if (oneOf(id, {"vw-scirocco-gtx", "liana", "legends-car"})) {
        return TyreConstruction::Treaded;
    }
    return TyreConstruction::RadialSlick;
}

std::optional<AeroKit> aeroKit(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "oreca-07") {
        return AeroKit{2.0, 0.18, 0.3699};
    }
    if (id == "f1-2007") {
        return AeroKit{1.5, 0.12, 0.42};
    }
    return std::nullopt;
}

std::optional<double> aiPlanShare(std::string_view carId) {
    if (oneOf(physicsModel(carId), {"mclaren-mp4-13", "fr35-2014"})) {
        return 0.93;
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> staticToeDeg(std::string_view carId) {
    static const std::array<std::pair<std::string_view, std::array<double, 2>>, 28> kToes{{
        {"aston-vantage-gte", {0.04, 0.04}},
        {"bmw-m1-procar", {-0.09, 0.10}},
        {"bmw-m6-gt3", {-0.04, 0.0}},
        {"cat04", {0.47, 0.0}},
        {"chaparral-2d", {-0.10, 0.12}},
        {"chaparral-2d-67", {-0.10, 0.21}},
        {"copa-montana", {-0.53, 0.0}},
        {"f1-2007", {-0.36, 0.25}},
        {"ferrari-488-gte", {0.0, 0.02}},
        {"porsche-911-rsr", {0.0, 0.02}},
        {"liana", {-0.03, 0.03}},
        {"ligier-jsp4", {-0.06, 0.33}},
        {"mtr-496r", {0.0, 0.25}},
        {"mx5-gt4", {0.10, 0.11}},
        {"nissan-r32-jtcc", {-0.20, -0.06}},
        {"nissan-r33-jgtc", {0.23, 0.16}},
        {"porsche-934-rsr", {-0.25, 0.04}},
        {"vw-scirocco-gtx", {0.075, 0.06}},
        {"zonda-c12r", {-0.23, 0.22}},
        {"mx5-cup", {-0.077, 0.271}},
        {"euronascar", {-0.10, 0.0}},
        {"audi-r8-hit", {-0.04, 0.06}},
        {"lc-lmdh", {-0.12, 0.12}},
        {"oreca-07", {0.0, 0.2}},
        {"vanwall-680", {-0.08, 0.0}},
        {"mclaren-mp4-13", {-0.07, 0.10}},
        {"fr35-2014", {-0.21, 0.05}},
        {"legends-car", {-0.4, 0.0}},
    }};
    const std::string_view id = physicsModel(carId);
    for (const auto& [name, toe] : kToes) {
        if (name == id) {
            return toe;
        }
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> rideOffsetM(std::string_view carId) {
    static const std::array<std::pair<std::string_view, std::array<double, 2>>, 28> kOffsets{{
        {"aston-vantage-gte", {-0.0084, -0.0049}},
        {"audi-r8-hit", {-0.0015, -0.013}},
        {"bmw-m1-procar", {-0.0082, -0.0323}},
        {"bmw-m6-gt3", {0.0013, 0.0114}},
        {"cat04", {0.0215, 0.0025}},
        {"chaparral-2d", {0.0004, -0.0065}},
        {"chaparral-2d-67", {-0.0004, 0.0046}},
        {"copa-montana", {0.0235, 0.0165}},
        {"f1-2007", {-0.0047, -0.0086}},
        {"ferrari-488-gte", {0.0212, 0.0453}},
        {"liana", {-0.0035, 0.0225}},
        {"ligier-jsp4", {0.0098, 0.0039}},
        {"mtr-496r", {0.0016, 0.0111}},
        {"mx5-gt4", {-0.0331, -0.0275}},
        {"nissan-gtr-gt1", {-0.0133, 0.0293}},
        {"nissan-r32-jtcc", {-0.0046, -0.0043}},
        {"nissan-r33-jgtc", {0.0006, 0.0043}},
        {"oreca-07", {0.0025, -0.0068}},
        {"porsche-911-rsr", {0.0214, 0.0455}},
        {"porsche-934-rsr", {-0.0181, 0.0287}},
        {"vanwall-680", {0.0018, 0.0132}},
        {"vw-scirocco-gtx", {-0.0279, -0.0367}},
        {"zonda-c12r", {0.0067, 0.005}},
        {"mclaren-mp4-13", {-0.0077, -0.0086}},
        {"fr35-2014", {-0.0023, -0.0083}},
        {"mx5-cup", {0.0244, 0.0267}},
        {"euronascar", {-0.0029, 0.0}},
        {"legends-car", {0.0200, 0.0}},
    }};
    const std::string_view id = physicsModel(carId);
    for (const auto& [name, offset] : kOffsets) {
        if (name == id) {
            return offset;
        }
    }
    return std::nullopt;
}

std::optional<std::array<std::array<double, 3>, 8>> frontHardpoints(std::string_view carId) {
    if (oneOf(physicsModel(carId), {"amg-gt3", "lc-gt3"})) {
        return std::array<std::array<double, 3>, 8>{{
            {0.440, 0.0796, 0.1484},
            {0.440, -0.0082, -0.1936},
            {0.487, -0.1667, 0.1944},
            {0.487, -0.1899, -0.1756},
            {0.088, 0.142, -0.0626},
            {0.052, -0.136, -0.0086},
            {0.447, -0.1560, 0.1243},
            {0.097, -0.112, 0.1151},
        }};
    }
    return std::nullopt;
}

std::optional<std::array<double, 2>> camberTrimDeg(std::string_view carId) {
    if (physicsModel(carId) == "mx5-cup") {
        return std::array<double, 2>{0.293, 1.017};
    }
    return std::nullopt;
}

std::optional<std::array<std::array<double, 3>, 8>> rearHardpoints(std::string_view carId) {
    if (physicsModel(carId) == "vw-scirocco-gtx") {
        const std::array<double, 3> a0{0.1, -0.09, 0.393};
        const std::array<double, 3> a1{0.8, -0.09, 0.303};
        return std::array<std::array<double, 3>, 8>{
            {a0, a1, a0, a1, {0.06, 0.0, 0.0}, {0.06, -0.14, 0.0}, a1, {0.06, -0.07, -0.1}}};
    }
    return std::nullopt;
}

std::optional<SolidRearAxle> solidRearAxle(std::string_view carId) {
    const std::string_view id = physicsModel(carId);
    if (id == "legends-car") {
        return SolidRearAxle{std::array<std::array<double, 3>, 8>{{
                                 {0.45, -0.0044, 0.1},
                                 {0.45, -0.0174, -0.1},
                                 {0.45, -0.0378, 0.1},
                                 {0.45, -0.0508, -0.1},
                                 {0.05, 0.05, 0.0},
                                 {0.05, -0.05, 0.0},
                                 {0.45, -0.0341, -0.1},
                                 {0.05, 0.0, -0.1},
                             }},
                             0.61};
    }
    if (id == "euronascar") {
        return SolidRearAxle{std::nullopt, 0.8};
    }
    return std::nullopt;
}

bool tsParity(std::string_view carId) {
    return oneOf(physicsModel(carId), {"mtr-496r", "audi-r8-hit"});
}

std::optional<V4Underside> underside(std::string_view carId) {
    if (carId == "amg-gt3") {
        return splitter({0.984, 0.006, 0.51}, {1.003, 0.0, -0.385}, {1.013, -0.002, 0.397},
                        {0.616, 0.002, -0.833});
    }
    if (carId == "aston-vantage-gte") {
        return splitter({0.984, 0.008, 0.633}, {0.929, 0.002, -0.628}, {1.003, 0.001, 0.409},
                        {0.503, 0.001, -0.905});
    }
    if (carId == "audi-r8-hit") {
        return splitter({0.804, 0.026, 1.008}, {0.47, 0.006, -0.904}, {0.601, 0.017, 0.918},
                        {0.018, 0.01, -0.637});
    }
    if (carId == "bmw-m1-procar") {
        return splitter({0.753, 0.005, 0.886}, {0.723, 0.0, -0.429}, {0.741, 0.002, 0.689},
                        {0.306, 0.04, -0.356});
    }
    if (carId == "bmw-m4-gt3") {
        return splitter({0.957, 0.019, 0.614}, {0.965, 0.0, -0.689}, {0.999, 0.0, 0.394},
                        {0.655, -0.001, -0.693});
    }
    if (carId == "bmw-m6-gt3") {
        return splitter({0.884, 0.0, 0.71}, {0.994, 0.0, -0.499}, {1.003, 0.0, 0.453},
                        {0.643, 0.001, -0.838});
    }
    if (carId == "copa-montana") {
        return splitter({0.709, 0.0, 0.83}, {0.846, 0.0, -0.636}, {0.839, 0.001, 0.915},
                        {0.618, 0.013, -0.448});
    }
    if (carId == "f1-2007") {
        return wing({0.023, 0.084, 0.826}, {0.623, 0.066, -0.944}, {0.68, 0.073, 0.91},
                    {0.104, 0.015, -0.11});
    }
    if (carId == "fr35-2014") {
        return wing({0.769, 0.062, 0.968}, {0.739, 0.013, -1.048}, {0.74, 0.008, 0.432},
                    {0.106, 0.068, -0.365});
    }
    if (carId == "lamborghini-diablo-se30-jota") {
        return splitter({0.702, 0.005, 0.861}, {0.527, 0.0, -0.925}, {0.545, 0.0, 0.485},
                        {0.45, 0.05, -0.111});
    }
    if (carId == "lc-gt3") {
        return splitter({0.932, 0.005, 0.683}, {0.964, 0.004, -0.801}, {0.834, 0.002, 0.924},
                        {0.697, 0.017, -0.545});
    }
    if (carId == "lc25") {
        return wing({0.962, 0.058, 0.836}, {0.734, 0.023, -1.194}, {0.782, 0.006, 1.033},
                    {0.465, 0.021, -0.34});
    }
    if (carId == "lc26") {
        return wing({0.013, 0.061, 1.108}, {0.836, 0.051, -0.799}, {0.306, 0.006, 1.135},
                    {0.282, 0.037, -0.156});
    }
    if (carId == "legends-car") {
        return splitter({0.034, 0.014, 0.105}, {0.527, 0.007, -0.684}, {0.42, 0.0, 0.314},
                        {0.389, -0.003, -0.232});
    }
    if (carId == "ligier-jsp4") {
        return splitter({0.765, 0.012, 0.717}, {0.935, 0.0, -0.406}, {0.937, 0.0, 0.381},
                        {0.446, 0.0, -0.517});
    }
    if (carId == "mclaren-mp4-13") {
        return wing({0.715, 0.043, 0.825}, {0.327, 0.046, -0.972}, {0.702, 0.044, 1.002},
                    {0.118, 0.019, -0.198});
    }
    if (carId == "mtr-496r") {
        return splitter({0.938, 0.024, 0.733}, {0.906, 0.0, -0.459}, {0.762, 0.0, 0.627},
                        {0.832, 0.0, -0.672});
    }
    if (carId == "mx5-cup") {
        return splitter({0.469, 0.009, 0.645}, {0.788, -0.001, -0.433}, {0.783, 0.004, 0.786},
                        {0.127, 0.04, -0.39});
    }
    if (carId == "nissan-gtr-gt1") {
        return splitter({0.811, 0.018, 0.75}, {0.837, -0.001, -0.72}, {0.823, 0.0, 0.908},
                        {0.828, -0.003, -0.359});
    }
    return std::nullopt;
}

void applyTrackWidths(std::string_view carId, CarPhysicsConfig& config) {
    if (const auto w = trackWidthsM(carId)) {
        config.chassis.trackWidthFront = (*w)[0];
        config.chassis.trackWidthRear = (*w)[1];
    }
}

void applyWheelbase(std::string_view carId, CarPhysicsConfig& config) {
    const auto wheelbase = wheelbaseM(carId);
    if (!wheelbase) {
        return;
    }
    const double l = *wheelbase;
    ChassisData& ch = config.chassis;
    const double was = ch.wheelbase;
    const double front = (l - was) * (1.0 - ch.frontWeightFraction);
    const double rear = -(l - was) * ch.frontWeightFraction;
    ch.wheelbase = l;
    if (ch.fuelTank) {
        const double z = ch.fuelTank->z;
        ch.fuelTank->z += z > 0.0 ? front : z < 0.0 ? rear : 0.0;
    }
    if (ch.bodyPlan) {
        for (auto& p : *ch.bodyPlan) {
            p[1] *= l / was;
        }
    }
    AeroData& aero = config.aero;
    if (aero.plank) {
        aero.plank->frontZ += front;
        aero.plank->rearZ += rear;
    }
    const double rake = aero.rearTargetHeight - aero.frontTargetHeight;
    const auto rakeDeg = [rake](double wb) { return exact::asin(rake / wb) * (180.0 / std::numbers::pi); };
    const double lean = rakeDeg(l) - rakeDeg(was);
    for (WingData& w : aero.wings) {
        w.positionZ += w.heightRef == HeightRef::Front ? front : w.heightRef == HeightRef::Rear ? rear : 0.0;
        if (w.name == WingName::VenturiFloor) {
            for (auto& p : w.lutAoaCl) {
                p[0] += lean;
            }
            for (auto& p : w.lutAoaCd) {
                p[0] += lean;
            }
        }
    }
}

void applyHardpoints(std::string_view carId, CarPhysicsConfig& config) {
    const auto toList = [](const std::array<std::array<double, 3>, 8>& p) {
        return std::vector<std::array<double, 3>>(p.begin(), p.end());
    };
    if (const auto p = frontHardpoints(carId)) {
        config.suspensions.front.hardpoints = toList(*p);
    }
    std::optional<std::array<std::array<double, 3>, 8>> rear = rearHardpoints(carId);
    if (!rear) {
        if (const auto a = solidRearAxle(carId)) {
            rear = a->arms;
        }
    }
    if (rear) {
        config.suspensions.rear.hardpoints = toList(*rear);
    }
}

void applyMass(std::string_view carId, CarPhysicsConfig& config) {
    ChassisData& ch = config.chassis;
    if (const auto box = bodyBoxM(carId)) {
        const auto [length, width, height] = *box;
        const auto of = [&ch](double a, double b) { return ch.totalMassKg / 12.0 * (a * a + b * b); };
        const double pitch = of(length, height);
        const double yaw = of(length, width);
        const double roll = of(width, height);
        ch.inertia.pitch = pitch;
        ch.inertia.yaw = yaw;
        ch.inertia.roll = roll;
    }
    if (const auto i = wholeCarInertiaKgM2(carId)) {
        ch.inertia.pitch = (*i)[0];
        ch.inertia.yaw = (*i)[1];
        ch.inertia.roll = (*i)[2];
    }
    if (const auto m = unsprungMassKg(carId)) {
        ch.unsprungMassFront = (*m)[0];
        ch.unsprungMassRear = (*m)[1];
    }
    if (const auto z = fuelTankAheadM(carId); z && ch.fuelTank) {
        ch.fuelTank->z = *z;
    }
    if (const auto m = chassisMassKg(carId)) {
        const double k = *m / ch.totalMassKg;
        ch.totalMassKg = *m;
        ch.inertia.pitch *= k;
        ch.inertia.roll *= k;
        ch.inertia.yaw *= k;
    }
}

void applyGripAndBrakes(std::string_view carId, CarPhysicsConfig& config) {
    applyLoadCurve(carId, config);
    applyRelaxation(carId, config);
    applyDxCurve(carId, config);
    applyColdPressure(carId, config);
    applyGtCamberGrip(carId, config);
    const auto change = [carId](PhysicsTyreCompound compound,
                                const TyresCompoundData& data) -> std::optional<std::array<TyreChange, 2>> {
        const auto axles = axleTyres(data);
        const auto f = TyreChange::dry(carId, compound, 0, axles[0].mu, axles[0].peak);
        if (!f) {
            return std::nullopt;
        }
        const auto r = TyreChange::dry(carId, compound, 1, axles[1].mu, axles[1].peak);
        if (!r) {
            return std::nullopt;
        }
        return std::array<TyreChange, 2>{*f, *r};
    };
    const PhysicsTyreCompound startCompound = compoundForSlot(config, v4StartSlot(config));
    std::optional<std::array<TyreChange, 2>> start;
    if (const auto it = config.tyreCompounds.find(startCompound); it != config.tyreCompounds.end()) {
        start = change(startCompound, it->second);
    }
    for (auto& [compound, data] : config.tyreCompounds) {
        const auto c = isWetWeather(compound) ? start : change(compound, data);
        if (c) {
            changeTyres(data, *c);
        }
    }
    if (start) {
        config.chassis.ffbReferenceNm =
            config.chassis.ffbReferenceNm.value_or(kFfbReferenceNm) * (*start)[0].mu.lateral;
    }
    if (const auto nm = brakeTorqueNm(carId)) {
        config.brakes.maxTorqueNm = *nm;
    }
    if (const auto m = brakeDiscMaterial(carId)) {
        config.brakes.discMaterial = *m;
    }
    if (const auto t = brakeDiscStartTempC(carId)) {
        config.brakes.discStartTempC = *t;
    }
    if (const auto share = brakeFrontShare(carId)) {
        config.brakes.frontBias = *share;
    }
    if (const auto d = diffCoastPreload(carId)) {
        config.differential.settings.coast = (*d)[0];
        config.differential.settings.preload = (*d)[1];
    }
    applyLift(carId, config);
    applyAeroYaw(carId, config);
    applyDrag(carId, config);
    applyAeroKit(carId, config);
    if (crankTorqueData(carId)) {
        scalePower(config, config.gearbox.efficiency);
    }
    if (const auto sizes = tyreSize(carId)) {
        for (auto& [compound, data] : config.tyreCompounds) {
            for (std::size_t i = 0; i < 2; ++i) {
                TyreGeometry& g = i == 0 ? data.front : data.rear;
                g.width = (*sizes)[i].width;
                g.radius = (*sizes)[i].radius;
                g.rimRadius = (*sizes)[i].rimRadius;
            }
        }
    }
    if (const auto r = rotatingInertia(carId)) {
        config.chassis.wheelInertiaFront = r->wheelFront;
        config.chassis.wheelInertiaRear = r->wheelRear;
        config.engine.inertia = r->engine.value_or(config.engine.inertia);
    }
    if (const auto k = powerScale(carId)) {
        scalePower(config, *k);
    }
    applyTorqueAnchors(carId, config);
    if (const auto k = coastScale(carId)) {
        for (auto& p : config.engine.coastCurve) {
            p[1] *= *k;
        }
    }
    applyGearRatios(carId, config);
    if (const auto rpm = redlineRpm(carId)) {
        config.gearbox.gears.redlineRpm = *rpm;
    }
    if (const auto rpm = upshiftRpm(carId)) {
        config.gearbox.gears.upshiftRpm = *rpm;
    }
    if (auto map = throttleMap(carId)) {
        config.engine.throttleResponseCurve = std::move(*map);
    }
    if (auto g = discGeometry(carId)) {
        config.brakes.discGeometry = std::move(*g);
    }
    if (const auto c = steerComplianceDegPerKn(carId)) {
        config.chassis.steerComplianceDegPerKn = *c;
    }
}

} // namespace lcd::v4::calibration
