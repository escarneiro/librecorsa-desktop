#pragma once

#include "render/attachment.hpp"
#include "render/pipeline.hpp"

#include <span>

namespace lcd {

/// The options of a pipeline that covers a whole picture with one shader's result
/// @param constants how many bytes the shader is told
/// @param layout has to last until the pipeline is made
PipelineOptions screenPassOptions(std::span<const std::uint32_t> fragment, VkFormat format,
                                  std::uint32_t constants, const VkDescriptorSetLayout& layout);

/// Covers all of a picture, whose old contents don't matter, and leaves it for fragment shaders to read
/// (kShaderRead). Outside vkCmdBeginRendering.
void screenPass(VkCommandBuffer commands, const Attachment& target, const Pipeline& pipeline,
                VkDescriptorSet set, std::span<const std::byte> constants);

} // namespace lcd
