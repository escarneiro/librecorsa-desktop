#include "render/pipeline.hpp"

#include "render/depth.hpp"

#include <array>
#include <optional>
#include <vector>

namespace lcd {

namespace {

/// A shader's code, needed only while a pipeline is made
class ShaderModule {
public:
    ShaderModule(const Device& device, std::span<const std::uint32_t> code) : device_(device) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = code.size_bytes();
        info.pCode = code.data();
        check(vkCreateShaderModule(device_.handle(), &info, nullptr, &module_), "vkCreateShaderModule");
    }
    ~ShaderModule() { vkDestroyShaderModule(device_.handle(), module_, nullptr); }
    ShaderModule(const ShaderModule&) = delete;
    ShaderModule& operator=(const ShaderModule&) = delete;

    VkPipelineShaderStageCreateInfo stage(VkShaderStageFlagBits which) const {
        VkPipelineShaderStageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage = which;
        info.module = module_;
        info.pName = "main";
        return info;
    }

private:
    const Device& device_;
    VkShaderModule module_ = VK_NULL_HANDLE;
};

VkPipelineLayout createLayout(const Device& device, std::span<const VkDescriptorSetLayout> descriptors,
                              const VkPushConstantRange& constants) {
    VkPipelineLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    info.pushConstantRangeCount = constants.size > 0 ? 1 : 0;
    info.pPushConstantRanges = &constants;
    info.setLayoutCount = static_cast<std::uint32_t>(descriptors.size());
    info.pSetLayouts = descriptors.data();
    VkPipelineLayout layout = VK_NULL_HANDLE;
    check(vkCreatePipelineLayout(device.handle(), &info, nullptr, &layout), "vkCreatePipelineLayout");
    return layout;
}

} // namespace

Pipeline::Pipeline(const Device& device, const PipelineOptions& options) : device_(device) {
    const ShaderModule vertex(device, options.vertex);
    std::optional<ShaderModule> fragment;
    std::vector<VkPipelineShaderStageCreateInfo> stages{vertex.stage(VK_SHADER_STAGE_VERTEX_BIT)};
    if (!options.fragment.empty())
        stages.push_back(fragment.emplace(device, options.fragment).stage(VK_SHADER_STAGE_FRAGMENT_BIT));
    std::vector<VkSpecializationMapEntry> entries;
    for (std::uint32_t i = 0; i < options.choices.size(); i++)
        entries.push_back({i, static_cast<std::uint32_t>(i * sizeof(VkBool32)), sizeof(VkBool32)});
    const VkSpecializationInfo chosen{static_cast<std::uint32_t>(entries.size()), entries.data(),
                                      options.choices.size_bytes(), options.choices.data()};
    if (!entries.empty() && fragment)
        stages.back().pSpecializationInfo = &chosen;

    const bool hasVertices = options.vertexBytes > 0;
    std::vector<VkVertexInputBindingDescription> bindings;
    if (hasVertices)
        bindings.push_back({kVertices, options.vertexBytes, VK_VERTEX_INPUT_RATE_VERTEX});
    if (options.instanceBytes > 0)
        bindings.push_back({kInstances, options.instanceBytes, VK_VERTEX_INPUT_RATE_INSTANCE});
    VkPipelineVertexInputStateCreateInfo vertices{};
    vertices.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertices.vertexBindingDescriptionCount = static_cast<std::uint32_t>(bindings.size());
    vertices.pVertexBindingDescriptions = bindings.data();
    vertices.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(options.vertexAttributes.size());
    vertices.pVertexAttributeDescriptions = options.vertexAttributes.data();
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology =
        options.strip ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    // Set while drawing, so that a new window size needs no new pipeline
    std::vector<VkDynamicState> dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    if (hasVertices)
        dynamicStates.insert(dynamicStates.end(), {VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE});
    if (options.depthSetWhileDrawing)
        dynamicStates.insert(dynamicStates.end(), {VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
                                                   VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE});
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
    dynamic.pDynamicStates = dynamicStates.data();
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0F;
    VkPipelineMultisampleStateCreateInfo samples{};
    samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    samples.rasterizationSamples = options.samples;
    samples.alphaToCoverageEnable = options.alphaToCoverage ? VK_TRUE : VK_FALSE;
    VkPipelineDepthStencilStateCreateInfo depthTest{};
    depthTest.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthTest.depthTestEnable = options.depthTest ? VK_TRUE : VK_FALSE;
    depthTest.depthWriteEnable = options.depthWrite ? VK_TRUE : VK_FALSE;
    depthTest.depthCompareOp = depth::kNearer;
    VkPipelineColorBlendAttachmentState target{};
    target.blendEnable = options.blend != Blend::None ? VK_TRUE : VK_FALSE;
    target.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    target.dstColorBlendFactor = options.blend == Blend::Over      ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA
                                 : options.blend == Blend::Through ? VK_BLEND_FACTOR_SRC1_COLOR
                                                                   : VK_BLEND_FACTOR_ONE;
    target.colorBlendOp = options.blend == Blend::Subtract ? VK_BLEND_OP_REVERSE_SUBTRACT : VK_BLEND_OP_ADD;
    target.srcAlphaBlendFactor = target.srcColorBlendFactor;
    target.dstAlphaBlendFactor =
        options.blend == Blend::Through ? VK_BLEND_FACTOR_SRC1_ALPHA : target.dstColorBlendFactor;
    target.alphaBlendOp = target.colorBlendOp;
    target.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                            VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const bool hasColour = options.colourFormat != VK_FORMAT_UNDEFINED;
    blend.attachmentCount = hasColour ? 1 : 0;
    blend.pAttachments = &target;
    VkPipelineRenderingCreateInfo targets{};
    targets.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    targets.colorAttachmentCount = hasColour ? 1 : 0;
    targets.pColorAttachmentFormats = &options.colourFormat;
    targets.depthAttachmentFormat = options.hasDepth ? depth::kFormat : VK_FORMAT_UNDEFINED;

    layout_ = createLayout(device_, options.descriptors,
                           {options.pushConstantStages, 0, options.pushConstantBytes});

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &targets;
    info.stageCount = static_cast<std::uint32_t>(stages.size());
    info.pStages = stages.data();
    info.pVertexInputState = &vertices;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depthTest;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    const VkResult made =
        vkCreateGraphicsPipelines(device_.handle(), VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    if (made < 0)
        vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    check(made, "vkCreateGraphicsPipelines");
}

Pipeline::~Pipeline() {
    vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
}

ComputePipeline::ComputePipeline(const Device& device, std::span<const std::uint32_t> shader,
                                 VkDescriptorSetLayout descriptors, std::uint32_t pushConstantBytes)
    : device_(device) {
    const ShaderModule module(device, shader);
    layout_ = createLayout(device_, std::span(&descriptors, 1),
                           {VK_SHADER_STAGE_COMPUTE_BIT, 0, pushConstantBytes});
    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage = module.stage(VK_SHADER_STAGE_COMPUTE_BIT);
    info.layout = layout_;
    const VkResult made =
        vkCreateComputePipelines(device_.handle(), VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    if (made < 0)
        vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    check(made, "vkCreateComputePipelines");
}

ComputePipeline::~ComputePipeline() {
    vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
}

void ComputePipeline::run(VkCommandBuffer commands, VkDescriptorSet descriptors,
                          std::span<const std::byte> constants, VkExtent2D groups) const {
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &descriptors, 0,
                            nullptr);
    if (!constants.empty())
        vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           static_cast<std::uint32_t>(constants.size()), constants.data());
    vkCmdDispatch(commands, groups.width, groups.height, 1);
}

} // namespace lcd
