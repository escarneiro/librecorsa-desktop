#pragma once

#include <optional>
#include <vector>

/// Physics V4's energy rules of 2026 (upstream's `lc-sim/src/ers_2026.rs`): the battery's deployment held to
/// the speed's limit, cut down at the rules' rate once the driver is flat out, the boost and the superclip
/// (harvesting at full throttle on a long straight).
namespace lcd::v4 {

enum class EnergySession { Race, Practice, TimeTrial };
enum class ErsCurveSet { Base, Rev1 };

struct LapStretch {
    double fromM = 0.0;
    double toM = 0.0;
};
enum class EnergyCircuitSource { Fia2026, Derived };
struct BigCutStretch {
    LapStretch stretch;
    double maxW = 0.0;
    bool timeTrialOnly = false;
};
struct ResetStretch {
    LapStretch stretch;
    bool timeTrialOnly = false;
};
struct ThresholdStretch {
    LapStretch stretch;
    double kmh = 0.0;
};

struct F1EnergyCircuit {
    EnergyCircuitSource source = EnergyCircuitSource::Derived;
    double rechargeRaceJ = 0.0;
    double rechargePracticeJ = 0.0;
    double rechargeTimeTrialJ = 0.0;
    double overtakeExtraJ = 0.0;
    ErsCurveSet curves = ErsCurveSet::Base;
    std::vector<LapStretch> alt1;
    std::vector<BigCutStretch> bigCut;
    std::vector<ResetStretch> reset;
    double cutRateWps = 0.0;
    std::optional<double> detectionM;
    std::optional<double> activationM;
    std::vector<LapStretch> overtakeZones;
    std::vector<ThresholdStretch> threshold;
    std::optional<double> rechargeOutLapJ;
    std::optional<double> detectionGapS;

    double recharge(EnergySession session) const;
    double speedThresholdKmh(double lapS) const;
};

bool inStretch(double s, const LapStretch& w);

struct F12026ErsRules {
    double maxDcW;
    double maxTorqueNm;
    double storeJ;
    double rechargePerLapJ;
    double overtakeRechargeJ;
    double mechPerDc;
    double standingStartKmh;
    double limitStepW;
    double limitHoldS;
    double limitRateWps;
    double limitFreeBelowW;
    double limitFreeBelowKmh;
};
inline constexpr F12026ErsRules kF12026Ers{350'000.0, 500.0,     4'000'000.0, 8'500'000.0, 500'000.0, 0.97,
                                           50.0,      150'000.0, 1.0,         100'000.0,   100'000.0, 210.0};
inline constexpr double kSuperclipDcW = 350'000.0;
inline constexpr double kSuperclipRampWps = 540'000.0;
inline constexpr double kBoostRampWps = 2'000'000.0;
inline constexpr double kDeployThrottleStart = 0.6;
inline constexpr double kCutEnergyMarginJ = 20'000.0;
inline constexpr double kBoostRaceFloorW = 150'000.0;
inline constexpr double kLowGripMinCutW = 250'000.0;

double cutEnergyJ(double fromW, double rateWps);
double maxSafeDeployW(double energyJ, double rateWps);
double ersKDeployLimitW(double speedKmh, bool overtake, ErsCurveSet curves, bool alt1);
double ersValueSPerMj(double speedMs, double toBrakeM, double massKg);

struct ErsStepInput {
    double h = 0.0;
    double speedKmh = 0.0;
    double throttle = 0.0;
    bool shifting = false;
    double soc = 0.0;
    bool overtake = false;
    double overtakeShare = 0.0;
    ErsCurveSet curves = ErsCurveSet::Base;
    bool alt1Sector = false;
    double cutStepW = 0.0;
    double cutRateWps = 0.0;
    bool resetSector = false;
    bool boost = false;
    bool boostCapped = false;
    bool boostHoldOnly = false;
    double share = 0.0;
    double fillShare = 0.0;
    double valueSPerMj = 0.0;
    double deployAboveSPerMj = 0.0;
    double superclipBelowSPerMj = 0.0;
    double superclipRoomJ = 0.0;
    double slowBelowKmh = 0.0;
    double minCutW = 0.0;
    bool demandRampsThroughShift = false;
};

struct Ers2026State {
    double levelW = 0.0;
    bool inPeriod = false;
    bool limited = false;
    double holdS = 0.0;
    bool prevFlatOut = false;
    bool superclipping = false;
    double superclipW = 0.0;
    bool superclipInhibited = false;
    bool standingStart = false;
    bool boostHeld = false;
    double boostFromW = 0.0;
    double flatS = 0.0;
};

class Ers2026Control {
public:
    double lastDcW = 0.0;
    double deployCeilingW = 0.0;
    double fillCeilingW = 0.0;

    const Ers2026State& state() const { return s_; }
    void armStandingStart() { s_.standingStart = true; }
    bool isStandingStart() const { return s_.standingStart; }
    void reset() { *this = Ers2026Control{}; }
    void release();
    bool boosting() const { return s_.boostHeld; }
    bool clipping() const { return s_.limited; }
    /// The battery's power for this step (W): + deployed, − harvested by the superclip
    double step(const ErsStepInput& i);

private:
    Ers2026State s_;
};

} // namespace lcd::v4
