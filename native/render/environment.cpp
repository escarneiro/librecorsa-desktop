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

constexpr ImageUse kFresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
constexpr ImageUse kComputed{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};

} // namespace

Environment::Environment(const Device& device, const Daylight& daylight)
    : surroundings_(device, EnvironmentMap::MadeBy::Computing),
      table_(device, ComputedImage::Shape::Flat, kTableSize, 1) {
    // One set for each thing written: the sharp picture and the table
    const std::array sizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2}};
    Descriptors descriptors(device, 2, sizes);
    const std::array bindings{VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                                                           VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    const VkDescriptorSetLayout layout = descriptors.layout(bindings);
    const ComputePipeline makeSky(device, sky_cube_comp, layout, sizeof(Daylight));
    const ComputePipeline makeTable(device, reflection_table_comp, layout, 0);

    Upload work(device);
    const VkCommandBuffer commands = work.commands();
    const auto run = [&](const ComputePipeline& pipeline, const ComputedImage& to,
                         std::span<const std::byte> constants) {
        const VkDescriptorSet set = descriptors.allocate(layout);
        descriptors.write(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, to.writing(0));
        pipeline.run(commands, set, constants, (to.size() + kGroup - 1) / kGroup);
    };

    transition(commands, table_.image(), table_.range(), kFresh, kComputed);
    run(makeTable, table_, {});
    transition(commands, table_.image(), table_.range(), kComputed, kShaderRead);
    surroundings_.begin(commands);
    run(makeSky, surroundings_.sharp(), std::as_bytes(std::span(&daylight, 1)));
    surroundings_.blur(commands);
    work.finish();
}

VkDescriptorImageInfo Environment::reflectionTable() const {
    return table_.reading(kShaderRead.layout);
}

} // namespace lcd
