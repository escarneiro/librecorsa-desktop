// Written by tools/v4-ggv-gen.py from upstream's lc-ai `ggv_tables.rs` and `ggv_tables_v4.rs`: don't edit
#include "v4/world/ggv_tables.hpp"

#include <array>

namespace lcd::v4 {

namespace {

constexpr std::array<double, 8> kGgvF12026Car_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvF12026Car_lat_g{1.817, 2.101, 2.41, 2.878, 3.447, 4.1, 4.831, 5.355};
constexpr std::array<double, 8> kGgvF12026Car_brake_g{2.002, 2.237, 2.499, 2.856, 3.279, 3.652, 3.818, 3.933};
constexpr std::array<double, 8> kGgvF12026Car_accel_g{1.252, 1.327, 1.228, 1.009, 0.761, 0.506, 0.305, 0.015};
constexpr GgvTable kGgvF12026Car{kGgvF12026Car_speeds_ms,
                                 kGgvF12026Car_lat_g,
                                 kGgvF12026Car_brake_g,
                                 kGgvF12026Car_accel_g,
                                 1.0,
                                 250.0 / 12.6,
                                 3.382};

constexpr std::array<double, 8> kGgvAmgGt3_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvAmgGt3_lat_g{1.63, 1.711, 1.803, 1.937, 2.083, 2.247, 2.408, 2.487};
constexpr std::array<double, 8> kGgvAmgGt3_brake_g{1.68, 1.757, 1.86, 1.985, 2.129, 2.266, 2.337, 2.411};
constexpr std::array<double, 8> kGgvAmgGt3_accel_g{0.805, 0.718, 0.551, 0.403, 0.272, 0.157, 0.046, -0.397};
constexpr GgvTable kGgvAmgGt3{
    kGgvAmgGt3_speeds_ms, kGgvAmgGt3_lat_g, kGgvAmgGt3_brake_g, kGgvAmgGt3_accel_g, 1.0, 320.0 / 12.6, 2.65};

constexpr std::array<double, 8> kGgvLcGt3_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvLcGt3_lat_g{1.63, 1.71, 1.82, 1.96, 2.11, 2.29, 2.45, 2.53};
constexpr std::array<double, 8> kGgvLcGt3_brake_g{1.68, 1.76, 1.87, 1.99, 2.13, 2.26, 2.33, 2.41};
constexpr std::array<double, 8> kGgvLcGt3_accel_g{0.81, 0.71, 0.55, 0.4, 0.27, 0.16, 0.04, -0.4};
constexpr GgvTable kGgvLcGt3{
    kGgvLcGt3_speeds_ms, kGgvLcGt3_lat_g, kGgvLcGt3_brake_g, kGgvLcGt3_accel_g, 1.0, 320.0 / 12.6, 2.7};

constexpr std::array<double, 8> kGgvBmwM6Gt3_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvBmwM6Gt3_lat_g{1.366, 1.422, 1.498, 1.593, 1.697, 1.807, 1.918, 2.034};
constexpr std::array<double, 8> kGgvBmwM6Gt3_brake_g{1.539, 1.57, 1.643, 1.685, 1.735, 1.798, 1.869, 1.967};
constexpr std::array<double, 8> kGgvBmwM6Gt3_accel_g{0.845, 0.767, 0.561, 0.399, 0.263, 0.139, 0.02, -0.085};
constexpr GgvTable kGgvBmwM6Gt3{kGgvBmwM6Gt3_speeds_ms,
                                kGgvBmwM6Gt3_lat_g,
                                kGgvBmwM6Gt3_brake_g,
                                kGgvBmwM6Gt3_accel_g,
                                1.0,
                                283.0 / 15.0,
                                2.9};

constexpr std::array<double, 8> kGgvMx5Gt4_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvMx5Gt4_lat_g{1.228, 1.24, 1.272, 1.32, 1.381, 1.446, 1.538, 1.798};
constexpr std::array<double, 8> kGgvMx5Gt4_brake_g{1.407, 1.538, 1.609, 1.683, 1.768, 1.833, 1.896, 1.98};
constexpr std::array<double, 8> kGgvMx5Gt4_accel_g{0.677, 0.561, 0.378, 0.281, 0.169, 0.077, -0.297, -0.378};
constexpr GgvTable kGgvMx5Gt4{
    kGgvMx5Gt4_speeds_ms, kGgvMx5Gt4_lat_g, kGgvMx5Gt4_brake_g, kGgvMx5Gt4_accel_g, 1.0, 450.0 / 15.3, 2.39};

constexpr std::array<double, 8> kGgvAstonVantageGte_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvAstonVantageGte_lat_g{1.549, 1.62,  1.701, 1.83,
                                                          1.98,  2.203, 2.351, 2.426};
constexpr std::array<double, 8> kGgvAstonVantageGte_brake_g{1.665, 1.708, 1.806, 1.854,
                                                            1.903, 1.957, 2.017, 2.1};
constexpr std::array<double, 8> kGgvAstonVantageGte_accel_g{0.756, 0.638, 0.457, 0.412,
                                                            0.283, 0.173, 0.051, -0.033};
constexpr GgvTable kGgvAstonVantageGte{kGgvAstonVantageGte_speeds_ms,
                                       kGgvAstonVantageGte_lat_g,
                                       kGgvAstonVantageGte_brake_g,
                                       kGgvAstonVantageGte_accel_g,
                                       1.0,
                                       240.0 / 15.5,
                                       2.72};

constexpr std::array<double, 8> kGgvPorsche911Rsr_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvPorsche911Rsr_lat_g{1.519, 1.593, 1.67,  1.793,
                                                        1.949, 2.142, 2.351, 2.404};
constexpr std::array<double, 8> kGgvPorsche911Rsr_brake_g{1.087, 1.756, 1.799, 1.877,
                                                          1.92,  1.967, 2.021, 2.095};
constexpr std::array<double, 8> kGgvPorsche911Rsr_accel_g{0.877, 0.629, 0.498, 0.356,
                                                          0.236, 0.134, 0.051, -0.417};
constexpr GgvTable kGgvPorsche911Rsr{kGgvPorsche911Rsr_speeds_ms,
                                     kGgvPorsche911Rsr_lat_g,
                                     kGgvPorsche911Rsr_brake_g,
                                     kGgvPorsche911Rsr_accel_g,
                                     1.0,
                                     240.0 / 11.5,
                                     2.523};

constexpr std::array<double, 8> kGgvFerrari488Gte_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvFerrari488Gte_lat_g{1.399, 1.467, 1.53,  1.618,
                                                        1.755, 1.917, 2.089, 2.175};
constexpr std::array<double, 8> kGgvFerrari488Gte_brake_g{1.078, 1.448, 1.749, 1.792,
                                                          1.837, 1.896, 1.97,  2.062};
constexpr std::array<double, 8> kGgvFerrari488Gte_accel_g{1.052, 0.755, 0.625, 0.458,
                                                          0.318, 0.195, 0.077, -0.427};
constexpr GgvTable kGgvFerrari488Gte{kGgvFerrari488Gte_speeds_ms,
                                     kGgvFerrari488Gte_lat_g,
                                     kGgvFerrari488Gte_brake_g,
                                     kGgvFerrari488Gte_accel_g,
                                     1.0,
                                     240.0 / 11.9,
                                     2.7};

constexpr std::array<double, 8> kGgvNissanGtrGt1_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvNissanGtrGt1_lat_g{1.373, 1.415, 1.453, 1.507,
                                                       1.585, 1.669, 1.794, 1.871};
constexpr std::array<double, 8> kGgvNissanGtrGt1_brake_g{1.115, 1.327, 1.396, 1.634,
                                                         1.735, 1.771, 1.817, 1.868};
constexpr std::array<double, 8> kGgvNissanGtrGt1_accel_g{1.003, 0.875, 0.661,  0.505,
                                                         0.403, 0.307, -0.167, -0.25};
constexpr GgvTable kGgvNissanGtrGt1{kGgvNissanGtrGt1_speeds_ms,
                                    kGgvNissanGtrGt1_lat_g,
                                    kGgvNissanGtrGt1_brake_g,
                                    kGgvNissanGtrGt1_accel_g,
                                    1.0,
                                    320.0 / 22.5,
                                    2.59};

constexpr std::array<double, 8> kGgvLc26_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvLc26_lat_g{1.799, 2.11, 2.456, 2.931, 3.482, 4.069, 4.676, 5.118};
constexpr std::array<double, 8> kGgvLc26_brake_g{2.027, 2.201, 2.482, 2.941, 3.318, 3.755, 4.252, 4.645};
constexpr std::array<double, 8> kGgvLc26_accel_g{0.875, 1.107, 1.365, 1.211, 0.92, 0.647, 0.375, 0.109};
constexpr GgvTable kGgvLc26{
    kGgvLc26_speeds_ms, kGgvLc26_lat_g, kGgvLc26_brake_g, kGgvLc26_accel_g, 0.15, 270.0 / 14.0, 3.4};

constexpr std::array<double, 8> kGgvLc25_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvLc25_lat_g{1.83, 2.18, 2.58, 3.11, 3.74, 4.42, 5.13, 5.64};
constexpr std::array<double, 8> kGgvLc25_brake_g{2.08, 2.28, 2.6, 3.05, 3.61, 4.1, 4.6, 5.08};
constexpr std::array<double, 8> kGgvLc25_accel_g{1.29, 1.39, 1.43, 1.22, 0.92, 0.65, 0.4, 0.14};
constexpr GgvTable kGgvLc25{kGgvLc25_speeds_ms, kGgvLc25_lat_g, kGgvLc25_brake_g, kGgvLc25_accel_g, 0.2,
                            270.0 / 14.0,       3.5684};

constexpr std::array<double, 9> kGgvLiana_speeds_ms{10.0, 15.0, 20.0, 25.0, 30.0, 35.0, 40.0, 45.0, 50.0};
constexpr std::array<double, 9> kGgvLiana_lat_g{0.84, 0.84, 0.83, 0.83, 0.83, 0.83, 0.82, 0.82, 0.82};
constexpr std::array<double, 9> kGgvLiana_brake_g{0.79, 0.85, 0.87, 0.88, 0.87, 0.92, 0.92, 0.94, 0.96};
constexpr std::array<double, 9> kGgvLiana_accel_g{0.37, 0.28, 0.24, 0.18, 0.15, 0.12, 0.08, 0.05, 0.02};
constexpr GgvTable kGgvLiana{
    kGgvLiana_speeds_ms, kGgvLiana_lat_g, kGgvLiana_brake_g, kGgvLiana_accel_g, 1.0, 36.0, 2.46};

constexpr std::array<double, 8> kGgvMtr496r_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvMtr496r_lat_g{1.53, 1.62, 1.74, 1.9, 2.09, 2.29, 2.54, 2.78};
constexpr std::array<double, 8> kGgvMtr496r_brake_g{1.68, 1.88, 2.02, 2.23, 2.52, 2.88, 3.29, 3.63};
constexpr std::array<double, 8> kGgvMtr496r_accel_g{1.01, 0.98, 0.81, 0.64, 0.46, 0.29, 0.14, 0.0};
constexpr GgvTable kGgvMtr496r{kGgvMtr496r_speeds_ms,
                               kGgvMtr496r_lat_g,
                               kGgvMtr496r_brake_g,
                               kGgvMtr496r_accel_g,
                               1.0,
                               240.0 / 14.0,
                               2.8};

constexpr std::array<double, 8> kGgvZondaC12r_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvZondaC12r_lat_g{1.53, 1.603, 1.695, 1.812, 1.951, 2.104, 2.31, 2.504};
constexpr std::array<double, 8> kGgvZondaC12r_brake_g{1.43, 1.566, 1.77, 2.047, 2.336, 2.557, 2.627, 2.691};
constexpr std::array<double, 8> kGgvZondaC12r_accel_g{1.083, 0.934, 0.728, 0.544, 0.438, 0.281, 0.127, 0.05};
constexpr GgvTable kGgvZondaC12r{kGgvZondaC12r_speeds_ms,
                                 kGgvZondaC12r_lat_g,
                                 kGgvZondaC12r_brake_g,
                                 kGgvZondaC12r_accel_g,
                                 1.0,
                                 270.0 / 15.0,
                                 2.8};

constexpr std::array<double, 8> kGgvLigierJsp4_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvLigierJsp4_lat_g{1.328, 1.384, 1.44, 1.551, 1.694, 1.936, 2.03, 2.092};
constexpr std::array<double, 8> kGgvLigierJsp4_brake_g{1.64, 1.728, 1.828, 1.891, 1.958, 2.021, 2.121, 2.228};
constexpr std::array<double, 8> kGgvLigierJsp4_accel_g{0.914, 0.604, 0.433,  0.275,
                                                       0.148, 0.064, -0.412, -0.521};
constexpr GgvTable kGgvLigierJsp4{kGgvLigierJsp4_speeds_ms,
                                  kGgvLigierJsp4_lat_g,
                                  kGgvLigierJsp4_brake_g,
                                  kGgvLigierJsp4_accel_g,
                                  1.0,
                                  180.0 / 15.0,
                                  2.86};

constexpr std::array<double, 8> kGgvAudiR8Hit_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvAudiR8Hit_lat_g{1.303, 1.603, 1.811, 2.038, 2.289, 2.573, 2.864, 3.079};
constexpr std::array<double, 8> kGgvAudiR8Hit_brake_g{1.639, 1.86, 2.071, 2.374, 2.57, 2.706, 2.821, 2.907};
constexpr std::array<double, 8> kGgvAudiR8Hit_accel_g{1.105, 1.171, 0.936, 0.851, 0.637, 0.49, 0.311, 0.056};
constexpr GgvTable kGgvAudiR8Hit{kGgvAudiR8Hit_speeds_ms,
                                 kGgvAudiR8Hit_lat_g,
                                 kGgvAudiR8Hit_brake_g,
                                 kGgvAudiR8Hit_accel_g,
                                 1.0,
                                 180.0 / 18.0,
                                 2.65};

constexpr std::array<double, 8> kGgvOreca07_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvOreca07_lat_g{1.411, 1.715, 1.829, 1.974, 2.153, 2.35, 2.558, 2.76};
constexpr std::array<double, 8> kGgvOreca07_brake_g{1.265, 1.588, 1.79, 2.132, 2.246, 2.296, 2.354, 2.416};
constexpr std::array<double, 8> kGgvOreca07_accel_g{0.903, 0.904, 0.661, 0.599, 0.397, 0.245, 0.187, 0.064};
constexpr GgvTable kGgvOreca07{kGgvOreca07_speeds_ms,
                               kGgvOreca07_lat_g,
                               kGgvOreca07_brake_g,
                               kGgvOreca07_accel_g,
                               1.0,
                               180.0 / 15.0,
                               3.005};

constexpr std::array<double, 8> kGgvVanwall680_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvVanwall680_lat_g{1.577, 1.708, 1.833, 1.986, 2.176, 2.385, 2.524, 2.585};
constexpr std::array<double, 8> kGgvVanwall680_brake_g{1.227, 1.59, 1.723, 2.065, 2.198, 2.248, 2.309, 2.378};
constexpr std::array<double, 8> kGgvVanwall680_accel_g{0.998, 1.058, 0.752, 0.598, 0.481, 0.344, 0.228, 0.1};
constexpr GgvTable kGgvVanwall680{kGgvVanwall680_speeds_ms,
                                  kGgvVanwall680_lat_g,
                                  kGgvVanwall680_brake_g,
                                  kGgvVanwall680_accel_g,
                                  1.0,
                                  180.0 / 13.0,
                                  2.922};

constexpr std::array<double, 8> kGgvLcLmdh_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvLcLmdh_lat_g{1.66, 1.87, 2.04, 2.27, 2.56, 2.91, 3.3, 3.65};
constexpr std::array<double, 8> kGgvLcLmdh_brake_g{1.73, 1.83, 2.02, 2.25, 2.55, 2.86, 3.11, 3.36};
constexpr std::array<double, 8> kGgvLcLmdh_accel_g{0.76, 0.97, 0.82, 0.66, 0.49, 0.35, 0.2, 0.05};
constexpr GgvTable kGgvLcLmdh{kGgvLcLmdh_speeds_ms,
                              kGgvLcLmdh_lat_g,
                              kGgvLcLmdh_brake_g,
                              kGgvLcLmdh_accel_g,
                              1.0,
                              194.25 / 10.5,
                              3.148};

constexpr std::array<double, 8> kGgvNissanR33Jgtc_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvNissanR33Jgtc_lat_g{1.37, 1.46, 1.6, 1.77, 1.94, 2.14, 2.33, 2.49};
constexpr std::array<double, 8> kGgvNissanR33Jgtc_brake_g{1.27, 1.48, 1.53, 1.58, 1.62, 1.68, 1.74, 1.81};
constexpr std::array<double, 8> kGgvNissanR33Jgtc_accel_g{0.78, 0.69, 0.43, 0.34, 0.24, 0.13, 0.01, -0.36};
constexpr GgvTable kGgvNissanR33Jgtc{kGgvNissanR33Jgtc_speeds_ms,
                                     kGgvNissanR33Jgtc_lat_g,
                                     kGgvNissanR33Jgtc_brake_g,
                                     kGgvNissanR33Jgtc_accel_g,
                                     1.0,
                                     250.0 / 15.0,
                                     2.72};

constexpr std::array<double, 8> kGgvNissanR32Jtcc_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvNissanR32Jtcc_lat_g{1.14, 1.17, 1.18, 1.18, 1.17, 1.15, 1.15, 1.14};
constexpr std::array<double, 8> kGgvNissanR32Jtcc_brake_g{1.2, 1.22, 1.3, 1.37, 1.41, 1.48, 1.51, 1.59};
constexpr std::array<double, 8> kGgvNissanR32Jtcc_accel_g{0.79, 0.57, 0.52, 0.37, 0.24, 0.17, 0.05, -0.02};
constexpr GgvTable kGgvNissanR32Jtcc{kGgvNissanR32Jtcc_speeds_ms,
                                     kGgvNissanR32Jtcc_lat_g,
                                     kGgvNissanR32Jtcc_brake_g,
                                     kGgvNissanR32Jtcc_accel_g,
                                     1.0,
                                     360.0 / 12.4,
                                     2.62};

constexpr std::array<double, 8> kGgvBmwM1Procar_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvBmwM1Procar_lat_g{1.08, 1.09, 1.15, 1.18, 1.2, 1.21, 1.23, 1.24};
constexpr std::array<double, 8> kGgvBmwM1Procar_brake_g{1.35, 1.47, 1.5, 1.54, 1.59, 1.65, 1.72, 1.79};
constexpr std::array<double, 8> kGgvBmwM1Procar_accel_g{0.87, 0.64, 0.46, 0.42, 0.28, 0.21, 0.14, -0.28};
constexpr GgvTable kGgvBmwM1Procar{kGgvBmwM1Procar_speeds_ms,
                                   kGgvBmwM1Procar_lat_g,
                                   kGgvBmwM1Procar_brake_g,
                                   kGgvBmwM1Procar_accel_g,
                                   1.0,
                                   360.0 / 16.0,
                                   2.53};

constexpr std::array<double, 8> kGgvVwSciroccoGtx_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvVwSciroccoGtx_lat_g{0.91, 0.93, 0.93, 0.93, 0.94, 0.93, 0.92, 0.92};
constexpr std::array<double, 8> kGgvVwSciroccoGtx_brake_g{1.13, 1.16, 1.19, 1.2, 1.26, 1.29, 1.32, 1.36};
constexpr std::array<double, 8> kGgvVwSciroccoGtx_accel_g{0.41, 0.29, 0.21, 0.11, 0.05, -0.28, -0.31, -0.34};
constexpr GgvTable kGgvVwSciroccoGtx{kGgvVwSciroccoGtx_speeds_ms,
                                     kGgvVwSciroccoGtx_lat_g,
                                     kGgvVwSciroccoGtx_brake_g,
                                     kGgvVwSciroccoGtx_accel_g,
                                     1.0,
                                     450.0 / 14.0,
                                     2.41};

constexpr std::array<double, 8> kGgvChaparral2d_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvChaparral2d_lat_g{0.9, 0.93, 0.94, 0.92, 0.9, 0.86, 0.82, 0.79};
constexpr std::array<double, 8> kGgvChaparral2d_brake_g{1.17, 1.17, 1.18, 1.2, 1.22, 1.25, 1.29, 1.33};
constexpr std::array<double, 8> kGgvChaparral2d_accel_g{0.59, 0.6, 0.57, 0.24, 0.25, 0.2, 0.12, -0.14};
constexpr GgvTable kGgvChaparral2d{kGgvChaparral2d_speeds_ms,
                                   kGgvChaparral2d_lat_g,
                                   kGgvChaparral2d_brake_g,
                                   kGgvChaparral2d_accel_g,
                                   1.0,
                                   360.0 / 14.1,
                                   2.311};

constexpr std::array<double, 8> kGgvChaparral2d67_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvChaparral2d67_lat_g{0.94, 0.98, 0.99, 0.94, 0.94, 0.93, 0.89, 0.87};
constexpr std::array<double, 8> kGgvChaparral2d67_brake_g{1.16, 1.16, 1.18, 1.2, 1.22, 1.25, 1.29, 1.33};
constexpr std::array<double, 8> kGgvChaparral2d67_accel_g{0.65, 0.68, 0.62, 0.36, 0.35, 0.16, 0.15, 0.07};
constexpr GgvTable kGgvChaparral2d67{kGgvChaparral2d67_speeds_ms,
                                     kGgvChaparral2d67_lat_g,
                                     kGgvChaparral2d67_brake_g,
                                     kGgvChaparral2d67_accel_g,
                                     1.0,
                                     360.0 / 14.1,
                                     2.311};

constexpr std::array<double, 8> kGgvPorsche934Rsr_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvPorsche934Rsr_lat_g{0.99, 1.0, 1.01, 1.01, 1.0, 0.99, 0.99, 1.0};
constexpr std::array<double, 8> kGgvPorsche934Rsr_brake_g{1.1, 1.09, 1.11, 1.13, 1.16, 1.21, 1.26, 1.32};
constexpr std::array<double, 8> kGgvPorsche934Rsr_accel_g{0.47, 0.45, 0.44, 0.36, 0.28, 0.17, 0.13, -0.02};
constexpr GgvTable kGgvPorsche934Rsr{kGgvPorsche934Rsr_speeds_ms,
                                     kGgvPorsche934Rsr_lat_g,
                                     kGgvPorsche934Rsr_brake_g,
                                     kGgvPorsche934Rsr_accel_g,
                                     1.0,
                                     540.0 / 16.9,
                                     2.296};

constexpr std::array<double, 8> kGgvCopaMontana_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvCopaMontana_lat_g{1.08, 1.1, 1.17, 1.24, 1.32, 1.4, 1.47, 1.77};
constexpr std::array<double, 8> kGgvCopaMontana_brake_g{0.99, 1.09, 1.15, 1.19, 1.24, 1.28, 1.34, 1.43};
constexpr std::array<double, 8> kGgvCopaMontana_accel_g{0.68, 0.49, 0.33, 0.21, 0.13, 0.02, -0.34, -0.41};
constexpr GgvTable kGgvCopaMontana{kGgvCopaMontana_speeds_ms,
                                   kGgvCopaMontana_lat_g,
                                   kGgvCopaMontana_brake_g,
                                   kGgvCopaMontana_accel_g,
                                   1.0,
                                   230.0 / 14.4,
                                   2.669};

constexpr std::array<double, 8> kGgvF12007_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgvF12007_lat_g{1.72, 1.91, 2.1, 2.34, 2.61, 2.9, 3.2, 3.51};
constexpr std::array<double, 8> kGgvF12007_brake_g{2.0, 2.13, 2.4, 2.76, 3.21, 3.72, 4.08, 4.27};
constexpr std::array<double, 8> kGgvF12007_accel_g{1.2, 1.28, 1.26, 1.02, 0.74, 0.49, 0.24, -0.01};
constexpr GgvTable kGgvF12007{
    kGgvF12007_speeds_ms, kGgvF12007_lat_g, kGgvF12007_brake_g, kGgvF12007_accel_g, 1.0, 225.0 / 12.0, 3.131};

constexpr std::array<double, 8> kGgvKa100_speeds_ms{5.0, 8.0, 11.0, 14.0, 17.0, 20.0, 23.0, 26.0};
constexpr std::array<double, 8> kGgvKa100_lat_g{1.14, 1.56, 1.61, 1.58, 1.58, 1.58, 1.57, 1.56};
constexpr std::array<double, 8> kGgvKa100_brake_g{0.78, 0.78, 0.75, 0.77, 0.79, 0.81, 0.84, 0.87};
constexpr std::array<double, 8> kGgvKa100_accel_g{0.26, 0.24, 0.28, 0.32, 0.29, 0.22, 0.16, 0.11};
constexpr GgvTable kGgvKa100{
    kGgvKa100_speeds_ms, kGgvKa100_lat_g, kGgvKa100_brake_g, kGgvKa100_accel_g, 1.0, 70.0 / 2.41, 1.05};

constexpr std::array<double, 9> kGgvCat04_speeds_ms{6.0, 9.0, 12.0, 15.0, 18.0, 21.0, 24.0, 27.0, 30.0};
constexpr std::array<double, 9> kGgvCat04_lat_g{0.69, 1.16, 1.27, 1.27, 1.29, 1.31, 1.32, 1.33, 1.35};
constexpr std::array<double, 9> kGgvCat04_brake_g{0.72, 0.85, 0.97, 1.42, 1.36, 1.49, 1.56, 1.6, 1.61};
constexpr std::array<double, 9> kGgvCat04_accel_g{0.66, 0.59, 0.64, 0.54, 0.38, 0.62, 0.43, 0.31, -0.01};
constexpr GgvTable kGgvCat04{
    kGgvCat04_speeds_ms, kGgvCat04_lat_g, kGgvCat04_brake_g, kGgvCat04_accel_g, 1.0, 100.0 / 5.04, 1.525};

constexpr std::array<double, 8> kGgv4AmgGt3_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4AmgGt3_lat_g{1.476, 1.565, 1.623, 1.738, 1.866, 2.01, 2.148, 2.224};
constexpr std::array<double, 8> kGgv4AmgGt3_brake_g{1.578, 1.68, 1.746, 1.864, 2.016, 2.081, 2.141, 2.193};
constexpr std::array<double, 8> kGgv4AmgGt3_accel_g{0.81, 0.511, 0.501, 0.36, 0.24, 0.133, 0.031, -0.155};
constexpr GgvTable kGgv4AmgGt3{kGgv4AmgGt3_speeds_ms,
                               kGgv4AmgGt3_lat_g,
                               kGgv4AmgGt3_brake_g,
                               kGgv4AmgGt3_accel_g,
                               1.0,
                               320.0 / 12.6,
                               2.65};

constexpr std::array<double, 8> kGgv4AstonVantageGte_speeds_ms{15.0, 25.0, 35.0, 45.0,
                                                               55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4AstonVantageGte_lat_g{1.592, 1.687, 1.806, 1.93,
                                                           2.078, 2.264, 2.448, 2.55};
constexpr std::array<double, 8> kGgv4AstonVantageGte_brake_g{1.86,  1.96, 2.03,  2.11,
                                                             2.174, 2.23, 2.281, 2.349};
constexpr std::array<double, 8> kGgv4AstonVantageGte_accel_g{0.716, 0.56,  0.439, 0.382,
                                                             0.264, 0.163, 0.051, -0.024};
constexpr GgvTable kGgv4AstonVantageGte{kGgv4AstonVantageGte_speeds_ms,
                                        kGgv4AstonVantageGte_lat_g,
                                        kGgv4AstonVantageGte_brake_g,
                                        kGgv4AstonVantageGte_accel_g,
                                        1.0,
                                        240.0 / 15.5,
                                        2.72};

constexpr std::array<double, 8> kGgv4AudiR8Hit_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4AudiR8Hit_lat_g{1.289, 1.503, 1.711, 1.926, 2.166, 2.437, 2.692, 2.907};
constexpr std::array<double, 8> kGgv4AudiR8Hit_brake_g{1.621, 1.768, 1.943, 2.168,
                                                       2.464, 2.585, 2.672, 2.765};
constexpr std::array<double, 8> kGgv4AudiR8Hit_accel_g{0.955, 1.0, 0.739, 0.695, 0.53, 0.475, 0.305, 0.064};
constexpr GgvTable kGgv4AudiR8Hit{kGgv4AudiR8Hit_speeds_ms,
                                  kGgv4AudiR8Hit_lat_g,
                                  kGgv4AudiR8Hit_brake_g,
                                  kGgv4AudiR8Hit_accel_g,
                                  1.0,
                                  180.0 / 18.0,
                                  2.65};

constexpr std::array<double, 8> kGgv4BmwM1Procar_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4BmwM1Procar_lat_g{1.078, 1.109, 1.163, 1.188,
                                                       1.211, 1.231, 1.252, 1.264};
constexpr std::array<double, 8> kGgv4BmwM1Procar_brake_g{1.285, 1.4,   1.411, 1.451,
                                                         1.497, 1.556, 1.623, 1.681};
constexpr std::array<double, 8> kGgv4BmwM1Procar_accel_g{0.874, 0.654, 0.466, 0.422,
                                                         0.286, 0.048, 0.149, -0.058};
constexpr GgvTable kGgv4BmwM1Procar{kGgv4BmwM1Procar_speeds_ms,
                                    kGgv4BmwM1Procar_lat_g,
                                    kGgv4BmwM1Procar_brake_g,
                                    kGgv4BmwM1Procar_accel_g,
                                    1.0,
                                    360.0 / 16.0,
                                    2.53};

constexpr std::array<double, 8> kGgv4BmwM6Gt3_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4BmwM6Gt3_lat_g{1.52, 1.596, 1.682, 1.775, 1.879, 2.0, 2.109, 2.205};
constexpr std::array<double, 8> kGgv4BmwM6Gt3_brake_g{1.606, 1.739, 1.826, 1.906, 1.959, 2.017, 2.083, 2.166};
constexpr std::array<double, 8> kGgv4BmwM6Gt3_accel_g{0.758, 0.699, 0.521, 0.38, 0.253, 0.136, 0.025, -0.073};
constexpr GgvTable kGgv4BmwM6Gt3{kGgv4BmwM6Gt3_speeds_ms,
                                 kGgv4BmwM6Gt3_lat_g,
                                 kGgv4BmwM6Gt3_brake_g,
                                 kGgv4BmwM6Gt3_accel_g,
                                 1.0,
                                 283.0 / 15.0,
                                 2.9};

constexpr std::array<double, 9> kGgv4Cat04_speeds_ms{6.0, 9.0, 12.0, 15.0, 18.0, 21.0, 24.0, 27.0, 30.0};
constexpr std::array<double, 9> kGgv4Cat04_lat_g{0.694, 1.181, 1.264, 1.283, 1.279,
                                                 1.306, 1.318, 1.324, 1.327};
constexpr std::array<double, 9> kGgv4Cat04_brake_g{0.712, 0.827, 0.929, 1.136, 1.21,
                                                   1.326, 1.408, 1.458, 1.482};
constexpr std::array<double, 9> kGgv4Cat04_accel_g{0.646, 0.577, 0.512, 0.51, 0.521,
                                                   0.359, 0.237, 0.19,  0.233};
constexpr GgvTable kGgv4Cat04{
    kGgv4Cat04_speeds_ms, kGgv4Cat04_lat_g, kGgv4Cat04_brake_g, kGgv4Cat04_accel_g, 1.0, 100.0 / 5.04, 1.525};

constexpr std::array<double, 8> kGgv4Chaparral2d_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Chaparral2d_lat_g{0.904, 0.944, 0.946, 0.935, 0.92, 0.895, 0.868, 0.852};
constexpr std::array<double, 8> kGgv4Chaparral2d_brake_g{1.091, 1.095, 1.11,  1.131,
                                                         1.16,  1.188, 1.223, 1.262};
constexpr std::array<double, 8> kGgv4Chaparral2d_accel_g{0.486, 0.545, 0.541, 0.201,
                                                         0.285, 0.231, 0.147, -0.048};
constexpr GgvTable kGgv4Chaparral2d{kGgv4Chaparral2d_speeds_ms,
                                    kGgv4Chaparral2d_lat_g,
                                    kGgv4Chaparral2d_brake_g,
                                    kGgv4Chaparral2d_accel_g,
                                    1.0,
                                    360.0 / 14.1,
                                    2.311};

constexpr std::array<double, 8> kGgv4Chaparral2d67_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Chaparral2d67_lat_g{0.898, 0.925, 0.938, 0.939,
                                                         0.924, 0.899, 0.862, 0.838};
constexpr std::array<double, 8> kGgv4Chaparral2d67_brake_g{1.017, 1.049, 1.08,  1.109,
                                                           1.135, 1.166, 1.198, 1.241};
constexpr std::array<double, 8> kGgv4Chaparral2d67_accel_g{0.544, 0.618, 0.586, 0.286,
                                                           0.338, 0.092, 0.139, 0.068};
constexpr GgvTable kGgv4Chaparral2d67{kGgv4Chaparral2d67_speeds_ms,
                                      kGgv4Chaparral2d67_lat_g,
                                      kGgv4Chaparral2d67_brake_g,
                                      kGgv4Chaparral2d67_accel_g,
                                      1.0,
                                      360.0 / 14.1,
                                      2.311};

constexpr std::array<double, 8> kGgv4CopaMontana_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4CopaMontana_lat_g{1.084, 1.116, 1.173, 1.243, 1.329, 1.423, 1.5, 1.616};
constexpr std::array<double, 8> kGgv4CopaMontana_brake_g{1.289, 1.348, 1.41,  1.493,
                                                         1.591, 1.711, 1.836, 1.976};
constexpr std::array<double, 8> kGgv4CopaMontana_accel_g{0.639, 0.453, 0.304,  0.174,
                                                         0.126, 0.023, -0.277, -0.378};
constexpr GgvTable kGgv4CopaMontana{kGgv4CopaMontana_speeds_ms,
                                    kGgv4CopaMontana_lat_g,
                                    kGgv4CopaMontana_brake_g,
                                    kGgv4CopaMontana_accel_g,
                                    1.0,
                                    230.0 / 14.4,
                                    2.669};

constexpr std::array<double, 8> kGgv4Euronascar_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Euronascar_lat_g{1.149, 1.174, 1.211, 1.23, 1.258, 1.276, 1.322, 1.348};
constexpr std::array<double, 8> kGgv4Euronascar_brake_g{1.247, 1.334, 1.362, 1.385,
                                                        1.424, 1.469, 1.51,  1.568};
constexpr std::array<double, 8> kGgv4Euronascar_accel_g{0.704, 0.37,  0.429,  0.309,
                                                        0.211, 0.136, -0.249, -0.305};
constexpr GgvTable kGgv4Euronascar{kGgv4Euronascar_speeds_ms,
                                   kGgv4Euronascar_lat_g,
                                   kGgv4Euronascar_brake_g,
                                   kGgv4Euronascar_accel_g,
                                   1.0,
                                   270.0 / 14.0,
                                   2.75};

constexpr std::array<double, 8> kGgv4F12007_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4F12007_lat_g{1.759, 2.041, 2.368, 2.763, 3.211, 3.691, 4.218, 4.411};
constexpr std::array<double, 8> kGgv4F12007_brake_g{1.687, 2.135, 2.545, 2.994, 3.611, 4.262, 4.59, 4.886};
constexpr std::array<double, 8> kGgv4F12007_accel_g{1.149, 1.135, 1.369, 1.083, 0.774, 0.481, 0.124, -0.061};
constexpr GgvTable kGgv4F12007{kGgv4F12007_speeds_ms,
                               kGgv4F12007_lat_g,
                               kGgv4F12007_brake_g,
                               kGgv4F12007_accel_g,
                               1.0,
                               225.0 / 12.0,
                               3.131};

constexpr std::array<double, 8> kGgv4F12026Car_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4F12026Car_lat_g{1.808, 2.079, 2.387, 2.805, 3.32, 3.915, 4.59, 5.161};
constexpr std::array<double, 8> kGgv4F12026Car_brake_g{1.926, 2.22, 2.554, 2.856, 3.357, 3.714, 3.846, 3.96};
constexpr std::array<double, 8> kGgv4F12026Car_accel_g{0.9, 1.247, 1.129, 0.87, 0.676, 0.461, 0.264, -0.016};
constexpr GgvTable kGgv4F12026Car{kGgv4F12026Car_speeds_ms,
                                  kGgv4F12026Car_lat_g,
                                  kGgv4F12026Car_brake_g,
                                  kGgv4F12026Car_accel_g,
                                  1.0,
                                  250.0 / 12.6,
                                  3.382};

constexpr std::array<double, 8> kGgv4Ferrari488Gte_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Ferrari488Gte_lat_g{1.557, 1.649, 1.738, 1.856,
                                                         2.007, 2.193, 2.365, 2.469};
constexpr std::array<double, 8> kGgv4Ferrari488Gte_brake_g{1.806, 1.977, 2.102, 2.205,
                                                           2.258, 2.315, 2.376, 2.436};
constexpr std::array<double, 8> kGgv4Ferrari488Gte_accel_g{0.906, 0.635, 0.544, 0.395,
                                                           0.27,  0.159, 0.052, -0.067};
constexpr GgvTable kGgv4Ferrari488Gte{kGgv4Ferrari488Gte_speeds_ms,
                                      kGgv4Ferrari488Gte_lat_g,
                                      kGgv4Ferrari488Gte_brake_g,
                                      kGgv4Ferrari488Gte_accel_g,
                                      1.0,
                                      240.0 / 11.9,
                                      2.7};

constexpr std::array<double, 8> kGgv4Fr352014_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Fr352014_lat_g{1.516, 1.734, 2.016, 2.342, 2.696, 3.097, 3.535, 3.593};
constexpr std::array<double, 8> kGgv4Fr352014_brake_g{1.459, 1.696, 1.933, 2.231, 2.615, 2.998, 3.398, 3.659};
constexpr std::array<double, 8> kGgv4Fr352014_accel_g{0.72, 0.66, 0.708, 0.632, 0.504, 0.294, 0.099, -0.021};
constexpr GgvTable kGgv4Fr352014{kGgv4Fr352014_speeds_ms,
                                 kGgv4Fr352014_lat_g,
                                 kGgv4Fr352014_brake_g,
                                 kGgv4Fr352014_accel_g,
                                 1.0,
                                 270.0 / 14.3,
                                 3.125};

constexpr std::array<double, 8> kGgv4Ka100_speeds_ms{5.0, 8.0, 11.0, 14.0, 17.0, 20.0, 23.0, 26.0};
constexpr std::array<double, 8> kGgv4Ka100_lat_g{1.052, 1.587, 1.619, 1.605, 1.596, 1.585, 1.584, 1.562};
constexpr std::array<double, 8> kGgv4Ka100_brake_g{0.734, 0.731, 0.739, 0.753, 0.77, 0.79, 0.807, 0.829};
constexpr std::array<double, 8> kGgv4Ka100_accel_g{0.265, 0.258, 0.296, 0.335, 0.323, 0.246, 0.188, 0.133};
constexpr GgvTable kGgv4Ka100{
    kGgv4Ka100_speeds_ms, kGgv4Ka100_lat_g, kGgv4Ka100_brake_g, kGgv4Ka100_accel_g, 1.0, 70.0 / 2.41, 1.05};

constexpr std::array<double, 8> kGgv4LamborghiniDiabloSe30Jota_speeds_ms{15.0, 25.0, 35.0, 45.0,
                                                                         55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4LamborghiniDiabloSe30Jota_lat_g{0.847, 0.854, 0.855, 0.901,
                                                                     0.924, 0.98,  1.025, 1.028};
constexpr std::array<double, 8> kGgv4LamborghiniDiabloSe30Jota_brake_g{1.106, 1.12,  1.138, 1.154,
                                                                       1.187, 1.194, 1.236, 1.247};
constexpr std::array<double, 8> kGgv4LamborghiniDiabloSe30Jota_accel_g{0.743, 0.614, 0.507, 0.364,
                                                                       0.307, 0.214, 0.165, 0.074};
constexpr GgvTable kGgv4LamborghiniDiabloSe30Jota{kGgv4LamborghiniDiabloSe30Jota_speeds_ms,
                                                  kGgv4LamborghiniDiabloSe30Jota_lat_g,
                                                  kGgv4LamborghiniDiabloSe30Jota_brake_g,
                                                  kGgv4LamborghiniDiabloSe30Jota_accel_g,
                                                  1.0,
                                                  576.0 / 23.49,
                                                  2.695};

constexpr std::array<double, 8> kGgv4LcGt3_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4LcGt3_lat_g{1.477, 1.566, 1.631, 1.745, 1.874, 2.021, 2.161, 2.238};
constexpr std::array<double, 8> kGgv4LcGt3_brake_g{1.597, 1.685, 1.751, 1.868, 2.021, 2.084, 2.143, 2.196};
constexpr std::array<double, 8> kGgv4LcGt3_accel_g{0.829, 0.52, 0.502, 0.36, 0.241, 0.133, 0.03, -0.147};
constexpr GgvTable kGgv4LcGt3{
    kGgv4LcGt3_speeds_ms, kGgv4LcGt3_lat_g, kGgv4LcGt3_brake_g, kGgv4LcGt3_accel_g, 1.0, 320.0 / 12.6, 2.7};

constexpr std::array<double, 8> kGgv4LcLmdh_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4LcLmdh_lat_g{1.579, 1.765, 1.926, 2.114, 2.362, 2.681, 3.058, 3.49};
constexpr std::array<double, 8> kGgv4LcLmdh_brake_g{1.569, 1.776, 1.946, 2.161, 2.437, 2.736, 3.01, 3.28};
constexpr std::array<double, 8> kGgv4LcLmdh_accel_g{0.773, 0.827, 0.788, 0.601, 0.445, 0.371, 0.231, 0.096};
constexpr GgvTable kGgv4LcLmdh{kGgv4LcLmdh_speeds_ms,
                               kGgv4LcLmdh_lat_g,
                               kGgv4LcLmdh_brake_g,
                               kGgv4LcLmdh_accel_g,
                               1.0,
                               194.25 / 10.5,
                               3.148};

constexpr std::array<double, 8> kGgv4Lc25_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Lc25_lat_g{1.847, 2.21, 2.621, 3.119, 3.717, 4.386, 5.044, 5.574};
constexpr std::array<double, 8> kGgv4Lc25_brake_g{1.802, 2.146, 2.577, 2.895, 3.587, 4.177, 4.669, 5.117};
constexpr std::array<double, 8> kGgv4Lc25_accel_g{1.287, 1.427, 1.442, 1.204, 0.912, 0.647, 0.395, 0.143};
constexpr GgvTable kGgv4Lc25{kGgv4Lc25_speeds_ms, kGgv4Lc25_lat_g, kGgv4Lc25_brake_g, kGgv4Lc25_accel_g, 0.2,
                             270.0 / 14.0,        3.5684};

constexpr std::array<double, 8> kGgv4Lc26_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Lc26_lat_g{1.765, 2.068, 2.422, 2.893, 3.434, 4.001, 4.585, 4.983};
constexpr std::array<double, 8> kGgv4Lc26_brake_g{1.735, 2.054, 2.435, 2.852, 3.275, 3.818, 4.34, 4.682};
constexpr std::array<double, 8> kGgv4Lc26_accel_g{0.74, 0.935, 1.267, 1.145, 0.901, 0.639, 0.382, 0.076};
constexpr GgvTable kGgv4Lc26{
    kGgv4Lc26_speeds_ms, kGgv4Lc26_lat_g, kGgv4Lc26_brake_g, kGgv4Lc26_accel_g, 0.15, 270.0 / 14.0, 3.4};

constexpr std::array<double, 9> kGgv4LegendsCar_speeds_ms{10.0, 15.0, 20.0, 25.0, 30.0,
                                                          35.0, 40.0, 45.0, 50.0};
constexpr std::array<double, 9> kGgv4LegendsCar_lat_g{0.903, 1.003, 1.044, 1.06, 1.074,
                                                      1.085, 1.093, 1.116, 1.14};
constexpr std::array<double, 9> kGgv4LegendsCar_brake_g{1.132, 1.217, 1.261, 1.281, 1.297,
                                                        1.313, 1.332, 1.357, 1.38};
constexpr std::array<double, 9> kGgv4LegendsCar_accel_g{0.612, 0.596, 0.397, 0.404, 0.292,
                                                        0.258, 0.194, 0.129, 0.071};
constexpr GgvTable kGgv4LegendsCar{kGgv4LegendsCar_speeds_ms,
                                   kGgv4LegendsCar_lat_g,
                                   kGgv4LegendsCar_brake_g,
                                   kGgv4LegendsCar_accel_g,
                                   1.0,
                                   315.0 / 7.5,
                                   1.853};

constexpr std::array<double, 9> kGgv4Liana_speeds_ms{10.0, 15.0, 20.0, 25.0, 30.0, 35.0, 40.0, 45.0, 50.0};
constexpr std::array<double, 9> kGgv4Liana_lat_g{0.843, 0.833, 0.843, 0.86, 0.858,
                                                 0.859, 0.853, 0.855, 0.865};
constexpr std::array<double, 9> kGgv4Liana_brake_g{0.822, 0.905, 0.933, 0.947, 0.968,
                                                   0.971, 0.992, 1.006, 1.017};
constexpr std::array<double, 9> kGgv4Liana_accel_g{0.17,  0.239, 0.198, 0.147, 0.118,
                                                   0.076, 0.053, 0.018, -0.008};
constexpr GgvTable kGgv4Liana{
    kGgv4Liana_speeds_ms, kGgv4Liana_lat_g, kGgv4Liana_brake_g, kGgv4Liana_accel_g, 1.0, 36.0, 2.46};

constexpr std::array<double, 8> kGgv4LigierJsp4_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4LigierJsp4_lat_g{1.325, 1.39, 1.455, 1.557, 1.72, 1.896, 1.927, 1.93};
constexpr std::array<double, 8> kGgv4LigierJsp4_brake_g{1.564, 1.724, 1.831, 1.966,
                                                        2.129, 2.35,  2.504, 2.628};
constexpr std::array<double, 8> kGgv4LigierJsp4_accel_g{0.915, 0.619, 0.393,  0.308,
                                                        0.157, 0.082, -0.034, -0.463};
constexpr GgvTable kGgv4LigierJsp4{kGgv4LigierJsp4_speeds_ms,
                                   kGgv4LigierJsp4_lat_g,
                                   kGgv4LigierJsp4_brake_g,
                                   kGgv4LigierJsp4_accel_g,
                                   1.0,
                                   180.0 / 15.0,
                                   2.86};

constexpr std::array<double, 8> kGgv4MclarenMp413_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4MclarenMp413_lat_g{1.548, 1.772, 2.024, 2.308,
                                                        2.68,  3.192, 3.671, 4.294};
constexpr std::array<double, 8> kGgv4MclarenMp413_brake_g{1.395, 1.659, 1.873, 2.159,
                                                          2.582, 3.069, 3.572, 4.089};
constexpr std::array<double, 8> kGgv4MclarenMp413_accel_g{0.88,  0.947, 1.081, 0.855,
                                                          0.646, 0.619, 0.378, 0.134};
constexpr GgvTable kGgv4MclarenMp413{kGgv4MclarenMp413_speeds_ms,
                                     kGgv4MclarenMp413_lat_g,
                                     kGgv4MclarenMp413_brake_g,
                                     kGgv4MclarenMp413_accel_g,
                                     1.0,
                                     200.0 / 13.6,
                                     2.985};

constexpr std::array<double, 8> kGgv4Mtr496r_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Mtr496r_lat_g{1.488, 1.585, 1.691, 1.832, 2.024, 2.247, 2.497, 2.702};
constexpr std::array<double, 8> kGgv4Mtr496r_brake_g{1.627, 1.786, 1.953, 2.183, 2.468, 2.801, 3.159, 3.448};
constexpr std::array<double, 8> kGgv4Mtr496r_accel_g{0.848, 0.896, 0.757, 0.557, 0.386, 0.224, 0.078, -0.033};
constexpr GgvTable kGgv4Mtr496r{kGgv4Mtr496r_speeds_ms,
                                kGgv4Mtr496r_lat_g,
                                kGgv4Mtr496r_brake_g,
                                kGgv4Mtr496r_accel_g,
                                1.0,
                                240.0 / 14.0,
                                2.8};

constexpr std::array<double, 8> kGgv4Mx5Cup_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Mx5Cup_lat_g{1.066, 1.124, 1.125, 1.13, 1.135, 1.14, 1.142, 1.177};
constexpr std::array<double, 8> kGgv4Mx5Cup_brake_g{1.281, 1.339, 1.359, 1.381, 1.415, 1.457, 1.511, 1.568};
constexpr std::array<double, 8> kGgv4Mx5Cup_accel_g{0.356, 0.307,  0.209,  0.098,
                                                    0.041, -0.028, -0.086, -0.342};
constexpr GgvTable kGgv4Mx5Cup{kGgv4Mx5Cup_speeds_ms,
                               kGgv4Mx5Cup_lat_g,
                               kGgv4Mx5Cup_brake_g,
                               kGgv4Mx5Cup_accel_g,
                               1.0,
                               486.0 / 15.5,
                               2.31};

constexpr std::array<double, 8> kGgv4Mx5Gt4_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Mx5Gt4_lat_g{1.245, 1.246, 1.322, 1.35, 1.409, 1.47, 1.535, 1.788};
constexpr std::array<double, 8> kGgv4Mx5Gt4_brake_g{1.357, 1.494, 1.548, 1.609, 1.68, 1.757, 1.805, 1.876};
constexpr std::array<double, 8> kGgv4Mx5Gt4_accel_g{0.457, 0.458, 0.315, 0.251, 0.165, 0.077, -0.065, -0.348};
constexpr GgvTable kGgv4Mx5Gt4{kGgv4Mx5Gt4_speeds_ms,
                               kGgv4Mx5Gt4_lat_g,
                               kGgv4Mx5Gt4_brake_g,
                               kGgv4Mx5Gt4_accel_g,
                               1.0,
                               450.0 / 15.3,
                               2.39};

constexpr std::array<double, 8> kGgv4NissanGtrGt1_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4NissanGtrGt1_lat_g{1.392, 1.434, 1.485, 1.558,
                                                        1.64,  1.727, 1.817, 1.838};
constexpr std::array<double, 8> kGgv4NissanGtrGt1_brake_g{1.487, 1.525, 1.585, 1.657,
                                                          1.693, 1.724, 1.763, 1.8};
constexpr std::array<double, 8> kGgv4NissanGtrGt1_accel_g{0.727, 0.831, 0.64,  0.491,
                                                          0.389, 0.296, 0.006, -0.235};
constexpr GgvTable kGgv4NissanGtrGt1{kGgv4NissanGtrGt1_speeds_ms,
                                     kGgv4NissanGtrGt1_lat_g,
                                     kGgv4NissanGtrGt1_brake_g,
                                     kGgv4NissanGtrGt1_accel_g,
                                     1.0,
                                     320.0 / 22.5,
                                     2.59};

constexpr std::array<double, 8> kGgv4NissanR32Jtcc_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4NissanR32Jtcc_lat_g{1.158, 1.191, 1.195, 1.193,
                                                         1.193, 1.181, 1.173, 1.166};
constexpr std::array<double, 8> kGgv4NissanR32Jtcc_brake_g{1.229, 1.438, 1.479, 1.523,
                                                           1.585, 1.672, 1.756, 1.858};
constexpr std::array<double, 8> kGgv4NissanR32Jtcc_accel_g{0.734, 0.511, 0.394, 0.343,
                                                           0.214, 0.166, 0.043, -0.008};
constexpr GgvTable kGgv4NissanR32Jtcc{kGgv4NissanR32Jtcc_speeds_ms,
                                      kGgv4NissanR32Jtcc_lat_g,
                                      kGgv4NissanR32Jtcc_brake_g,
                                      kGgv4NissanR32Jtcc_accel_g,
                                      1.0,
                                      360.0 / 12.4,
                                      2.62};

constexpr std::array<double, 8> kGgv4NissanR33Jgtc_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4NissanR33Jgtc_lat_g{1.36,  1.455, 1.593, 1.759,
                                                         1.967, 2.197, 2.412, 2.532};
constexpr std::array<double, 8> kGgv4NissanR33Jgtc_brake_g{1.691, 1.818, 1.94, 2.104,
                                                           2.328, 2.574, 2.87, 3.071};
constexpr std::array<double, 8> kGgv4NissanR33Jgtc_accel_g{0.466, 0.664, 0.344, 0.325,
                                                           0.229, 0.13,  0.021, -0.171};
constexpr GgvTable kGgv4NissanR33Jgtc{kGgv4NissanR33Jgtc_speeds_ms,
                                      kGgv4NissanR33Jgtc_lat_g,
                                      kGgv4NissanR33Jgtc_brake_g,
                                      kGgv4NissanR33Jgtc_accel_g,
                                      1.0,
                                      250.0 / 15.0,
                                      2.72};

constexpr std::array<double, 8> kGgv4Oreca07_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Oreca07_lat_g{1.403, 1.808, 2.03, 2.303, 2.643, 3.027, 3.461, 3.759};
constexpr std::array<double, 8> kGgv4Oreca07_brake_g{1.631, 1.851, 2.083, 2.392, 2.741, 3.008, 3.179, 3.263};
constexpr std::array<double, 8> kGgv4Oreca07_accel_g{0.836, 0.829, 0.519, 0.527, 0.375, 0.236, 0.102, -0.026};
constexpr GgvTable kGgv4Oreca07{kGgv4Oreca07_speeds_ms,
                                kGgv4Oreca07_lat_g,
                                kGgv4Oreca07_brake_g,
                                kGgv4Oreca07_accel_g,
                                1.0,
                                180.0 / 15.0,
                                3.005};

constexpr std::array<double, 8> kGgv4Porsche911Rsr_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Porsche911Rsr_lat_g{1.546, 1.638, 1.738, 1.895,
                                                         2.107, 2.353, 2.596, 2.66};
constexpr std::array<double, 8> kGgv4Porsche911Rsr_brake_g{1.766, 1.95,  2.055, 2.116,
                                                           2.16,  2.209, 2.26,  2.313};
constexpr std::array<double, 8> kGgv4Porsche911Rsr_accel_g{0.87, 0.616, 0.419, 0.349,
                                                           0.24, 0.102, 0.056, -0.29};
constexpr GgvTable kGgv4Porsche911Rsr{kGgv4Porsche911Rsr_speeds_ms,
                                      kGgv4Porsche911Rsr_lat_g,
                                      kGgv4Porsche911Rsr_brake_g,
                                      kGgv4Porsche911Rsr_accel_g,
                                      1.0,
                                      240.0 / 11.5,
                                      2.523};

constexpr std::array<double, 8> kGgv4Porsche934Rsr_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Porsche934Rsr_lat_g{0.902, 0.946, 0.939, 0.926,
                                                         0.915, 0.889, 0.888, 0.899};
constexpr std::array<double, 8> kGgv4Porsche934Rsr_brake_g{1.055, 1.069, 1.078, 1.108,
                                                           1.148, 1.192, 1.241, 1.288};
constexpr std::array<double, 8> kGgv4Porsche934Rsr_accel_g{0.37,  0.463, 0.316, 0.289,
                                                           0.228, 0.119, 0.081, -0.055};
constexpr GgvTable kGgv4Porsche934Rsr{kGgv4Porsche934Rsr_speeds_ms,
                                      kGgv4Porsche934Rsr_lat_g,
                                      kGgv4Porsche934Rsr_brake_g,
                                      kGgv4Porsche934Rsr_accel_g,
                                      1.0,
                                      540.0 / 16.9,
                                      2.27};

constexpr std::array<double, 8> kGgv4Vanwall680_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4Vanwall680_lat_g{1.553, 1.673, 1.798, 1.954, 2.134, 2.311, 2.45, 2.522};
constexpr std::array<double, 8> kGgv4Vanwall680_brake_g{1.65,  1.778, 1.897, 2.053,
                                                        2.124, 2.173, 2.228, 2.294};
constexpr std::array<double, 8> kGgv4Vanwall680_accel_g{0.886, 0.924, 0.644, 0.524,
                                                        0.468, 0.297, 0.224, 0.103};
constexpr GgvTable kGgv4Vanwall680{kGgv4Vanwall680_speeds_ms,
                                   kGgv4Vanwall680_lat_g,
                                   kGgv4Vanwall680_brake_g,
                                   kGgv4Vanwall680_accel_g,
                                   1.0,
                                   180.0 / 13.0,
                                   2.922};

constexpr std::array<double, 8> kGgv4VwSciroccoGtx_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4VwSciroccoGtx_lat_g{0.95, 0.949, 0.957, 0.948, 0.968, 0.987, 1.0, 1.004};
constexpr std::array<double, 8> kGgv4VwSciroccoGtx_brake_g{1.097, 1.118, 1.14,  1.143,
                                                           1.177, 1.251, 1.311, 1.393};
constexpr std::array<double, 8> kGgv4VwSciroccoGtx_accel_g{0.177, 0.143,  0.18,   0.107,
                                                           0.036, -0.067, -0.382, -0.436};
constexpr GgvTable kGgv4VwSciroccoGtx{kGgv4VwSciroccoGtx_speeds_ms,
                                      kGgv4VwSciroccoGtx_lat_g,
                                      kGgv4VwSciroccoGtx_brake_g,
                                      kGgv4VwSciroccoGtx_accel_g,
                                      1.0,
                                      450.0 / 14.0,
                                      2.41};

constexpr std::array<double, 8> kGgv4ZondaC12r_speeds_ms{15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0};
constexpr std::array<double, 8> kGgv4ZondaC12r_lat_g{1.494, 1.566, 1.646, 1.722, 1.811, 1.9, 2.058, 2.156};
constexpr std::array<double, 8> kGgv4ZondaC12r_brake_g{1.437, 1.625, 1.702, 1.819,
                                                       1.969, 2.149, 2.354, 2.592};
constexpr std::array<double, 8> kGgv4ZondaC12r_accel_g{0.797, 0.797, 0.579, 0.418,
                                                       0.414, 0.266, 0.119, 0.046};
constexpr GgvTable kGgv4ZondaC12r{kGgv4ZondaC12r_speeds_ms,
                                  kGgv4ZondaC12r_lat_g,
                                  kGgv4ZondaC12r_brake_g,
                                  kGgv4ZondaC12r_accel_g,
                                  1.0,
                                  270.0 / 15.0,
                                  2.8};

} // namespace

const GgvTable* ggvTableV3(std::string_view modelId) {
    if (modelId == "f12026-car")
        return &kGgvF12026Car;
    if (modelId == "amg-gt3")
        return &kGgvAmgGt3;
    if (modelId == "lc-gt3")
        return &kGgvLcGt3;
    if (modelId == "bmw-m6-gt3")
        return &kGgvBmwM6Gt3;
    if (modelId == "mx5-gt4")
        return &kGgvMx5Gt4;
    if (modelId == "aston-vantage-gte")
        return &kGgvAstonVantageGte;
    if (modelId == "porsche-911-rsr")
        return &kGgvPorsche911Rsr;
    if (modelId == "ferrari-488-gte")
        return &kGgvFerrari488Gte;
    if (modelId == "nissan-gtr-gt1")
        return &kGgvNissanGtrGt1;
    if (modelId == "lc26")
        return &kGgvLc26;
    if (modelId == "lc25")
        return &kGgvLc25;
    if (modelId == "liana")
        return &kGgvLiana;
    if (modelId == "mtr-496r")
        return &kGgvMtr496r;
    if (modelId == "zonda-c12r")
        return &kGgvZondaC12r;
    if (modelId == "ligier-jsp4")
        return &kGgvLigierJsp4;
    if (modelId == "audi-r8-hit")
        return &kGgvAudiR8Hit;
    if (modelId == "oreca-07")
        return &kGgvOreca07;
    if (modelId == "vanwall-680")
        return &kGgvVanwall680;
    if (modelId == "lc-lmdh")
        return &kGgvLcLmdh;
    if (modelId == "nissan-r33-jgtc")
        return &kGgvNissanR33Jgtc;
    if (modelId == "nissan-r32-jtcc")
        return &kGgvNissanR32Jtcc;
    if (modelId == "bmw-m1-procar")
        return &kGgvBmwM1Procar;
    if (modelId == "vw-scirocco-gtx")
        return &kGgvVwSciroccoGtx;
    if (modelId == "chaparral-2d")
        return &kGgvChaparral2d;
    if (modelId == "chaparral-2d-67")
        return &kGgvChaparral2d67;
    if (modelId == "porsche-934-rsr")
        return &kGgvPorsche934Rsr;
    if (modelId == "copa-montana")
        return &kGgvCopaMontana;
    if (modelId == "f1-2007")
        return &kGgvF12007;
    if (modelId == "ka100")
        return &kGgvKa100;
    if (modelId == "cat04")
        return &kGgvCat04;
    return nullptr;
}

const GgvTable* ggvTableV4(std::string_view modelId) {
    if (modelId == "amg-gt3")
        return &kGgv4AmgGt3;
    if (modelId == "aston-vantage-gte")
        return &kGgv4AstonVantageGte;
    if (modelId == "audi-r8-hit")
        return &kGgv4AudiR8Hit;
    if (modelId == "bmw-m1-procar")
        return &kGgv4BmwM1Procar;
    if (modelId == "bmw-m6-gt3")
        return &kGgv4BmwM6Gt3;
    if (modelId == "cat04")
        return &kGgv4Cat04;
    if (modelId == "chaparral-2d")
        return &kGgv4Chaparral2d;
    if (modelId == "chaparral-2d-67")
        return &kGgv4Chaparral2d67;
    if (modelId == "copa-montana")
        return &kGgv4CopaMontana;
    if (modelId == "euronascar")
        return &kGgv4Euronascar;
    if (modelId == "f1-2007")
        return &kGgv4F12007;
    if (modelId == "f12026-car")
        return &kGgv4F12026Car;
    if (modelId == "ferrari-488-gte")
        return &kGgv4Ferrari488Gte;
    if (modelId == "fr35-2014")
        return &kGgv4Fr352014;
    if (modelId == "ka100")
        return &kGgv4Ka100;
    if (modelId == "lamborghini-diablo-se30-jota")
        return &kGgv4LamborghiniDiabloSe30Jota;
    if (modelId == "lc-gt3")
        return &kGgv4LcGt3;
    if (modelId == "lc-lmdh")
        return &kGgv4LcLmdh;
    if (modelId == "lc25")
        return &kGgv4Lc25;
    if (modelId == "lc26")
        return &kGgv4Lc26;
    if (modelId == "legends-car")
        return &kGgv4LegendsCar;
    if (modelId == "liana")
        return &kGgv4Liana;
    if (modelId == "ligier-jsp4")
        return &kGgv4LigierJsp4;
    if (modelId == "mclaren-mp4-13")
        return &kGgv4MclarenMp413;
    if (modelId == "mtr-496r")
        return &kGgv4Mtr496r;
    if (modelId == "mx5-cup")
        return &kGgv4Mx5Cup;
    if (modelId == "mx5-gt4")
        return &kGgv4Mx5Gt4;
    if (modelId == "nissan-gtr-gt1")
        return &kGgv4NissanGtrGt1;
    if (modelId == "nissan-r32-jtcc")
        return &kGgv4NissanR32Jtcc;
    if (modelId == "nissan-r33-jgtc")
        return &kGgv4NissanR33Jgtc;
    if (modelId == "oreca-07")
        return &kGgv4Oreca07;
    if (modelId == "porsche-911-rsr")
        return &kGgv4Porsche911Rsr;
    if (modelId == "porsche-934-rsr")
        return &kGgv4Porsche934Rsr;
    if (modelId == "vanwall-680")
        return &kGgv4Vanwall680;
    if (modelId == "vw-scirocco-gtx")
        return &kGgv4VwSciroccoGtx;
    if (modelId == "zonda-c12r")
        return &kGgv4ZondaC12r;
    return nullptr;
}

const GgvTable& ggvTableOrDefault(std::string_view modelId) {
    const GgvTable* t = ggvTableV3(modelId);
    return t != nullptr ? *t : kGgvF12026Car;
}

} // namespace lcd::v4
