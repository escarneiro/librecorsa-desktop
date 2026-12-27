#include "render/contact_shadow.hpp"

#include "render/scene_format.hpp"
#include "render/upload.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lcd {

namespace {

#include "shaders/contact_shadow.frag.h"
#include "shaders/contact_shadow.vert.h"

constexpr int kSide = 128;
/// Around the rectangle, to its left and right; above and below it is a little less
constexpr double kMargin = 30.0;
constexpr double kRound = 18.0;
constexpr double kBlur = 14.0;
constexpr double kDarkest = 0.85;
/// How dark all of it is laid on the road
constexpr float kOpacity = 0.75F;
constexpr float kTyreOpacity = 0.5F;
/// Off the road, so that the two don't fight for which is nearer (m), and so much nearer besides
constexpr float kLift = 0.012F;
constexpr float kNearer = 4.0F;

struct Constants {
    Mat4 toPicture;
    std::array<float, 2> half;
    float darkness;
};

constexpr std::array kPoolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2}};
constexpr std::array kBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

PipelineOptions options(const VkDescriptorSetLayout& layout, VkSampleCountFlagBits samples) {
    PipelineOptions out;
    out.vertex = contact_shadow_vert;
    out.fragment = contact_shadow_frag;
    out.colourFormat = kSceneFormat;
    out.samples = samples;
    out.strip = true;
    out.depthTest = true;
    out.depthSetWhileDrawing = true;
    out.blend = PipelineOptions::Blend::Over;
    out.pushConstantBytes = sizeof(Constants);
    out.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = std::span(&layout, 1);
    return out;
}

/// How much of a pixel this far from the edge is inside
double covered(double x, double y, double left, double top, double width, double height) {
    const double fromMiddleX = std::abs(x - left - width / 2.0) - (width / 2.0 - kRound);
    const double fromMiddleY = std::abs(y - top - height / 2.0) - (height / 2.0 - kRound);
    const double out = std::hypot(std::max(fromMiddleX, 0.0), std::max(fromMiddleY, 0.0)) +
                       std::min(std::max(fromMiddleX, fromMiddleY), 0.0) - kRound;
    return std::clamp(0.5 - out, 0.0, 1.0);
}

} // namespace

Image contactShade() {
    // With room for what the blur brings in from outside, which is nothing
    std::vector<double> sharp(static_cast<std::size_t>(kSide) * kSide);
    std::vector<double> across(sharp.size());
    const auto at = [](int x, int y) {
        return static_cast<std::size_t>(y) * kSide + static_cast<std::size_t>(x);
    };
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++)
            sharp[at(x, y)] = kDarkest * covered(x + 0.5, y + 0.5, kMargin, kMargin * 0.8,
                                                 kSide - 2.0 * kMargin, kSide - 1.6 * kMargin);
    std::vector<double> weights;
    double sum = 0.0;
    for (int i = 0; i < kSide; i++) {
        weights.push_back(std::exp(-0.5 * i * i / (kBlur * kBlur)));
        sum += (i == 0 ? 1.0 : 2.0) * weights.back();
    }
    const auto blurred = [&](const std::vector<double>& from, int x, int y, int dx, int dy) {
        double out = 0.0;
        for (int i = 1 - kSide; i < kSide; i++) {
            const int px = x + i * dx;
            const int py = y + i * dy;
            if (px >= 0 && px < kSide && py >= 0 && py < kSide)
                out += from[at(px, py)] * weights[static_cast<std::size_t>(std::abs(i))];
        }
        return out / sum;
    };
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++)
            across[at(x, y)] = blurred(sharp, x, y, 1, 0);
    Image out;
    out.width = kSide;
    out.height = kSide;
    out.pixels.assign(sharp.size() * 4, std::uint8_t{0});
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++)
            out.pixels[at(x, y) * 4 + 3] =
                static_cast<std::uint8_t>(std::lround(blurred(across, x, y, 0, 1) * 255.0));
    return out;
}

Image tyreShade() {
    constexpr int kTyreSide = 64;
    // How far out, and how dark there
    constexpr std::array<std::array<double, 2>, 4> kStops{
        {{0.0, 1.0}, {0.35, 0.75}, {0.7, 0.22}, {1.0, 0.0}}};
    Image out;
    out.width = kTyreSide;
    out.height = kTyreSide;
    out.pixels.assign(static_cast<std::size_t>(kTyreSide) * kTyreSide * 4, std::uint8_t{0});
    for (int y = 0; y < kTyreSide; y++)
        for (int x = 0; x < kTyreSide; x++) {
            const double half = kTyreSide / 2.0;
            const double at = std::min(std::hypot(x + 0.5 - half, y + 0.5 - half) / half, 1.0);
            std::size_t next = 1;
            while (at > kStops[next][0])
                next++;
            const auto [near, dark] = kStops[next - 1];
            const auto [far, light] = kStops[next];
            const double darkness = dark + (light - dark) * (at - near) / (far - near);
            const auto pixel = static_cast<std::size_t>(y) * kTyreSide + static_cast<std::size_t>(x);
            out.pixels[pixel * 4 + 3] = static_cast<std::uint8_t>(std::lround(darkness * 255.0));
        }
    return out;
}

ContactShadow::ContactShadow(const Device& device, VkSampleCountFlagBits samples)
    : device_(device), descriptors_(device, 2, kPoolSizes), layout_(descriptors_.layout(kBinding)),
      sets_{descriptors_.allocate(layout_), descriptors_.allocate(layout_)} {
    setSamples(samples);
    Upload upload(device);
    shades_[0].emplace(device, upload, contactShade(), Texture{}, TextureImage::Holds::Data);
    shades_[1].emplace(device, upload, tyreShade(), Texture{}, TextureImage::Holds::Data);
    upload.finish();
    for (std::size_t i = 0; i < sets_.size(); i++)
        descriptors_.write(sets_[i], 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, shades_[i]->descriptor());
}

void ContactShadow::setSamples(VkSampleCountFlagBits samples) {
    pipeline_.emplace(device_, options(layout_, samples));
}

void ContactShadow::draw(VkCommandBuffer commands, Of of, const Footprint& footprint, const Camera& camera,
                         float aspect) const {
    Mat4 place = footprint.place;
    for (std::size_t i = 0; i < 3; i++)
        place[12 + i] += place[4 + i] * kLift;
    const Constants constants{multiply(camera.viewProjection(aspect), place),
                              {footprint.size[0] / 2.0F, footprint.size[1] / 2.0F},
                              footprint.darkness * (of == Of::Car ? kOpacity : kTyreOpacity)};
    pipeline_->bind(commands);
    vkCmdSetDepthBiasEnable(commands, VK_TRUE);
    vkCmdSetDepthBias(commands, kNearer, 0.0F, kNearer);
    vkCmdSetDepthWriteEnable(commands, VK_FALSE);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_->layout(), 0, 1,
                            &sets_[of == Of::Car ? 0 : 1], 0, nullptr);
    vkCmdPushConstants(commands, pipeline_->layout(),
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                       &constants);
    vkCmdDraw(commands, 4, 1, 0, 0);
}

} // namespace lcd
