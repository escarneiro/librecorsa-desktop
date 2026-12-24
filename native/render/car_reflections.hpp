#pragma once

#include "render/attachment.hpp"
#include "render/camera.hpp"
#include "render/environment_map.hpp"
#include "render/model_view.hpp"

namespace lcd {

/// What the car's paint reflects of the circuit that it drives through: drawn around the car, a side at a
/// time (reflection_pace.hpp)
class CarReflections {
public:
    static constexpr std::uint32_t kSides = ModelView::kSidesAside;

    explicit CarReflections(const Device& device);

    /// What a side looks at. It shows the world as in a mirror, as cube maps are seen from inside.
    /// @param car where the car is
    static Camera camera(std::uint32_t side, const Vec3& car);
    /// How many pixels each is wide and tall
    std::uint32_t size() const { return around_.sharp().size(); }

    /// Around the drawing of a side, which has to cover all of it: vkCmdBeginRendering, vkCmdEndRendering and
    /// what belongs to them. The first time, all six have to be drawn.
    void beginSide(VkCommandBuffer commands, std::uint32_t side);
    void endSide(VkCommandBuffer commands, std::uint32_t side);
    /// Makes reflected() from the sides as they are now
    void blur(VkCommandBuffer commands) { around_.blur(commands); }
    VkDescriptorImageInfo reflected() const { return around_.reflected(); }

private:
    EnvironmentMap around_;
    Attachment depth_;
    bool begun_ = false;
};

} // namespace lcd
