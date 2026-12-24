#pragma once

#include "content/model.hpp"
#include "render/texture_image.hpp"

#include <memory>
#include <vector>

namespace lcd {

/// How a kind of ground looks from nearby (the web's SURFACE_LOOKS in surface-detail.ts)
struct SurfaceLook {
    /// How wide one copy of its map is (m)
    float tile = 1.0F;
    /// How strongly the map's slopes tilt it
    float bumps = 0.0F;
    /// How far its rougher and smoother spots are from the material's own roughness, as a share of it, and
    /// how much darker and lighter
    float roughness = 0.0F;
    float colour = 0.0F;
    /// Seen whole until the first distance and not at all from the second (m)
    float whole = 0.0F;
    float gone = 1.0F;
};
/// @param kind not None
const SurfaceLook& surfaceLook(SurfaceKind kind);

/// The maps of all kinds on the card: the slopes of the ground in red and green, and in blue how much rougher
/// it is than its average (half: as rough)
class SurfaceMaps {
public:
    explicit SurfaceMaps(const Device& device);
    /// For None, one without any detail
    VkDescriptorImageInfo descriptor(SurfaceKind kind) const;

private:
    /// In the order of SurfaceKind
    std::vector<std::unique_ptr<TextureImage>> maps_;
};

} // namespace lcd
