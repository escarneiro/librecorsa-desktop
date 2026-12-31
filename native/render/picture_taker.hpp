#pragma once

#include "render/attachment.hpp"
#include "render/buffer.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace lcd {

/// Brings pictures of the scene back from the card, for a video: without the interface, cut to the shape
/// asked for from the middle and made as large
class PictureTaker {
public:
    /// Four bytes a pixel, RGBA in sRGB, without gaps
    using Give = std::function<void(std::span<const std::byte>)>;

    /// @param frames how many the card may be drawing at once
    PictureTaker(const Device& device, std::size_t frames);

    /// The card must not be drawing. Pictures not yet given are lost
    void resize(VkExtent2D size);
    VkExtent2D size() const { return image_.extent(); }

    /// @param graded the scene as it is shown, in kShaderRead's layout before and after
    void take(VkCommandBuffer commands, std::size_t frame, const Attachment& graded);
    /// Hands on what that frame took, if anything. The card must have finished it
    void give(std::size_t frame, const Give& to);

private:
    const Device& device_;
    Attachment image_;
    struct Taken {
        std::unique_ptr<Buffer> pixels;
        bool waits = false;
    };
    std::vector<Taken> taken_;
};

} // namespace lcd
