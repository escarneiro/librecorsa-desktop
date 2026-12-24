#pragma once

#include "render/attachment.hpp"
#include "render/sun_cascades.hpp"

namespace lcd {

/// How the sun's shadows are drawn: not at all, with the same edge everywhere, or softer the farther what
/// throws them is
enum class SunShadows { None, Even, Soft };

/// The sun's shadow maps on the card: both cascades beside each other in one picture of depths
class SunShadow {
public:
    explicit SunShadow(const Device& device);
    ~SunShadow();
    SunShadow(const SunShadow&) = delete;
    SunShadow& operator=(const SunShadow&) = delete;

    /// For shaders, with comparing (a sampler2DShadow)
    VkDescriptorImageInfo descriptor() const;
    const SunShadowShape& shape() const { return shape_; }

    /// Empties both maps and starts drawing to them; everything is lit until something is drawn
    void begin(VkCommandBuffer commands) const;
    /// What is drawn next goes to this cascade's map
    static void aim(VkCommandBuffer commands, const SunCascade& cascade);
    /// Ends the drawing; from here on shaders may read them
    void end(VkCommandBuffer commands) const;

private:
    const Device& device_;
    SunShadowShape shape_;
    Attachment depths_;
    VkSampler sampler_ = VK_NULL_HANDLE;
};

} // namespace lcd
