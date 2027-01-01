#pragma once

#include <optional>

/// What a V4 tyre's rubber still grips with once its whole patch slides (upstream's `v4/slide_v4.rs`): past
/// the peak, rubber that rubs faster grips less, so the loss follows the patch's sliding speed beyond the
/// peak: `grip = L + (1 − L) e^(−v (1 − 1/θ)² / v_fade)`, at a sliding speed `v` and `θ` times the peak's
/// slip. A slick has a level along its wheel (locked and turning) and one across it; the compound's own small
/// loss with sliding speed is the brush's, on top.
namespace lcd::v4 {

/// How a tyre is built (upstream's `TyreConstruction`), which sets its mass per square metre where its own
/// mass isn't known
enum class TyreConstruction { RadialSlick, BiasSlick, F1Slick, Treaded };

/// kg/m² of tread and sidewall
double arealDensity(TyreConstruction c);

struct Slide {
    /// The share of its peak it keeps sliding at speed along its wheel, locked
    double level = 0.0;
    /// And along it while the wheel still turns
    double levelTurning = 0.0;
    /// And across it
    double levelAcross = 0.0;
    /// The sliding speed over which it falls to that (m/s)
    double fadeMs = 0.0;
    /// The least sliding speed (m/s) a slide past the peak counts with, come in from rest
    double floorMs = 0.0;

    bool operator==(const Slide&) const = default;

    /// A compound's on a dry road, from its tread's depth (none without wet traits), its wet traits' shift of
    /// working range, its surface's heat capacity and `dy0`
    static Slide dry(bool wetTraits, std::optional<double> treadMm, double tempShift,
                     double surfaceHeatCapacity, double dy0);
    /// This tyre's, built as `construction`: a racing car's cross-ply with road rubber is of the 1960s or 70s
    Slide built(TyreConstruction construction) const;
    /// At `wetness` (0..1)
    Slide at(double wetness) const;
    /// On a wheel whose surface runs at `surfaceMs` while its patch slides at `slideMs`
    Slide turning(double surfaceMs, double slideMs) const;
    /// For a slip `across2` of whose square is across the wheel
    Slide toward(double across2) const;
    /// The share of its peak left at a sliding speed `slideMs` and `theta` times the peak's slip: 1 up to the
    /// peak
    double share(double slideMs, double theta) const;
};

inline constexpr Slide kSlick{0.70, 0.76, 0.84, 3.0, 8.0};
inline constexpr Slide kRoadTyre{0.70, 0.70, 0.70, 12.0, 0.0};
inline constexpr Slide kPeriodTyre{0.87, 0.87, 0.87, 3.0, 0.0};
inline constexpr Slide kWetSlide{0.60, 0.60, 0.60, 8.0, 0.0};

} // namespace lcd::v4
