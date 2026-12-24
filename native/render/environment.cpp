#include "render/environment.hpp"

#include "render/barrier.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/upload.hpp"

#include <array>

namespace lcd {

namespace {

#include "shaders/reflection_table.comp.h"
#include "shaders/sky_cube.comp.h"

constexpr std::uint32_t kTableSize = 16;
/// Pixels that one run of the shaders makes
constexpr std::uint32_t kGroup = 8;

/// As in sky_cube.comp
struct Around {
    SkyLook look;
    std::array<float, 4> ground;
};

// One set for each thing written: the sharp picture and the table
constexpr std::array kPool{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2}};
constexpr std::array kBindings{VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                                                            VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};

constexpr std::uint32_t groups(std::uint32_t size) {
    return (size + kGroup - 1) / kGroup;
}

constexpr ImageUse kFresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
constexpr ImageUse kComputed{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};

} // namespace

Environment::Environment(const Device& device)
    : descriptors_(device, 2, kPool), layout_(descriptors_.layout(kBindings)),
      makeSky_(device, sky_cube_comp, layout_, sizeof(Around)),
      surroundings_(device, EnvironmentMap::MadeBy::Computing), sky_(descriptors_.allocate(layout_)),
      table_(device, ComputedImage::Shape::Flat, kTableSize, 1) {
    descriptors_.write(sky_, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, surroundings_.sharp().writing(0));
    const ComputePipeline makeTable(device, reflection_table_comp, layout_, 0);
    const VkDescriptorSet table = descriptors_.allocate(layout_);
    descriptors_.write(table, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, table_.writing(0));
    Upload work(device);
    transition(work.commands(), table_.image(), table_.range(), kFresh, kComputed);
    makeTable.run(work.commands(), table, {}, groups(table_.size()));
    transition(work.commands(), table_.image(), table_.range(), kComputed, kShaderRead);
    work.finish();
}

void Environment::renew(VkCommandBuffer commands, const SkyLight& light) {
    const Around constants{light.sky, light.ground};
    surroundings_.begin(commands);
    makeSky_.run(commands, sky_, std::as_bytes(std::span(&constants, 1)),
                 groups(surroundings_.sharp().size()));
    surroundings_.blur(commands);
}

VkDescriptorImageInfo Environment::reflectionTable() const {
    return table_.reading(kShaderRead.layout);
}

} // namespace lcd
