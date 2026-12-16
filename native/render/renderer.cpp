#include "render/renderer.hpp"

#include "render/barrier.hpp"
#include "render/depth.hpp"

#include <limits>
#include <stdexcept>

namespace lcd {

namespace {

constexpr std::uint64_t kForever = std::numeric_limits<std::uint64_t>::max();
/// Linear, not sRGB
constexpr VkClearColorValue kBackground{{0.25F, 0.42F, 0.66F, 1.0F}};

VkSemaphoreSubmitInfo atColourOutput(VkSemaphore semaphore) {
    VkSemaphoreSubmitInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    info.semaphore = semaphore;
    info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    return info;
}

} // namespace

Renderer::Renderer(VkInstance instance, VkSurfaceKHR surface, const Model& car)
    : device_(instance, surface), swapchain_(std::in_place, device_, surface),
      colourFormat_(swapchain_->format()),
      depth_(device_, depth::kFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT),
      car_(device_, colourFormat_, car, kFramesInFlight), overlay_(device_, colourFormat_),
      timers_{GpuTimer(device_), GpuTimer(device_)} {
    try {
        for (Frame& f : frames_)
            createFrame(f);
    } catch (...) {
        destroyFrames();
        throw;
    }
}

Renderer::~Renderer() {
    device_.waitIdle();
    destroyFrames();
}

void Renderer::createFrame(Frame& frame) const {
    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool.queueFamilyIndex = device_.queueFamily();
    check(vkCreateCommandPool(device_.handle(), &pool, nullptr, &frame.pool), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    commands.commandPool = frame.pool;
    commands.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commands.commandBufferCount = 1;
    check(vkAllocateCommandBuffers(device_.handle(), &commands, &frame.commands), "vkAllocateCommandBuffers");
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    check(vkCreateSemaphore(device_.handle(), &semaphore, nullptr, &frame.acquired), "vkCreateSemaphore");
    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    check(vkCreateFence(device_.handle(), &fence, nullptr, &frame.done), "vkCreateFence");
}

void Renderer::destroyFrames() {
    for (const Frame& f : frames_) {
        vkDestroyFence(device_.handle(), f.done, nullptr);
        vkDestroySemaphore(device_.handle(), f.acquired, nullptr);
        vkDestroyCommandPool(device_.handle(), f.pool, nullptr);
    }
}

void Renderer::attach(VkSurfaceKHR surface) {
    swapchain_.emplace(device_, surface);
    stale_ = true;
    // Everything that draws was made for the first one's format
    if (swapchain_->format() != colourFormat_)
        throw std::runtime_error("The window now takes another image format");
}

void Renderer::detach() {
    swapchain_.reset();
}

bool Renderer::resize(VkExtent2D windowSize) {
    if (!swapchain_)
        return false;
    if (!stale_ && windowSize.width == madeFor_.width && windowSize.height == madeFor_.height)
        return true;
    stale_ = !swapchain_->create(windowSize);
    if (stale_)
        return false;
    // Making the swapchain waited for the card, so the old images are free
    depth_.resize(swapchain_->extent());
    overlay_.resize(swapchain_->extent());
    madeFor_ = windowSize;
    return true;
}

bool Renderer::drawFrame(const SceneState& scene, bool withOverlay) {
    if (!swapchain_ || stale_)
        return false;

    const Frame& frame = frames_[frame_];
    check(vkWaitForFences(device_.handle(), 1, &frame.done, VK_TRUE, kForever), "vkWaitForFences");
    GpuTimer& timer = timers_[frame_];
    if (const auto ms = timer.milliseconds())
        gpuMs_ = ms;
    std::uint32_t index = 0;
    const VkResult acquired = vkAcquireNextImageKHR(device_.handle(), swapchain_->handle(), kForever,
                                                    frame.acquired, VK_NULL_HANDLE, &index);
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        stale_ = true;
        return false;
    }
    check(acquired, "vkAcquireNextImageKHR");
    // Only now that there will be work to signal it again
    check(vkResetFences(device_.handle(), 1, &frame.done), "vkResetFences");
    check(vkResetCommandPool(device_.handle(), frame.pool, 0), "vkResetCommandPool");
    const Swapchain::Image& target = swapchain_->image(index);
    record(frame.commands, target, timer, scene, withOverlay);

    const VkSemaphoreSubmitInfo wait = atColourOutput(frame.acquired);
    const VkSemaphoreSubmitInfo signal = atColourOutput(target.drawn);
    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = frame.commands;
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.waitSemaphoreInfoCount = 1;
    submit.pWaitSemaphoreInfos = &wait;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    submit.signalSemaphoreInfoCount = 1;
    submit.pSignalSemaphoreInfos = &signal;
    check(vkQueueSubmit2(device_.queue(), 1, &submit, frame.done), "vkQueueSubmit2");
    frame_ = (frame_ + 1) % kFramesInFlight;

    const VkSwapchainKHR swapchain = swapchain_->handle();
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &target.drawn;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain;
    present.pImageIndices = &index;
    const VkResult presented = vkQueuePresentKHR(device_.queue(), &present);
    stale_ = presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR ||
             acquired == VK_SUBOPTIMAL_KHR;
    if (presented == VK_ERROR_OUT_OF_DATE_KHR)
        return false;
    check(presented, "vkQueuePresentKHR");
    return true;
}

void Renderer::record(VkCommandBuffer commands, const Swapchain::Image& target, GpuTimer& timer,
                      const SceneState& scene, bool withOverlay) {
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer");
    timer.begin(commands);

    // The old contents don't matter. The stage is the one that waits for the image to be free.
    constexpr ImageUse unused{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                              VK_ACCESS_2_NONE};
    // In the stage that signals `drawn`, so that the change of layout is over before the image is presented
    constexpr ImageUse presenting{VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_NONE};

    // Both frames in flight share the one depth buffer: this waits until the other has finished with it
    constexpr VkPipelineStageFlags2 depthStages =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr ImageUse depthBefore{VK_IMAGE_LAYOUT_UNDEFINED, depthStages,
                                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    constexpr ImageUse depthDrawing{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, depthStages,
                                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};

    transition(commands, target.image, VK_IMAGE_ASPECT_COLOR_BIT, unused, kColourTarget);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, depthBefore, depthDrawing);
    if (withOverlay)
        overlay_.beginReading(commands);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.clearValue.color = kBackground;
    VkRenderingAttachmentInfo depthTarget{};
    depthTarget.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthTarget.imageView = depth_.view();
    depthTarget.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depthTarget.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthTarget.clearValue.depthStencil.depth = depth::kFarthest;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea.extent = swapchain_->extent();
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    rendering.pDepthAttachment = &depthTarget;
    vkCmdBeginRendering(commands, &rendering);
    const VkExtent2D size = swapchain_->extent();
    const VkViewport viewport{0.0F, 0.0F, static_cast<float>(size.width), static_cast<float>(size.height),
                              0.0F, 1.0F};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, size};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    car_.draw(commands, frame_, scene.camera, size);
    if (withOverlay)
        overlay_.draw(commands);
    vkCmdEndRendering(commands);
    if (withOverlay)
        overlay_.endReading(commands);
    transition(commands, target.image, VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, presenting);
    timer.end(commands);
    check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
}

} // namespace lcd
