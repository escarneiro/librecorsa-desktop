#include "render/model_view.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

namespace lcd {

namespace {

#include "shaders/model.frag.h"
#include "shaders/model.vert.h"

// These three are as in model.glsl

struct FrameConstants {
    Mat4 viewProjection;
};

struct MaterialConstants {
    std::array<float, 4> baseColour;
    /// Less alpha than this is a hole; negative for materials without any
    float alphaCutoff;
    /// Whether alpha shows what is behind
    float blend;
    std::array<float, 2> unused;
};

struct PartConstants {
    Mat4 world;
    std::uint32_t material;
};

constexpr std::array<VkVertexInputAttributeDescription, 3> kVertexAttributes{{
    {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
    {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
    {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
}};

constexpr VkBufferUsageFlags kFilled = VK_BUFFER_USAGE_TRANSFER_DST_BIT;

MaterialConstants constantsOf(const Material& m) {
    MaterialConstants out{};
    std::ranges::transform(m.baseColor, out.baseColour.begin(),
                           [](double v) { return static_cast<float>(v); });
    out.alphaCutoff = m.alphaMode == AlphaMode::Mask ? static_cast<float>(m.alphaCutoff) : -1.0F;
    out.blend = m.alphaMode == AlphaMode::Blend ? 1.0F : 0.0F;
    return out;
}

Vec3 transform(const Mat4& m, const Vec3& p) {
    Vec3 out{};
    for (std::size_t row = 0; row < 3; row++)
        out[row] = m[row] * p[0] + m[4 + row] * p[1] + m[8 + row] * p[2] + m[12 + row];
    return out;
}

/// The middle of the box around them
Vec3 centreOf(const std::vector<Vertex>& vertices) {
    Vec3 low = vertices.front().position;
    Vec3 high = low;
    for (const Vertex& v : vertices)
        for (std::size_t i = 0; i < 3; i++) {
            low[i] = std::min(low[i], v.position[i]);
            high[i] = std::max(high[i], v.position[i]);
        }
    return {(low[0] + high[0]) / 2.0F, (low[1] + high[1]) / 2.0F, (low[2] + high[2]) / 2.0F};
}

/// Whether it turns things inside out, as a negative scale does
bool mirrors(const Mat4& m) {
    const float determinant = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) +
                              m[8] * (m[1] * m[6] - m[2] * m[5]);
    return determinant < 0.0F;
}

VkDescriptorSetLayout createLayout(const Device& device,
                                   std::span<const VkDescriptorSetLayoutBinding> bindings) {
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    info.pBindings = bindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    check(vkCreateDescriptorSetLayout(device.handle(), &info, nullptr, &layout),
          "vkCreateDescriptorSetLayout");
    return layout;
}

} // namespace

ModelView::ModelView(const Device& device, VkFormat colourFormat, const Model& model,
                     std::size_t framesInFlight)
    : device_(device) {
    Upload upload(device_);
    loadGeometry(upload, model);
    loadMaterials(upload, model);
    upload.finish();
    createDescriptors(model, framesInFlight);
    createPipelines(colourFormat);
}

ModelView::~ModelView() {
    vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), textureLayout_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), frameLayout_, nullptr);
}

void ModelView::loadGeometry(Upload& upload, const Model& model) {
    // All meshes in one buffer, one after the other
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::vector<Part>> meshes;
    for (const Mesh& mesh : model.meshes) {
        std::vector<Part>& parts = meshes.emplace_back();
        for (const MeshPart& from : mesh.parts) {
            Part part{};
            part.firstIndex = static_cast<std::uint32_t>(indices.size());
            part.indexCount = static_cast<std::uint32_t>(from.indices.size());
            part.firstVertex = static_cast<std::int32_t>(vertices.size());
            part.material = static_cast<std::uint32_t>(from.material.value_or(model.materials.size()));
            part.centre = centreOf(from.vertices);
            vertices.insert(vertices.end(), from.vertices.begin(), from.vertices.end());
            indices.insert(indices.end(), from.indices.begin(), from.indices.end());
            parts.push_back(part);
        }
    }
    if (indices.empty())
        throw std::runtime_error("The model has nothing to draw");
    if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
        throw std::runtime_error("The model is too large");
    vertices_.emplace(device_, std::span(vertices).size_bytes(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | kFilled,
                      Buffer::Memory::Card);
    upload.fill(*vertices_, std::as_bytes(std::span(vertices)));
    indices_.emplace(device_, std::span(indices).size_bytes(), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | kFilled,
                     Buffer::Memory::Card);
    upload.fill(*indices_, std::as_bytes(std::span(indices)));

    const std::vector<Matrix> world = model.worldMatrices();
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        if (!model.nodes[n].mesh)
            continue;
        for (Part part : meshes[*model.nodes[n].mesh]) {
            std::ranges::transform(world[n], part.world.begin(),
                                   [](double v) { return static_cast<float>(v); });
            part.centre = transform(part.world, part.centre);
            part.mirrored = mirrors(part.world);
            const bool blend = part.material < model.materials.size() &&
                               model.materials[part.material].alphaMode == AlphaMode::Blend;
            (blend ? seeThroughParts_ : solidParts_).push_back(part);
        }
    }
}

void ModelView::loadMaterials(Upload& upload, const Model& model) {
    std::vector<MaterialConstants> constants;
    textures_.resize(model.textures.size());
    for (const Material& m : model.materials) {
        constants.push_back(constantsOf(m));
        if (m.baseColorTexture && !textures_[*m.baseColorTexture]) {
            const Texture& texture = model.textures[*m.baseColorTexture];
            textures_[*m.baseColorTexture] = std::make_unique<TextureImage>(
                device_, upload, model.images[texture.image], texture, TextureImage::Holds::Colour);
        }
    }
    constants.push_back(constantsOf(Material{}));
    materials_.emplace(device_, std::span(constants).size_bytes(),
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | kFilled, Buffer::Memory::Card);
    upload.fill(*materials_, std::as_bytes(std::span(constants)));
    white_.emplace(device_, upload, Image{1, 1, {255, 255, 255, 255}}, Texture{},
                   TextureImage::Holds::Colour);
}

void ModelView::createDescriptors(const Model& model, std::size_t framesInFlight) {
    constexpr VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const std::array frameBindings{
        VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both, nullptr},
        VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                                     nullptr}};
    const std::array textureBindings{VkDescriptorSetLayoutBinding{
        0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    frameLayout_ = createLayout(device_, frameBindings);
    textureLayout_ = createLayout(device_, textureBindings);

    const auto frames = static_cast<std::uint32_t>(framesInFlight);
    const auto looks = static_cast<std::uint32_t>(model.materials.size() + 1);
    const std::array sizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                           VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, frames},
                           VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, looks}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames + looks;
    pool.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
    pool.pPoolSizes = sizes.data();
    check(vkCreateDescriptorPool(device_.handle(), &pool, nullptr, &pool_), "vkCreateDescriptorPool");

    const auto allocate = [&](VkDescriptorSetLayout layout) {
        VkDescriptorSetAllocateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        info.descriptorPool = pool_;
        info.descriptorSetCount = 1;
        info.pSetLayouts = &layout;
        VkDescriptorSet set = VK_NULL_HANDLE;
        check(vkAllocateDescriptorSets(device_.handle(), &info, &set), "vkAllocateDescriptorSets");
        return set;
    };
    const auto write = [&](VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type,
                           const VkDescriptorBufferInfo* buffer, const VkDescriptorImageInfo* image) {
        VkWriteDescriptorSet info{};
        info.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        info.dstSet = set;
        info.dstBinding = binding;
        info.descriptorCount = 1;
        info.descriptorType = type;
        info.pBufferInfo = buffer;
        info.pImageInfo = image;
        vkUpdateDescriptorSets(device_.handle(), 1, &info, 0, nullptr);
    };

    const VkDescriptorBufferInfo materials{materials_->handle(), 0, VK_WHOLE_SIZE};
    for (std::size_t i = 0; i < framesInFlight; i++) {
        frameConstants_.push_back(std::make_unique<Buffer>(
            device_, sizeof(FrameConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared));
        const VkDescriptorBufferInfo constants{frameConstants_.back()->handle(), 0, VK_WHOLE_SIZE};
        frameSets_.push_back(allocate(frameLayout_));
        write(frameSets_.back(), 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &constants, nullptr);
        write(frameSets_.back(), 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &materials, nullptr);
    }
    for (std::size_t i = 0; i <= model.materials.size(); i++) {
        const Material m = i < model.materials.size() ? model.materials[i] : Material{};
        const VkDescriptorImageInfo base =
            (m.baseColorTexture ? *textures_[*m.baseColorTexture] : *white_).descriptor();
        looks_.push_back({allocate(textureLayout_), m.doubleSided});
        write(looks_.back().textures, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, nullptr, &base);
    }
}

void ModelView::createPipelines(VkFormat colourFormat) {
    const std::array layouts{frameLayout_, textureLayout_};
    PipelineOptions options;
    options.vertex = model_vert;
    options.fragment = model_frag;
    options.colourFormat = colourFormat;
    options.vertexBytes = sizeof(Vertex);
    options.vertexAttributes = kVertexAttributes;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    options.descriptors = layouts;
    solid_.emplace(device_, options);
    // Glass hides nothing, so that what is behind it can still be drawn
    options.depthWrite = false;
    options.blend = true;
    seeThrough_.emplace(device_, options);
}

void ModelView::draw(VkCommandBuffer commands, std::size_t frame, const OrbitCamera& camera,
                     VkExtent2D size) {
    const FrameConstants constants{
        camera.viewProjection(static_cast<float>(size.width) / static_cast<float>(size.height))};
    frameConstants_[frame]->write(std::as_bytes(std::span(&constants, 1)));

    const VkBuffer vertices = vertices_->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &start);
    vkCmdBindIndexBuffer(commands, indices_->handle(), 0, VK_INDEX_TYPE_UINT32);
    // Both pipelines have the same layout, so this holds for both
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, solid_->layout(), 0, 1,
                            &frameSets_[frame], 0, nullptr);

    solid_->bind(commands);
    for (const Part& part : solidParts_)
        drawPart(commands, *solid_, part);
    // The farthest first, as each is laid over what is there
    const Vec3 eye = camera.position();
    const auto distance = [&](const Part& part) {
        float sum = 0.0F;
        for (std::size_t i = 0; i < 3; i++)
            sum += (part.centre[i] - eye[i]) * (part.centre[i] - eye[i]);
        return sum;
    };
    std::ranges::stable_sort(seeThroughParts_, std::ranges::greater{}, distance);
    seeThrough_->bind(commands);
    for (const Part& part : seeThroughParts_)
        drawPart(commands, *seeThrough_, part);
}

void ModelView::drawPart(VkCommandBuffer commands, const Pipeline& pipeline, const Part& part) const {
    const Look& look = looks_[part.material];
    vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
    vkCmdSetFrontFace(commands, part.mirrored ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1,
                            &look.textures, 0, nullptr);
    const PartConstants constants{part.world, part.material};
    vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof constants, &constants);
    vkCmdDrawIndexed(commands, part.indexCount, 1, part.firstIndex, part.firstVertex, 0);
}

} // namespace lcd
