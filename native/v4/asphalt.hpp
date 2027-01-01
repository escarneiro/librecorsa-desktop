#pragma once

#include <array>
#include <cstddef>

/// Physics V4's road temperature (upstream's `lc-track/src/asphalt_thermal.rs`): a thin skin, the few
/// millimetres a tyre touches, over a thick layer under it, for each stretch of the lap. The skin takes the
/// sun, gives heat to the sky, trades it with the air, loses it to water evaporating, and gets the tyres'
/// sliding; the layer under it links it to the deep ground. Both are moved on together by backward Euler, the
/// sky and the water taken as straight lines about the skin's temperature, so a step of any length is steady.

namespace lcd::v4 {

inline constexpr double kStefanBoltzmann = 5.670'374'419e-8;
inline constexpr double kKelvin = 273.15;

/// The road's material and its surroundings, for each square metre
struct AsphaltMaterial {
    /// m
    double skinDepth = 0.005;
    double underDepth = 0.15;
    /// kg/m³, J/kgK, W/mK
    double density = 2300.0;
    double specificHeat = 920.0;
    double conductivity = 1.2;
    double emissivity = 0.93;
    /// Of the sunlight (fresh black asphalt 0.05, worn grey 0.15)
    double albedo = 0.08;
    /// W/m²K in still air, and more per m/s of wind
    double convection = 5.7;
    double convectionPerWind = 3.8;
    /// W/m²K from the layer under the skin to the deep ground
    double deepConductance = 3.0;
    /// m: the tyres' heat in a stretch spreads over its length times this
    double frictionStripWidth = 2.0;
    /// Of the tyres' sliding power, what goes into the road: by the thermal effusivities, asphalt 1590, tread
    /// 720
    double frictionRoadShare = 1590.0 / (1590.0 + 720.0);

    double skinCapacity() const { return density * specificHeat * skinDepth; }
    double underCapacity() const { return density * specificHeat * underDepth; }
    /// Skin to the layer under it, middle to middle
    double skinToUnder() const { return conductivity / (0.5 * (skinDepth + underDepth)); }
};

/// The weather over the road, the same all round the lap
struct AsphaltWeather {
    double air = 20.0;
    /// W/m² on level ground: 0 at night, about 1000 at a clear noon
    double sun = 0.0;
    /// 0 to 1: the sky's temperature from a clear sky's to the air's
    double cloud = 1.0;
    /// m/s
    double wind = 0.0;
    /// 0 to 1
    double humidity = 0.6;
    /// mm standing on the road; 0.1 mm wets the whole skin
    double water = 0.0;
    /// °C of the deep ground
    double deep = 20.0;

    /// A still, dry, overcast day at `air`, the ground as warm
    static AsphaltWeather neutral(double air) { return {.air = air, .deep = air}; }
};

struct AsphaltCell {
    double skin = 0.0;
    double under = 0.0;
};

/// The heat into the skin over a step (W/m², + warms it)
struct AsphaltFlows {
    double sun = 0.0;
    double sky = 0.0;
    double air = 0.0;
    double evaporation = 0.0;
    double friction = 0.0;
    double toUnder = 0.0;
};

/// Over water (kPa), by Tetens
double saturationVapour(double celsius);
/// K: Swinbank's clear sky, toward the air's temperature under cloud
double skyTemperature(double air, double cloud);

/// Moves one cell on by `seconds`, with `friction` W/m² of the tyres' heat on its skin. Returns the flows at
/// its start.
AsphaltFlows stepCell(AsphaltCell& cell, const AsphaltMaterial& material, const AsphaltWeather& weather,
                      double friction, double seconds);

/// The lap's stretches, and the tyres' heat waiting to go in
template <std::size_t N> struct AsphaltGrid {
    AsphaltMaterial material;
    std::array<AsphaltCell, N> cells;
    /// J laid into each stretch since the last step, before the road's share
    std::array<double, N> pendingFriction{};

    AsphaltGrid(const AsphaltMaterial& m, double celsius) : material(m) { cells.fill({celsius, celsius}); }

    void addFriction(std::size_t i, double joules);
    /// Each stretch `stretch` metres long. Spends the pending heat.
    void step(double seconds, double stretch, const AsphaltWeather& weather);
    /// Of stretches `from` to before `to`
    double meanSkin(std::size_t from, std::size_t to) const;
};

} // namespace lcd::v4
