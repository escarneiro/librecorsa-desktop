#pragma once

#include "v4/asphalt.hpp"

#include <array>
#include <cstddef>
#include <optional>

/// Physics V4's road over a session (upstream's `lc-track/src/evolution.rs`, from the web's
/// `TrackEvolutionState`): 256 stretches of the lap, each in five lanes 2.5 m apart about the racing line.
/// Tyres lay rubber where they go and sweep the loose bits off; sliding ones throw marbles to the lanes
/// beside and warm the road. Rubber grips better in the dry and, polished, worse in the wet; rain washes both
/// off. Rubber and marbles are kept as floats of 32 bits, as upstream keeps them, and counted in doubles
/// between.

namespace lcd::v4 {

inline constexpr std::size_t kRoadStretches = 256;
inline constexpr std::size_t kRoadLanes = 5;
inline constexpr double kLaneSpacing = 2.5;
/// Rubber on a road at its natural level
inline constexpr double kBaselineRubber = 0.65;
/// The grip where the road has all the rubber it can take: the most
inline constexpr double kRubberedGrip =
    1.0 + (0.072 * (1.0 - kBaselineRubber) - 0.015 * (1.0 - kBaselineRubber) * (1.0 - kBaselineRubber));
/// Damping of the groove's rubber where marbles lie
inline constexpr double kGrooveDustDamping = 0.25;
/// °C of the road with nothing else known
inline constexpr double kRoadBaseTemperature = 41.0;
/// Wetness over which the polished line is slicker than the road beside it
inline constexpr double kGrooveWetTransition = 0.18;
/// The renderer's stretches: four of the road's each
inline constexpr std::size_t kFluxStretches = 64;

/// The road's starting rubber by the web's names (`SurfaceGripPreset`)
enum class RubberStart { Green, Light, Medium, Natural, Heavy, Saturated };
double rubberOf(RubberStart start);

/// What the road does to a tyre at one place
struct RoadSample {
    /// 0.82 to 1.03
    double grip = 1.0;
    double marbles = 0.0;
    double rubber = kBaselineRubber;
    /// °C
    double temperature = kRoadBaseTemperature;
    /// Grip lost on the polished line when wet (0 or less)
    double grooveWetPenalty = 0.0;
    /// Each wheel's, front right, front left, rear right, rear left
    std::array<double, 4> wheelGrip{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> wheelMarbles{};
};

/// Four of the road's stretches together, for the renderer
struct RoadFlux {
    float rubberLine = 0.0f;
    float wetLine = 0.0f;
    float wetOffLine = 0.0f;
    float marblesOffLine = 0.0f;
    float temperature = 0.0f;
    float standingWater = 0.0f;
    /// Nothing behind it yet: 0
    float rippleEnergy = 0.0f;
};

/// How wet a surface acts (0 to 1) under a film of `mm`
double wetnessOfWater(double mm);
/// Grip lost on polished rubber once wet (0 or less)
double wetGrooveGrip(double rubber, double wetness, double onLine, double severity);
/// The most grip the road gives this wet, whatever its rubber
double bestGrip(double wetness);

class Road {
public:
    /// A lap of `length` (at least 100 m) at the natural rubber
    Road(double length, double baseTemperature);

    double length() const { return length_; }
    /// Back to an even road at `rubber` (or full grip while held)
    void reset(double rubber);
    void reset(RubberStart start) { reset(rubberOf(start)); }
    /// Holds the road at full grip (time trial), or lets it go
    void holdFullGrip(bool on);
    bool fullGrip() const { return fullGripHeld_; }

    /// What a whole car at `s`, `aside` metres from the racing line's `line`, lays with `slide` W of sliding
    void carPass(double s, double aside, double line, double slide, double seconds);
    /// What one wheel lays
    void wheelPass(double s, double aside, double line, double slide, double seconds);
    /// Rain of `rain` (0 to 1) washes the line back towards a green road and sweeps the marbles off
    void weatherWash(double rain, double seconds);
    /// V4's rain on the road, at `weatherWash`'s rates: it takes rubber off and lays none
    void rainOn(double rain, double seconds);

    RoadSample sample(double s, double aside, double line, double wetness, double severity) const;
    /// `sample` into `out`, leaving its wheels alone
    void sampleInto(double s, double aside, double line, double wetness, double severity,
                    RoadSample& out) const;
    /// Each wheel at its own place, wet by its own water where it has some, else by `wetness`. Fills the
    /// wheels only.
    void sampleWheels(const std::array<double, 4>& s, const std::array<double, 4>& aside, double line,
                      const std::array<double, 4>& water, double wetness, double severity,
                      RoadSample& out) const;
    double meanLineRubber() const;
    /// `standingWater` mm in every stretch
    std::array<RoadFlux, kFluxStretches> flux(float standingWater) const;

    /// The road's heat of V4, with the default material the first time
    void stepAsphalt(double seconds, const AsphaltWeather& weather);
    void enableAsphalt(const AsphaltMaterial& material);
    const std::optional<AsphaltGrid<kRoadStretches>>& asphalt() const { return asphalt_; }
    std::optional<AsphaltGrid<kRoadStretches>>& asphalt() { return asphalt_; }

    // As upstream has them public
    std::array<double, kRoadStretches> lineRubber{};
    std::array<double, kRoadStretches> offLineMarbles{};
    std::array<double, kRoadStretches> warmth{};
    std::array<float, kRoadStretches * kRoadLanes> laneRubber{};
    std::array<float, kRoadStretches * kRoadLanes> laneMarbles{};
    double baseTemperature;
    /// How fast it changes: 1 as usual, 0 not at all
    double pace = 1.0;

private:
    std::size_t stretchOf(double s) const;
    void deposit(double s, double aside, double line, double slide, double seconds, bool oneWheel);
    void mirror(std::size_t stretch);
    void wash(double rain, double seconds, bool onlyOff);

    double length_;
    bool fullGripHeld_ = false;
    /// Rain since the last wash (seconds of the heaviest)
    double rain_ = 0.0;
    /// Each lane's share of rubber above the baseline, across the groove
    std::array<double, kRoadLanes> grooveWeight_{};
    std::optional<AsphaltGrid<kRoadStretches>> asphalt_;
};

/// A car's four wheels (front right, front left, rear right, rear left) in the lap's `s` and sideways, about
/// the car's own: by the lap's `tangent` and `binormal` there. A wheel that has no place, or one too near or
/// too far from the car, takes the wheelbase and half the track.
void wheelsOnTheLap(double carS, double carAside, double length, std::array<double, 2> car,
                    std::array<double, 2> tangent, std::array<double, 2> binormal,
                    const std::array<std::optional<std::array<double, 2>>, 4>& wheels, double wheelbase,
                    double halfTrack, std::array<double, 4>& s, std::array<double, 4>& aside);

} // namespace lcd::v4
