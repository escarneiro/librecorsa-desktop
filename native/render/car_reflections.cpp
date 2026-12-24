#include "render/car_reflections.hpp"

#include "render/depth.hpp"
#include "render/rendering.hpp"

#include <array>

namespace lcd {

namespace {

/// Over the car's place (m): what its body sees around it
constexpr float kHeight = 1.1F;
/// What is farther away is too small to see in a reflection; the sky is there all the same (m)
constexpr float kFarthest = 350.0F;
constexpr float kQuarterTurn = 1.5707963267948966F;

/// Which way each side's picture runs, and what it looks along, as shaders/cube.glsl has them
constexpr std::array<Camera::Axes, CarReflections::kSides> kAxes{{{{0, 0, -1}, {0, 1, 0}, {-1, 0, 0}},
                                                                  {{0, 0, 1}, {0, 1, 0}, {1, 0, 0}},
                                                                  {{1, 0, 0}, {0, 0, -1}, {0, -1, 0}},
                                                                  {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
                                                                  {{1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
                                                                  {{-1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}};

constexpr ImageUse kDepthBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
constexpr ImageUse kDepthDrawing{
    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};

} // namespace

CarReflections::CarReflections(const Device& device)
    : around_(device, EnvironmentMap::MadeBy::Drawing),
      depth_(device, depth::kFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT) {
    depth_.resize({size(), size()});
}

Camera CarReflections::camera(std::uint32_t side, const Vec3& car) {
    Camera out{{car[0], car[1] + kHeight, car[2]}, kAxes.at(side), kQuarterTurn};
    out.farthest = kFarthest;
    return out;
}

void CarReflections::beginSide(VkCommandBuffer commands, std::uint32_t side) {
    if (!begun_)
        around_.begin(commands);
    begun_ = true;
    around_.beginSide(commands, side);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthBefore, kDepthDrawing);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = around_.sharp().side(side);
    colour.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingAttachmentInfo depthTarget{};
    depthTarget.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthTarget.imageView = depth_.view();
    depthTarget.imageLayout = kDepthDrawing.layout;
    depthTarget.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthTarget.clearValue.depthStencil.depth = depth::kFarthest;
    beginRendering(commands, {size(), size()}, colour, &depthTarget);
}

void CarReflections::endSide(VkCommandBuffer commands, std::uint32_t side) {
    vkCmdEndRendering(commands);
    around_.endSide(commands, side);
}

} // namespace lcd
