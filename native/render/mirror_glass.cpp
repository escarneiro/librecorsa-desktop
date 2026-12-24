#include "render/mirror_glass.hpp"

#include "render/barrier.hpp"
#include "render/scene_format.hpp"
#include "render/upload.hpp"

#include <cstddef>

namespace lcd {

namespace {

#include "shaders/mirror_glass.frag.h"
#include "shaders/mirror_glass.vert.h"

/// Nothing farther behind is drawn (m)
constexpr float kFarthest = 250.0F;

/// As mirror_glass.glsl has it
struct Constants {
    Mat4 toPicture;
    std::array<float, 4> eye;
    std::array<float, 4> camera;
    std::array<float, 4> window;
};
static_assert(sizeof(Constants) <= 128, "what every card takes");

constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr std::array<VkVertexInputAttributeDescription, 2> kCorner{{
    {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CarMirrors::Corner, place)},
    {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CarMirrors::Corner, normal)},
}};
constexpr std::array kPoolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}};
constexpr std::array kBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

std::array<float, 3> single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

} // namespace

MirrorGlass::MirrorGlass(const Device& device, const CarMirrors& mirrors, VkSampleCountFlagBits samples)
    : device_(device), window_(mirrors.window()), eye_(single(mirrors.eye())),
      sheets_(mirrors.sheets().begin(), mirrors.sheets().end()),
      behind_(device, {window_.width, window_.height}), sampler_(device), descriptors_(device, 1, kPoolSizes),
      layout_(descriptors_.layout(kBinding)), set_(descriptors_.allocate(layout_)) {
    const auto corners = std::as_bytes(mirrors.corners());
    corners_.emplace(device, corners.size(),
                     VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                     Buffer::Memory::Card);
    Upload upload(device);
    upload.fill(*corners_, corners);
    upload.finish();
    descriptors_.write(
        set_, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        VkDescriptorImageInfo{sampler_.handle(), behind_.picture().view(), kShaderRead.layout});
    setSamples(samples);
}

void MirrorGlass::setSamples(VkSampleCountFlagBits samples) {
    PipelineOptions options;
    options.vertex = mirror_glass_vert;
    options.fragment = mirror_glass_frag;
    options.colourFormat = kSceneFormat;
    options.samples = samples;
    options.vertexBytes = sizeof(CarMirrors::Corner);
    options.vertexAttributes = kCorner;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(Constants);
    options.pushConstantStages = kStages;
    options.descriptors = std::span(&layout_, 1);
    pipeline_.emplace(device_, options);
}

RearCamera MirrorGlass::camera(const Mat4& body) const {
    const auto [x, y, z] = single(window_.camera);
    const auto axis = [&](std::size_t i) { return Vec3{body[4 * i], body[4 * i + 1], body[4 * i + 2]}; };
    Vec3 place{};
    for (std::size_t i = 0; i < 3; i++)
        place[i] = body[i] * x + body[4 + i] * y + body[8 + i] * z + body[12 + i];
    // The nose is along z, so with the car's own axes it looks back, and its right is the car's left
    RearCamera out;
    out.camera = cameraThrough(place, {axis(0), axis(1), axis(2)}, static_cast<float>(window_.left),
                               static_cast<float>(window_.right), static_cast<float>(window_.bottom),
                               static_cast<float>(window_.top));
    out.camera.farthest = kFarthest;
    out.aspect = static_cast<float>((window_.right - window_.left) / (window_.top - window_.bottom));
    return out;
}

void MirrorGlass::draw(VkCommandBuffer commands, const Mat4& toPicture, const Mat4& body) const {
    pipeline_->bind(commands);
    const VkBuffer corners = corners_->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &corners, &start);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_->layout(), 0, 1, &set_, 0,
                            nullptr);
    const auto [x, y, z] = single(window_.camera);
    const Constants constants{multiply(toPicture, body),
                              {eye_[0], eye_[1], eye_[2], static_cast<float>(kMirrorFocus)},
                              {x, y, z, 0.0F},
                              {static_cast<float>(window_.left), static_cast<float>(window_.bottom),
                               static_cast<float>(window_.right), static_cast<float>(window_.top)}};
    vkCmdPushConstants(commands, pipeline_->layout(), kStages, 0, sizeof constants, &constants);
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    for (const CarMirrors::Sheet& sheet : sheets_) {
        vkCmdSetCullMode(commands, sheet.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
        vkCmdDraw(commands, sheet.count, 1, sheet.first, 0);
    }
}

} // namespace lcd
