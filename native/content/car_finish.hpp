#pragma once

#include "content/model.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {

// A converted car's materials made ready to draw, as the web does it (ported-car-materials.ts,
// paint-finish.ts, cabin-albedo-floor.ts, and car-surface.ts for what each surface takes). The exports carry
// values from other games that look wrong here: bodies like chrome, metal tyres, cabins blacker than velvet.

/// Once, before anything is added to the model. Not done as in the web: the metallic half of the one official
/// livery that mixes metallic and satin paint in a picture (`redbull_paint`), which is all satin here.
void finishCar(Model& model);

/// How bright a picture is over the places that count: linear, from 0 to 1
struct AlbedoStats {
    double median;
    /// More than nine in ten: the open surfaces, without the creases
    double p90;
    double p99;
};

/// Across and down, of the pictures that a cabin's darkness is measured on
constexpr std::size_t kMeasured = 128;

/// @param rgba 4 bytes for each pixel, as in a PNG
/// @param mask for each pixel, whether it counts; empty to leave out an atlas's black background
/// @returns none if no pixel is left
std::optional<AlbedoStats> albedoStats(std::span<const std::uint8_t> rgba,
                                       std::span<const std::uint8_t> mask);
/// Marks the pixels of a picture `size` across and down that these triangles show
/// @param uvs three for each triangle
void markCovered(std::size_t size, std::span<const std::array<double, 2>> uvs,
                 std::vector<std::uint8_t>& mask);
/// How much brighter a cabin's material has to be to look like real black trim; 1 if it does already
/// @param luminance, brightest of the colour that its picture is multiplied by
double cabinGain(const AlbedoStats& picture, double luminance, double brightest);

} // namespace lcd
