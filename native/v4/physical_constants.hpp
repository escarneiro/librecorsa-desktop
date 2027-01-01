#pragma once

// Physics V4's constants that both the car's parts and the road's temperature use, so that a file may include
// both
namespace lcd::v4 {

/// W/(m² K⁴)
inline constexpr double kStefanBoltzmann = 5.670374419e-8;
/// 0 °C
inline constexpr double kKelvin = 273.15;

} // namespace lcd::v4
