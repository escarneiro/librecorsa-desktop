#pragma once

#include "render/swapchain.hpp"

#include <array>

namespace lcd {

/// Draws to one window. Has to be destroyed before the window's surface is.
class Renderer {
public:
    Renderer(VkInstance instance, VkSurfaceKHR surface);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Draws and presents one frame, for a window of this many pixels.
    /// @returns false when nothing was shown: the window has no area, or its size changed meanwhile. Call
    /// again later.
    bool drawFrame(VkExtent2D windowSize);

    const Device& device() const { return device_; }
    /// The size last drawn at
    VkExtent2D extent() const { return swapchain_.extent(); }

private:
    /// Frames the CPU may prepare while the card still draws earlier ones
    static constexpr std::size_t kFramesInFlight = 2;

    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        /// Signalled when the swapchain's image may be drawn to
        VkSemaphore acquired = VK_NULL_HANDLE;
        /// Signalled when the card has finished this frame
        VkFence done = VK_NULL_HANDLE;
    };

    void createFrame(Frame& frame) const;
    void destroyFrames();
    void record(VkCommandBuffer commands, const Swapchain::Image& target) const;

    Device device_;
    Swapchain swapchain_;
    std::array<Frame, kFramesInFlight> frames_{};
    std::size_t frame_ = 0;
    /// The window size the swapchain was made for
    VkExtent2D madeFor_{};
    bool stale_ = true;
};

} // namespace lcd
