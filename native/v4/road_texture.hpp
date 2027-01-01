#pragma once

#include "v4/car_config.hpp"

#include <array>
#include <optional>
#include <span>
#include <string_view>

/// The road's fine texture under a tyre (lc-sim's `road_texture.rs`, upstream revision 10): six ISO 8608
/// bands, the contact patch's sinc envelope, and Sebring's concrete slabs
namespace lcd::v4 {

struct RoadTextureSlope {
    double dhdx = 0.0;
    double dhdz = 0.0;
};
struct ConcreteSlabZone {
    double cx = 0.0;
    double cz = 0.0;
    double halfX = 0.0;
    double halfZ = 0.0;
    double fadeM = 0.0;
    double roughnessScale = 0.0;
    double gridAngleRad = 0.0;
    double slabLengthM = 0.0;
    double slabWidthM = 0.0;
    double slabAmpM = 0.0;
    double seamAmpM = 0.0;
    double seamSigmaM = 0.0;
};
struct CircuitRoadProfile {
    double baseRoughnessScale = 0.0;
    std::span<const ConcreteSlabZone> slabZones;
};
const CircuitRoadProfile* circuitRoadProfile(std::optional<std::string_view> trackId);
double roadTextureRmsM();
double roadTextureHeightM(double worldX, double worldZ, double patchHalfLengthM, RoadTextureSlope* slope,
                          const CircuitRoadProfile* profile, double seamScale);

} // namespace lcd::v4
