#include "v4/slide.hpp"

#include "v4/rust.hpp"

namespace lcd::v4 {

namespace {
/// m/s over which a slick's least sliding speed comes in from rest
constexpr double kFloorOnset = 1.0;
} // namespace

double arealDensity(TyreConstruction c) {
    switch (c) {
    case TyreConstruction::RadialSlick:
        return 10.0;
    case TyreConstruction::BiasSlick:
        return 9.0;
    case TyreConstruction::F1Slick:
        return 8.5;
    case TyreConstruction::Treaded:
        return 11.5;
    }
    return 10.0;
}

Slide Slide::dry(bool wetTraits, std::optional<double> treadMm, double tempShift, double surfaceHeatCapacity,
                 double dy0) {
    if (treadMm && *treadMm == 0.0)
        return kSlick;
    // Grooved, and no rain compound
    const bool roadTread = treadMm.has_value() && wetTraits && tempShift >= -5.0;
    const bool roadRubber = surfaceHeatCapacity <= 1200.0 && dy0 <= 1.30;
    return roadTread || roadRubber ? kRoadTyre : kSlick;
}

Slide Slide::built(TyreConstruction construction) const {
    return *this == kRoadTyre && construction == TyreConstruction::BiasSlick ? kPeriodTyre : *this;
}

Slide Slide::at(double wetness) const {
    return {level + (kWetSlide.level - level) * wetness,
            levelTurning + (kWetSlide.levelTurning - levelTurning) * wetness,
            levelAcross + (kWetSlide.levelAcross - levelAcross) * wetness,
            fadeMs + (kWetSlide.fadeMs - fadeMs) * wetness,
            floorMs + (kWetSlide.floorMs - floorMs) * wetness};
}

Slide Slide::turning(double surfaceMs, double slideMs) const {
    const double surface = std::fabs(surfaceMs);
    const double fresh = surface > 0.0 ? surface / (surface + slideMs) : 0.0;
    Slide s = *this;
    s.level = level + (levelTurning - level) * fresh;
    return s;
}

Slide Slide::toward(double across2) const {
    Slide s = *this;
    s.level = level + (levelAcross - level) * across2;
    return s;
}

double Slide::share(double slideMs, double theta) const {
    if (theta <= 1.0)
        return 1.0;
    const double past = 1.0 - 1.0 / theta;
    const double v = rmax(slideMs, 0.0);
    double vEff = v;
    if (floorMs > 0.0 && v > 0.0) {
        const double base = floorMs * v / (v + kFloorOnset);
        vEff = exact::hypot(v, base);
    }
    return level + (1.0 - level) * exact::exp(-vEff * past * past / fadeMs);
}

} // namespace lcd::v4
