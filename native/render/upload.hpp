#pragma once

#include "render/buffer.hpp"

#include <memory>
#include <vector>

namespace lcd {

/// Copies data into the card's own memory, for loading: collects the copies, then does them all at once
class Upload {
public:
    explicit Upload(const Device& device);
    ~Upload();
    Upload(const Upload&) = delete;
    Upload& operator=(const Upload&) = delete;

    /// @param to made with VK_BUFFER_USAGE_TRANSFER_DST_BIT, to be read by any shader, or as vertices or
    /// indices
    void fill(const Buffer& to, std::span<const std::byte> data);
    /// Keeps a copy of `data` where commands() can read it until finish()
    VkBuffer stage(std::span<const std::byte> data);
    /// To record more work into
    VkCommandBuffer commands() const { return commands_; }

    /// Does it all, and returns when it is done. Nothing may be added after.
    void finish();

private:
    const Device& device_;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer commands_ = VK_NULL_HANDLE;
    std::vector<std::unique_ptr<Buffer>> staged_;
};

} // namespace lcd
