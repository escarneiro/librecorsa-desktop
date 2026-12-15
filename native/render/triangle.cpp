#include "render/triangle.hpp"

namespace lcd {

namespace {

#include "shaders/triangle.frag.h"
#include "shaders/triangle.vert.h"

/// As in triangle.vert
struct Constants {
    float angle;
    float aspect;
};

PipelineOptions optionsFor(VkFormat colourFormat) {
    PipelineOptions options;
    options.vertex = triangle_vert;
    options.fragment = triangle_frag;
    options.colourFormat = colourFormat;
    options.depth = true;
    options.pushConstantBytes = sizeof(Constants);
    return options;
}

} // namespace

Triangle::Triangle(const Device& device, VkFormat colourFormat)
    : pipeline_(device, optionsFor(colourFormat)) {}

void Triangle::draw(VkCommandBuffer commands, float angle, VkExtent2D size) const {
    pipeline_.bind(commands);
    const Constants constants{angle, static_cast<float>(size.width) / static_cast<float>(size.height)};
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof constants,
                       &constants);
    vkCmdDraw(commands, 6, 1, 0, 0);
}

} // namespace lcd
