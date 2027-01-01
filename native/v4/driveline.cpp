#include "v4/driveline.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>

namespace lcd::v4 {

namespace {

constexpr double kGearboxInertiaShare = 0.25;
constexpr double kTorsionDampingRatio = 0.06;
constexpr double kFlangeInertiaShare = 0.03;
constexpr double kFlangeInertiaMin = 0.01;
constexpr double kFlangeInertiaMax = 0.08;
constexpr double kHalfshaftDefaultHz = 30.0;
constexpr double kHalfshaftDampingRatio = 0.1;
constexpr double kRampMinDeg = 10.0;
constexpr double kRampMaxDeg = 89.0;
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kDeg2Rad = std::numbers::pi / 180.0;

double softRow(double& wp, double& wq, double ip, double iq, double b, double s, double& acc) {
    const double u = wp - wq;
    const double d = (b + s * u - acc) / (1.0 + s * (1.0 / ip + 1.0 / iq));
    acc += d;
    wp -= d / ip;
    wq += d / iq;
    return d;
}

struct SpringTerms {
    double b;
    double s;
};

SpringTerms springTerms(double h, double k, double c, double twist, double uN) {
    const double s = 0.5 * h * c + 0.25 * h * h * k;
    return {h * k * twist + s * uN, s};
}

} // namespace

double openThrottleDragNm(double closedNm, std::optional<double> sizeL) {
    const double pumpingNm =
        sizeL ? kPumpingPa * 1e-3 * *sizeL / (4.0 * std::numbers::pi) : kPumpingShare * closedNm;
    return js::max(0.0, closedNm - pumpingNm);
}

double torsionFrequencyHz(double totalMassKg) {
    return js::min(295.0, js::max(147.0, 295.0 - 0.25 * (finiteOr(totalMassKg, 750.0) - 750.0)));
}

double effectiveRampDeg(double coeff, double rampDeg) {
    const double r = js::min(kRampMaxDeg, js::max(kRampMinDeg, finiteOr(rampDeg, 45.0))) * kDeg2Rad;
    const double sin = exact::sin(r);
    const double cos = exact::cos(r);
    const double cot = js::max(0.0, finiteOr(coeff, 0.0)) * cos / sin;
    return exact::atan2(1.0, cot) / kDeg2Rad;
}

DrivelineV4Params DrivelineV4Params::forCar(double engineInertia, double totalMassKg,
                                            double drivenWheelInertia,
                                            std::optional<std::array<double, 2>> halfshaft) {
    DrivelineV4Params p;
    const double iEng = engineInertia * (1.0 - kGearboxInertiaShare);
    const double iGb = engineInertia * kGearboxInertiaShare;
    const double f = torsionFrequencyHz(totalMassKg);
    const double k = TorsionalParams::stiffnessForFrequency(iEng, iGb, f);
    const double iRed = iEng * iGb / (iEng + iGb);
    const double c = 2.0 * kTorsionDampingRatio * std::sqrt(k * iRed);
    p.torsion = {iEng, iGb, k, c};
    p.iFlange =
        js::min(kFlangeInertiaMax, js::max(kFlangeInertiaMin, kFlangeInertiaShare * drivenWheelInertia));
    if (halfshaft) {
        p.kHalf = (*halfshaft)[0];
        p.cHalf = (*halfshaft)[1];
    } else {
        const double w = kTwoPi * kHalfshaftDefaultHz;
        p.kHalf = w * w * drivenWheelInertia;
        p.cHalf = 2.0 * kHalfshaftDampingRatio * std::sqrt(p.kHalf * drivenWheelInertia);
    }
    return p;
}

SalisburyDiff DrivelineV4Params::salisbury(double preloadNm, double power, double coast, double faces,
                                           double rampPowerDeg, double rampCoastDeg) const {
    return SalisburyDiff({preloadNm, 1.0, faces, 1.0, 1.0, effectiveRampDeg(power, rampPowerDeg),
                          effectiveRampDeg(coast, rampCoastDeg), iFlange, iFlange});
}

TorsionalState cnPairStep(const TorsionalParams& p, const TorsionalState& st, double tEng, double tGb,
                          double h) {
    const double uN = st.omegaEng - st.omegaGb;
    const auto [b, s] = springTerms(h, p.kNmPerRad, p.cNmsPerRad, st.twistRad, uN);
    double we = st.omegaEng + h * tEng / p.iEng;
    double wg = st.omegaGb + h * tGb / p.iGb;
    double acc = 0.0;
    softRow(we, wg, p.iEng, p.iGb, b, s, acc);
    return {we, wg, st.twistRad + 0.5 * h * (uN + (we - wg))};
}

DrivelineV4Output solveDrivelineV4(const DrivelineV4Params& p, DrivelineV4State& st,
                                   const DrivelineV4Input& inp, const SalisburyDiff& diff) {
    const double h = inp.h;
    const std::size_t dl = inp.driven[0], dr = inp.driven[1];
    const TorsionalParams& tp = p.torsion;
    const double iE = tp.iEng, iG = tp.iGb, iF = p.iFlange;
    const auto& iw = inp.wheelInertia;
    if (st.valid) {
        const double je = inp.omegaEng - st.omegaEngEnd;
        st.omegaGb += je;
        st.omegaFlange[0] += inp.wheelOmega[dl] - st.omegaWheelEnd[0];
        st.omegaFlange[1] += inp.wheelOmega[dr] - st.omegaWheelEnd[1];
    } else {
        st = DrivelineV4State{};
        st.omegaGb = inp.omegaEng;
        st.omegaFlange = {inp.wheelOmega[dl], inp.wheelOmega[dr]};
        st.valid = true;
    }
    const bool clutchOn = inp.clutchCapNm > 0.0 && inp.ratio != 0.0;
    const double half = 0.5 * inp.ratio;
    const double uEgN = inp.omegaEng - st.omegaGb;
    const auto [bEg, sEg] = springTerms(h, tp.kNmPerRad, tp.cNmsPerRad, st.twistEg, uEgN);
    const std::array<double, 2> uHN{st.omegaFlange[0] - inp.wheelOmega[dl],
                                    st.omegaFlange[1] - inp.wheelOmega[dr]};
    const auto [bH0, sH] = springTerms(h, p.kHalf, p.cHalf, st.twistHalf[0], uHN[0]);
    const double bH1 = springTerms(h, p.kHalf, p.cHalf, st.twistHalf[1], uHN[1]).b;
    const std::array<double, 2> bH{bH0, bH1};
    double we = 0.0, wg = 0.0;
    bool egDone = false;
    if (clutchOn) {
        we = inp.omegaEng + h * inp.tEng / iE;
        wg = st.omegaGb;
    } else {
        TorsionalState ts{inp.omegaEng, st.omegaGb, st.twistEg};
        TorsionalStepper(tp, h).step(ts, inp.tEng, 0.0);
        we = ts.omegaEng;
        wg = ts.omegaGb;
        st.twistEg = ts.twistRad;
        egDone = true;
    }
    std::array<double, 2> wf = st.omegaFlange;
    std::array<double, 4> ww = inp.wheelFree;
    std::array<double, 4> accB{};
    double accEg = 0.0, accC = 0.0, accD = 0.0;
    std::array<double, 2> accH{};
    const double mC = clutchOn ? 1.0 / (1.0 / iG + 2.0 * half * half / iF) : 0.0;
    const double cMax = inp.clutchCapNm * h;
    const double iRel = 0.5 * iF;
    DiffMode mode = DiffMode::Open;
    double cap = 0.0;
    for (std::size_t it = 0; it < kV4DrivelineIterations; ++it) {
        for (std::size_t i = 0; i < 4; ++i) {
            const double max = inp.brakeNm[i] * h;
            const double prev = accB[i];
            accB[i] = js::min(max, js::max(-max, prev - ww[i] * iw[i]));
            ww[i] += (accB[i] - prev) / iw[i];
        }
        if (clutchOn) {
            softRow(we, wg, iE, iG, bEg, sEg, accEg);
            const double c = wg - half * (wf[0] + wf[1]);
            const double prev = accC;
            accC = js::min(cMax, js::max(-cMax, prev - c * mC));
            const double d = accC - prev;
            wg += d / iG;
            wf[0] -= half * d / iF;
            wf[1] -= half * d / iF;
        }
        const std::array<std::size_t, 2> drivenIdx{dl, dr};
        for (std::size_t k = 0; k < 2; ++k) {
            const std::size_t w = drivenIdx[k];
            double f = wf[k], wh = ww[w];
            softRow(f, wh, iF, iw[w], bH[k], sH, accH[k]);
            wf[k] = f;
            ww[w] = wh;
        }
        const double tIn = (-accC / h) * inp.ratio;
        cap = diff.lockCapacity(tIn, inp.tActiveClamp);
        if (cap > 0.0) {
            const double total = accD + (wf[0] - wf[1]) * iRel;
            const double jMax = cap * h;
            if (std::fabs(total) <= jMax) {
                const double w = 0.5 * (wf[0] + wf[1]);
                wf = {w, w};
                accD = total;
                mode = DiffMode::Locked;
            } else {
                const double next = total > 0.0 ? jMax : -jMax;
                const double d = next - accD;
                wf[0] -= d / iF;
                wf[1] += d / iF;
                accD = next;
                mode = DiffMode::Slipping;
            }
        } else {
            mode = DiffMode::Open;
        }
    }
    if (!egDone)
        st.twistEg += 0.5 * h * (uEgN + (we - wg));
    for (std::size_t k = 0; k < 2; ++k) {
        const std::size_t w = k == 0 ? dl : dr;
        st.twistHalf[k] += 0.5 * h * (uHN[k] + (wf[k] - ww[w]));
    }
    const double omegaEng = js::max(0.0, we);
    st.omegaGb = wg;
    st.omegaFlange = wf;
    st.omegaEngEnd = omegaEng;
    st.omegaWheelEnd = {ww[dl], ww[dr]};
    st.mode = mode;
    st.capacityNm = cap;
    st.diffTransferNm = accD / h;
    st.clutchTorqueNm = -accC / h;
    st.shaftTorqueNm = egDone ? tp.kNmPerRad * st.twistEg : accEg / h;
    st.halfTorqueNm = {accH[0] / h, accH[1] / h};
    return {omegaEng, ww, st.halfTorqueNm};
}

} // namespace lcd::v4
