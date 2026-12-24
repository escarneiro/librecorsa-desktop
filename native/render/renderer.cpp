#include "render/renderer.hpp"

#include "render/barrier.hpp"
#include "render/depth.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"

#include <limits>
#include <stdexcept>

namespace lcd {

namespace {

constexpr std::uint64_t kForever = std::numeric_limits<std::uint64_t>::max();

// Both frames in flight share the images of the scene, whose old contents don't matter: each waits only until
// the other has finished with them
constexpr ImageUse kSamplesBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                  VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
constexpr ImageUse kSceneBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                VK_ACCESS_2_NONE};
constexpr VkPipelineStageFlags2 kDepthStages =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr ImageUse kDepthBefore{VK_IMAGE_LAYOUT_UNDEFINED, kDepthStages,
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
constexpr ImageUse kDepthDrawing{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};

VkSemaphoreSubmitInfo atColourOutput(VkSemaphore semaphore) {
    VkSemaphoreSubmitInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    info.semaphore = semaphore;
    info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    return info;
}

} // namespace

Renderer::Renderer(VkInstance instance, VkSurfaceKHR surface, const Model& car, const LiveryPaint& paint,
                   const Model& track)
    : device_(instance, surface), swapchain_(std::in_place, device_, surface),
      colourFormat_(swapchain_->format()),
      samples_(device_, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
               kSceneSamples),
      depth_(device_, depth::kFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
             kSceneSamples),
      scene_(device_, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
             VK_IMAGE_ASPECT_COLOR_BIT),
      daylight_(goldenHour()), environment_(device_, daylight_), shadow_(device_), sky_(device_),
      contactShadow_(device_),
      car_(std::make_unique<ModelView>(device_, environment_, shadow_, car, kFramesInFlight)),
      track_(std::make_unique<ModelView>(device_, environment_, shadow_, track, kFramesInFlight)),
      glass_(device_, kFramesInFlight), overlay_(device_),
      toneMap_(device_, colourFormat_, glass_.pictureLayout(), overlay_.layout()),
      timers_{GpuTimer(device_), GpuTimer(device_)} {
    car_->setPaint(paint);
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

void Renderer::setModels(const Model& car, const LiveryPaint& paint, const Model& track) {
    auto nextCar = std::make_unique<ModelView>(device_, environment_, shadow_, car, kFramesInFlight);
    nextCar->setPaint(paint);
    auto nextTrack = std::make_unique<ModelView>(device_, environment_, shadow_, track, kFramesInFlight);
    // The frames in flight may still read the old ones
    device_.waitIdle();
    car_ = std::move(nextCar);
    track_ = std::move(nextTrack);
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

void Renderer::setGlass(std::span<const GlassPane> panes, float blur) {
    panes_.assign(panes.begin(), panes.end());
    blur_ = blur;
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
    samples_.resize(swapchain_->extent());
    depth_.resize(swapchain_->extent());
    if (scene_.resize(swapchain_->extent())) {
        toneMap_.read(scene_);
        glass_.read(scene_);
    }
    overlay_.resize(swapchain_->extent());
    madeFor_ = windowSize;
    return true;
}

bool Renderer::drawFrame(const SceneState& scene) {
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
    record(frame.commands, target, timer, scene);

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
                      const SceneState& scene) {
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

    drawScene(commands, scene);
    glass_.prepare(frame_, panes_, blur_);
    glass_.draw(commands, frame_, daylight_.exposure);
    transition(commands, target.image, VK_IMAGE_ASPECT_COLOR_BIT, unused, kColourTarget);
    overlay_.beginReading(commands);
    drawPicture(commands, target);
    overlay_.endReading(commands);
    transition(commands, target.image, VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, presenting);
    timer.end(commands);
    check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
}

void Renderer::drawScene(VkCommandBuffer commands, const SceneState& scene) {
    const VkExtent2D size = extent();
    const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
    const Vec3 toSun{daylight_.toSun[0], daylight_.toSun[1], daylight_.toSun[2]};
    const auto cascades = sunCascades(scene.camera, aspect, toSun, shadow_.shape());
    car_->prepare(frame_, {scene.car, scene.carHidden, scene.carUnseen, scene.carGlow}, scene.camera,
                  daylight_, aspect, scene.shadows, cascades);
    car_->renewPictures(commands, frame_);
    track_->prepare(frame_, {}, scene.camera, daylight_, aspect, scene.shadows, cascades);
    shadow_.begin(commands);
    for (std::size_t i = 0; i < kSunCascades && scene.shadows != SunShadows::None; i++) {
        SunShadow::aim(commands, cascades[i]);
        car_->drawShadow(commands, frame_, cascades[i], i);
        track_->drawShadow(commands, frame_, cascades[i], i);
    }
    shadow_.end(commands);

    transition(commands, samples_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kSamplesBefore, kColourTarget);
    transition(commands, scene_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kSceneBefore, kColourTarget);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthBefore, kDepthDrawing);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = samples_.view();
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
    colour.resolveImageView = scene_.view();
    colour.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    // The sky covers whatever the car and the track don't
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkRenderingAttachmentInfo depthTarget{};
    depthTarget.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthTarget.imageView = depth_.view();
    depthTarget.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depthTarget.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthTarget.clearValue.depthStencil.depth = depth::kFarthest;
    beginRendering(commands, size, colour, &depthTarget);
    // The nearest first, so that less is drawn only to be covered
    car_->drawSolid(commands, frame_);
    track_->drawSolid(commands, frame_);
    sky_.draw(commands, scene.camera, daylight_, aspect);
    if (scene.carFootprint)
        contactShadow_.draw(commands, *scene.carFootprint, scene.camera, aspect);
    track_->drawSeeThrough(commands, frame_);
    car_->drawSeeThrough(commands, frame_);
    vkCmdEndRendering(commands);
    transition(commands, scene_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

void Renderer::drawPicture(VkCommandBuffer commands, const Swapchain::Image& target) {
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, extent(), colour, nullptr);
    toneMap_.draw(commands, daylight_.exposure, glass_.pictureSet(frame_), overlay_.set());
    vkCmdEndRendering(commands);
}

} // namespace lcd
