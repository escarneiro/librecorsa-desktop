#include "render/sampler.hpp"

namespace lcd {

SmoothSampler::SmoothSampler(const Device& device, Past past) : device_(device) {
    const bool again = past == Past::Again;
    const VkSamplerAddressMode edges =
        again ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = again ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = edges;
    info.addressModeV = edges;
    info.addressModeW = edges;
    info.maxLod = again ? VK_LOD_CLAMP_NONE : 0.0F;
    check(vkCreateSampler(device_.handle(), &info, nullptr, &sampler_), "vkCreateSampler");
}

} // namespace lcd
