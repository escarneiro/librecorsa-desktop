#pragma once

#include "core/curve.hpp"
#include "sim/wet_tyre.hpp"

#include <array>
#include <optional>

/// What a car's file says about a tyre: the web's `TyresCompoundData`. Loads are in N, lengths in m,
/// temperatures in °C, pressures in psi over the outside air's, and slips are ratios or tangents.
namespace lcd {

struct TyreSize {
    double width = 0.0;
    double radius = 0.0;
    double rimRadius = 0.0;
    /// Times `TyrePressureData::springRate`
    double springScale = 1.0;
    /// Of the radius, per rad/s of spin
    std::optional<double> growthPerSpin = std::nullopt;
};

/// The shape of the force against slip
enum class TyreCurve {
    /// Pacejka's Magic Formula
    Magic,
    /// Bristles that stick, then slide. All of the game's cars use it.
    Brush,
};

struct TyreForceData {
    TyreCurve curve = TyreCurve::Magic;
    /// Friction at the reference load, sideways (y) and along the wheel (x), and how it changes with load:
    /// by (load / reference load) to the power of this less 1
    double frictionY = 0.0;
    double frictionX = 0.0;
    double loadExponentY = 1.0;
    double loadExponentX = 1.0;
    /// Load against friction, in place of the above
    std::optional<CurvePoints> frictionCurveY = std::nullopt;
    std::optional<CurvePoints> frictionCurveX = std::nullopt;
    double referenceLoad = 0.0;
    /// Of the friction along the wheel when braking
    double brakingGain = 0.0;

    /// Where the force is highest: degrees sideways, at the reference load, and a slip ratio along the wheel
    double peakSlipAngle = 7.5;
    double peakSlipRatio = 0.0;
    /// The load of the highest cornering stiffness, in reference loads
    double stiffestLoad = 0.0;

    /// Past the peak the force falls to this share of it
    double slidingLevel = 1.0;
    /// When set, the fall follows `slidingDecay`. When not, a brush tyre's force doesn't fall, and the Magic
    /// Formula's reaches `slidingLevel` at three times the peak's slip.
    bool decays = false;
    double slidingDecay = 0.0;

    // The Magic Formula's crossed effects of slip along the wheel and sideways
    bool crossed = false;
    double xShiftByY = 0.0;
    double xLossByY = 0.0;
    double yShiftByX = 0.0;
    double yLossByX = 0.0;

    // The brush's
    /// More force below the peak
    double fullness = 0.0;
    /// Of the peak's slip angle from the reference load to twice that
    double peakSlipLoadGain = 0.0;
    /// For that gain only, where it isn't `referenceLoad`
    std::optional<double> peakSlipLoad = std::nullopt;
    double peakSlipPressureGain = 0.0;
    /// How the two slips add up: 2 for a circle
    double combinedExponent = 2.0;
    /// Stiffness along the wheel over that sideways. When missing, from the two peak slips.
    std::optional<double> stiffnessRatio = std::nullopt;
    /// Of the grip, per m/s of sliding
    double slidingSpeedLoss = 0.0;

    double relaxationX = 0.0;
    double relaxationY = 0.0;
    /// Share of the load, its growth with speed squared, and with slip up to `rollingMaxSlip` peaks
    double rollingResistance = 0.0;
    double rollingSpeedGain = 0.0;
    double rollingSlipGain = 0.0;
    std::optional<double> rollingMaxSlip = std::nullopt;
    /// Ns/m
    double verticalDamping = 0.0;
    /// Pneumatic trail without slip, of half the contact patch's length
    std::optional<double> trailShare = std::nullopt;
};

/// The rim, and the air in the tyre. The defaults are a typical racing wheel's.
struct RimData {
    /// J/K
    double rimHeatCapacity = 4600.0;
    double gasHeatCapacity = 52.0;
    /// Of the brake disc that faces the rim (m²), and how well that radiates
    double discArea = 0.07;
    double discEmissivity = 0.58;
    /// W/K: at rest, and per m/s
    std::array<double, 2> discToRim{2.8, 0.08};
    std::array<double, 2> rimToAir{6.5, 0.52};
    double rimToGas = 16.5;
    double carcassToGas = 22.0;
    /// Of the carcass's volume, per psi
    double stretch = 0.0018;
};

/// Heat in three layers: the tread's surface, its bulk, and the carcass. Capacities are in J/K and flows in
/// W/K, for the front tyre's size.
struct TyreHeatData {
    /// Temperature against grip
    CurvePoints grip;
    /// The temperatures it works best at, low and high
    std::array<double, 2> best{};

    double surfaceCapacity = 0.0;
    double carcassCapacity = 0.0;
    /// The flow from which the two below are made when missing
    double surfaceToCarcass = 0.0;
    std::optional<double> bulkCapacity = std::nullopt;
    std::optional<double> surfaceToBulk = std::nullopt;
    std::optional<double> bulkToCarcass = std::nullopt;

    /// Of the sliding power that goes into the tyre, and of that into the bulk
    double slidingHeat = 0.0;
    double slidingHeatToBulk = 0.22;
    /// When set, the sliding heat is that of the force at its peak
    bool slidingHeatAtPeak = false;
    /// Rolling heat per N of load and m/s, in the carcass and bulk, and the bulk's share of it
    double rollingHeat = 0.0;
    double rollingHeatToBulk = 0.6;
    /// The same in the surface
    double rollingHeatSurface = 0.0;

    /// To the air: at rest, per m/s, and per (m/s)²
    std::array<double, 3> surfaceCooling{};
    std::array<double, 2> carcassCooling{};
    std::optional<double> toRoad = std::nullopt;
    RimData rim;

    /// Change of the spring rate per °C from that temperature
    double springPerDegree = 0.0;
    double springTemperature = 0.0;
    /// Of the load onto the inner strip per radian of camber
    std::optional<double> camberShift = std::nullopt;
    /// How pressure changes the sliding heat, and loads the middle strip
    double pressureHeat = 0.0;
    double pressureCrown = 0.0;

    /// How fast a brush tyre's tread grains when cold and blisters when hot
    struct Tread {
        double grainGain = 0.0;
        double grainExponent = 0.0;
        double blisterGain = 0.0;
        double blisterExponent = 0.0;
        /// Graining goes as the tread slides, not as it rolls
        bool wearsOffSliding = false;
    };
    std::optional<Tread> tread = std::nullopt;
    /// Loss of grip when overheated on a dry road, from 0 to 1.5. When missing, from the kind of tyre.
    std::optional<double> overheating = std::nullopt;
    /// Of the grip for good, per square root of 1000 degree-seconds over the best temperatures
    double heatHistory = 0.0025;
};

struct TyrePressureData {
    /// Hot, for the most grip
    double best = 0.0;
    /// Cold, when the file gives it
    std::optional<double> set = std::nullopt;
    /// Where the cold pressure is set
    double coldTemperature = 0.0;
    /// When it isn't `coldTemperature`
    std::optional<double> blanketTemperature = std::nullopt;
    /// Pressure against N/m
    CurvePoints springRate;
    double rollingGain = 0.0;
    /// Grip lost per (relative error)², or per psi when that is given
    double gripLoss = 0.0;
    std::optional<double> gripLossPerPsi = std::nullopt;
};

struct TyreCamberData {
    /// Sideways push of a leaning tyre: gain, and its linear and cubic parts
    double thrust = 0.0;
    double thrustLinear = 0.0;
    double thrustCubic = 0.0;
    /// Grip is 1 + linear x + square x², with the camber x in radians
    double gripYLinear = 0.0;
    double gripYSquare = 0.0;
    double gripXLinear = 0.0;
    double gripXSquare = 0.0;
    /// Degrees against grip sideways, in place of the above
    std::optional<CurvePoints> gripYCurve = std::nullopt;
};

struct TyreWearData {
    /// Kilometres slid against grip in % of new. It's worn out at the last point.
    CurvePoints curve;
    /// Sliding under more than the reference load counts for more
    bool byLoad = false;
    std::optional<double> referenceLoad = std::nullopt;
};

/// One compound as fitted to one axle. The web version keeps one set of data for both axles and what differs
/// at the rear: here what loads the file merges them, and scales the rear's reference load by its width when
/// the file doesn't give one.
struct TyreData {
    TyreSize size;
    TyreForceData force;
    TyreHeatData heat;
    TyrePressureData pressure;
    TyreCamberData camber;
    /// Missing for a slick
    std::optional<WetTraits> wet = std::nullopt;
    std::optional<TyreWearData> wear = std::nullopt;
    /// Times how fast a locked wheel grinds a flat spot
    double flatSpotSoftness = 1.0;
};

} // namespace lcd
