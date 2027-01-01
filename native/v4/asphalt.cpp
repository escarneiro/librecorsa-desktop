#include "v4/asphalt.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <cmath>

namespace lcd::v4 {

namespace {

double clamp(double x, double low, double high) {
    return x < low ? low : x > high ? high : x;
}

/// W/m² per kPa of the air's vapour deficit, per W/m²K of convection (Lewis: h · 0.622 L / (c P))
constexpr double kLewis = 16.5;
/// mm that wets the whole skin
constexpr double kFullFilm = 0.1;

/// What a step owes to the material, the weather and its length alone: the same for every cell
struct StepTerms {
    double convection;
    /// The sky's temperature to the fourth (K⁴)
    double sky4;
    double epsSigma;
    /// W/m² per kPa; 0 on a dry road
    double evaporation;
    /// kPa of the air's vapour
    double airVapour;
    double sun;
    /// convection times the air's temperature (W/m²)
    double fromAir;
    double air;
    double skinToUnder;
    /// The capacities over the step (W/m²K)
    double skinRate;
    double underRate;
    double a22;
    /// The deep ground's conductance times its temperature (W/m²)
    double fromDeep;

    StepTerms(const AsphaltMaterial& p, const AsphaltWeather& env, double dt) {
        skinToUnder = p.skinToUnder();
        convection = p.convection + p.convectionPerWind * js::max(0.0, env.wind);
        const double sky = skyTemperature(env.air, env.cloud);
        // The wet share of the skin loses heat to the vapour deficit; a dry one none
        const double wet = clamp(js::max(0.0, env.water) / kFullFilm, 0.0, 1.0);
        const double rh = clamp(env.humidity, 0.0, 1.0);
        const double deep = js::max(0.0, p.deepConductance);
        underRate = p.underCapacity() / dt;
        sky4 = sky * sky * sky * sky;
        epsSigma = p.emissivity * kStefanBoltzmann;
        evaporation = wet * kLewis * convection;
        airVapour = rh * saturationVapour(env.air);
        sun = (1.0 - clamp(p.albedo, 0.0, 1.0)) * js::max(0.0, env.sun);
        fromAir = convection * env.air;
        air = env.air;
        skinRate = p.skinCapacity() / dt;
        a22 = underRate + skinToUnder + deep;
        fromDeep = deep * env.deep;
    }

    /// The order of every sum and product is upstream's
    AsphaltFlows advance(AsphaltCell& cell, double friction) const {
        const double ts = cell.skin;
        const double tb = cell.under;
        const double tsk = js::max(150.0, ts + kKelvin);
        const double qSky = epsSigma * (sky4 - tsk * tsk * tsk * tsk);
        const double hRad = 4.0 * epsSigma * tsk * tsk * tsk;
        double qEvap = 0.0, hEvap = 0.0;
        if (evaporation == 0.0 && std::isfinite(airVapour)) {
            // A dry road: a zero coefficient times a finite deficit is that zero, whatever the skin's
            // temperature
            qEvap = -evaporation;
            hEvap = evaporation;
        } else {
            const double es = saturationVapour(ts);
            const double deficit = es - airVapour;
            // Tetens's slope, for the straight line (only while water evaporates)
            const double tc = clamp(ts, -40.0, 90.0);
            const double slope = deficit > 0.0 ? es * 17.27 * 237.3 / ((tc + 237.3) * (tc + 237.3)) : 0.0;
            qEvap = -evaporation * js::max(0.0, deficit);
            hEvap = evaporation * slope;
        }
        const double qFric = js::max(0.0, friction);
        const double qConv = convection * (air - ts);
        // Backward Euler on [skin, under]:
        //  (C_s/dt + h_lin + G) T_s' - G T_b'            = C_s/dt T_s + rhs_s
        //  -G T_s'              + (C_b/dt + G + G_d) T_b' = C_b/dt T_b + G_d T_deep
        const double hLin = convection + hRad + hEvap;
        const double rhsS = sun + qFric + fromAir + (qSky + hRad * ts) + (qEvap + hEvap * ts);
        const double a11 = skinRate + hLin + skinToUnder;
        const double a12 = -skinToUnder;
        const double b1 = skinRate * ts + rhsS;
        const double b2 = underRate * tb + fromDeep;
        const double det = a11 * a22 - a12 * a12;
        const double newS = (b1 * a22 - a12 * b2) / det;
        const double newB = (a11 * b2 - a12 * b1) / det;
        if (std::isfinite(newS) && std::isfinite(newB)) {
            cell.skin = newS;
            cell.under = newB;
        }
        return {sun, qSky, qConv, qEvap, qFric, skinToUnder * (ts - tb)};
    }
};

} // namespace

double saturationVapour(double celsius) {
    const double t = clamp(celsius, -40.0, 90.0);
    return 0.6108 * exact::exp(17.27 * t / (t + 237.3));
}

double skyTemperature(double air, double cloud) {
    const double airK = js::max(200.0, air + kKelvin);
    const double clear = 0.0552 * exact::pow(airK, 1.5);
    const double c = clamp(cloud, 0.0, 1.0);
    return clear + (airK - clear) * c;
}

AsphaltFlows stepCell(AsphaltCell& cell, const AsphaltMaterial& material, const AsphaltWeather& weather,
                      double friction, double seconds) {
    return StepTerms(material, weather, seconds).advance(cell, friction);
}

template <std::size_t N> void AsphaltGrid<N>::addFriction(std::size_t i, double joules) {
    if (i < N && std::isfinite(joules) && joules > 0.0)
        pendingFriction[i] += joules;
}

template <std::size_t N>
void AsphaltGrid<N>::step(double seconds, double stretch, const AsphaltWeather& weather) {
    if (std::isnan(seconds) || seconds <= 0.0 || !std::isfinite(seconds))
        return;
    const double area = js::max(1e-3, stretch * material.frictionStripWidth);
    const double share = clamp(material.frictionRoadShare, 0.0, 1.0);
    const StepTerms terms(material, weather, seconds);
    for (std::size_t i = 0; i < N; i++) {
        terms.advance(cells[i], pendingFriction[i] * share / (area * seconds));
        pendingFriction[i] = 0.0;
    }
}

template <std::size_t N> double AsphaltGrid<N>::meanSkin(std::size_t from, std::size_t to) const {
    if (to <= from)
        return 0.0;
    double sum = 0.0;
    for (std::size_t i = from; i < to; i++)
        sum += cells[i].skin;
    return sum / static_cast<double>(to - from);
}

// The road's stretches (v4/road.hpp)
template struct AsphaltGrid<256>;

} // namespace lcd::v4
