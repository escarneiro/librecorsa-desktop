#include "render/renderer.hpp"

#include "render/barrier.hpp"
#include "render/depth.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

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
constexpr ImageUse kDepthBefore{VK_IMAGE_LAYOUT_UNDEFINED,
                                kDepthStages | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
/// The one of a single sample
constexpr ImageUse kDepthOnceBefore{
    VK_IMAGE_LAYOUT_UNDEFINED,
    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_NONE};
constexpr ImageUse kDepthDrawing{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};

/// Depths, too, become one for each pixel where colours are written
constexpr ImageUse kDepthResolving{
    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};

/// Read by the clouds, too, in compute shaders
constexpr ImageUse kDepthReading{
    kShaderRead.layout, kShaderRead.stage | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kShaderRead.access};

/// A camera that went farther than this between two frames was put elsewhere (m)
constexpr float kCameraCut = 12.0F;
/// The ground is blurred over this share of its way, as a film camera's shutter is open half the time
constexpr float kShutter = 0.5F;

VkSemaphoreSubmitInfo atColourOutput(VkSemaphore semaphore) {
    VkSemaphoreSubmitInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    info.semaphore = semaphore;
    info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    return info;
}

/// What the player's car is on the card with, if others are of its model
const CarLevels* sharedLevels(std::span<const ShownFieldCar> field) {
    // Not by a ghost, which is never drawn plainer
    const auto shared = std::ranges::find_if(field, [](const ShownFieldCar& shown) {
        return shown.model == nullptr && !shown.levels.meshes.empty();
    });
    return shared == field.end() ? nullptr : &shared->levels;
}

} // namespace

Renderer::Renderer(VkInstance instance, VkSurfaceKHR surface, const ShownCar& car,
                   const ShownCircuit& circuit, std::span<const ShownFieldCar> field)
    : device_(instance, surface), swapchain_(std::in_place, device_, surface),
      colourFormat_(swapchain_->format()),
      samples_(device_, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
               sceneSamples(plan_.multisampled)),
      depth_(device_, depth::kFormat,
             VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
             VK_IMAGE_ASPECT_DEPTH_BIT, sceneSamples(plan_.multisampled)),
      depthOnce_(device_, depth::kFormat,
                 VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT),
      scene_(device_, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
             VK_IMAGE_ASPECT_COLOR_BIT),
      graded_(device_, kGradedFormat,
              VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
              VK_IMAGE_ASPECT_COLOR_BIT),
      daylight_(skyLight(moment_)), atmosphere_(device_), environment_(device_, atmosphere_),
      shadow_(device_), sky_(device_, atmosphere_, samples_.samples()),
      clouds_(device_, atmosphere_, kFramesInFlight), contactShadow_(device_, samples_.samples()),
      flares_(device_, samples_.samples()), particles_(device_, kFramesInFlight, samples_.samples()),
      fumes_(device_, kFramesInFlight, samples_.samples()),
      rain_(device_, kFramesInFlight, samples_.samples()),
      spray_(device_, kFramesInFlight, samples_.samples()),
      racingLine_(device_, kFramesInFlight, samples_.samples()), glassWater_(device_, kFramesInFlight),
      reflections_(device_), surfaces_(device_),
      road_(std::make_unique<RoadSurface>(device_, circuit.road, kFramesInFlight)),
      car_(std::make_unique<ModelView>(device_, around(*road_), partsOf(car.model, sharedLevels(field)),
                                       kFramesInFlight, plan_.multisampled, false)),
      track_(std::make_unique<ModelView>(device_, around(*road_), partsOf(circuit.model), kFramesInFlight,
                                         plan_.multisampled, true)),
      crowd_(std::make_unique<CrowdView>(device_, circuit.crowd, kFramesInFlight, samples_.samples(),
                                         track_->frameLayout())),
      crowdStandIns_(circuit.crowd.standIns),
      mirrorGlass_(car.mirrors.live()
                       ? std::make_unique<MirrorGlass>(device_, car.mirrors, samples_.samples())
                       : nullptr),
      mirrorStrip_(device_), glass_(device_, kFramesInFlight), overlay_(device_), bloom_(device_),
      occlusion_(device_), toneMap_(device_),
      picture_(device_, colourFormat_, glass_.pictureLayout(), overlay_.layout()),
      timers_{GpuTimer(device_), GpuTimer(device_)} {
    car_->setPaint(car.paint);
    glassWater_.setGlass(car.glass, car.wipers);
    if (device_.blendsThrough())
        airHaze_.emplace(device_, atmosphere_);
    field_ = fieldOf(field, *car_, *track_, *road_);
    sceneries_ = sceneriesOf(circuit.sceneries, *track_, *road_);
    setCircuitTiles(circuit);
    setGraphics(plan_);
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

std::unique_ptr<CarField> Renderer::fieldOf(std::span<const ShownFieldCar> field, const ModelView& car,
                                            const ModelView& circuit, const RoadSurface& road) const {
    if (field.empty())
        return nullptr;
    std::vector<CarField::Kind> kinds;
    for (const ShownFieldCar& shown : field) {
        CarField::Kind& kind = kinds.emplace_back();
        kind.model = shown.model != nullptr
                         ? partsOf(*shown.model, shown.levels.meshes.empty() ? nullptr : &shown.levels)
                         : car.parts();
        for (const LiveryPaint* paint : shown.paints)
            kind.paints.push_back(std::make_unique<ModelParts::Paint>(device_, *kind.model, *paint));
    }
    return std::make_unique<CarField>(device_, around(road), std::move(kinds), circuit, kFramesInFlight,
                                      plan_.multisampled);
}

void Renderer::setCircuitTiles(const ShownCircuit& circuit) {
    circuitTiles_ = circuitTiles(circuit.model);
    circuitLevels_ = {};
    sceneryBlends_ = std::ranges::any_of(circuit.sceneries, &Scenery::blends);
}

std::vector<std::unique_ptr<SceneryView>> Renderer::sceneriesOf(std::span<const Scenery> sceneries,
                                                                const ModelView& circuit,
                                                                const RoadSurface& road) const {
    std::vector<std::unique_ptr<SceneryView>> out;
    for (const Scenery& scenery : sceneries)
        out.push_back(std::make_unique<SceneryView>(device_, around(road), partsOf(scenery.model), scenery,
                                                    circuit, kFramesInFlight, plan_.multisampled));
    return out;
}

void Renderer::setModels(const ShownCar& car, const ShownCircuit& circuit, std::span<const ShownFieldCar> field) {
    auto nextRoad = std::make_unique<RoadSurface>(device_, circuit.road, kFramesInFlight);
    const auto view = [&](std::shared_ptr<ModelParts> parts, bool aside) {
        return std::make_unique<ModelView>(device_, around(*nextRoad), std::move(parts), kFramesInFlight,
                                           plan_.multisampled, aside);
    };
    auto nextCar = view(partsOf(car.model, sharedLevels(field)), false);
    nextCar->setPaint(car.paint);
    auto nextTrack = view(partsOf(circuit.model), true);
    auto nextField = fieldOf(field, *nextCar, *nextTrack, *nextRoad);
    auto nextSceneries = sceneriesOf(circuit.sceneries, *nextTrack, *nextRoad);
    auto nextCrowd = std::make_unique<CrowdView>(device_, circuit.crowd, kFramesInFlight,
                                                 sceneSamples(plan_.multisampled), nextTrack->frameLayout());
    auto nextGlass = car.mirrors.live() ? std::make_unique<MirrorGlass>(device_, car.mirrors,
                                                                        sceneSamples(plan_.multisampled))
                                        : nullptr;
    // The frames in flight may still read the old ones
    device_.waitIdle();
    glassWater_.setGlass(car.glass, car.wipers);
    field_ = std::move(nextField);
    sceneries_ = std::move(nextSceneries);
    setCircuitTiles(circuit);
    car_ = std::move(nextCar);
    crowd_ = std::move(nextCrowd);
    crowdStandIns_ = circuit.crowd.standIns;
    track_ = std::move(nextTrack);
    mirrorGlass_ = std::move(nextGlass);
    glassDrawn_ = stripDrawn_ = false;
    // Which they read
    road_ = std::move(nextRoad);
    pace_.startOver();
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

void Renderer::setGraphics(const GraphicsPlan& plan) {
    wanted_ = plan;
    wanted_.airHaze = plan.airHaze && airHaze_;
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
    if (!stale_ && windowSize.width == madeFor_.width && windowSize.height == madeFor_.height) {
        if (wanted_.multisampled != plan_.multisampled || wanted_.scale != plan_.scale ||
            wanted_.glows != plan_.glows || wanted_.occlusionSamples != plan_.occlusionSamples ||
            wanted_.airHaze != plan_.airHaze || wanted_.clouds != plan_.clouds ||
            wanted_.glassWater != plan_.glassWater) {
            // The frames in flight still use the old images
            device_.waitIdle();
            remakeScene();
        }
        plan_ = wanted_;
        return true;
    }
    stale_ = !swapchain_->create(windowSize);
    if (stale_)
        return false;
    // Making the swapchain waited for the card, so the old images are free
    overlay_.resize(swapchain_->extent());
    remakeScene();
    madeFor_ = windowSize;
    return true;
}

void Renderer::remakeScene() {
    plan_ = wanted_;
    const VkSampleCountFlagBits samples = sceneSamples(plan_.multisampled);
    if (samples != depth_.samples()) {
        samples_.setSamples(samples);
        depth_.setSamples(samples);
        sky_.setSamples(samples);
        contactShadow_.setSamples(samples);
        flares_.setSamples(samples);
        particles_.setSamples(samples);
        fumes_.setSamples(samples);
        rain_.setSamples(samples);
        spray_.setSamples(samples);
        racingLine_.setSamples(samples);
        car_->setMultisampled(plan_.multisampled);
        track_->setMultisampled(plan_.multisampled);
        if (field_)
            field_->setMultisampled(plan_.multisampled);
        for (const auto& scenery : sceneries_)
            scenery->setMultisampled(plan_.multisampled);
        crowd_->setSamples(samples, track_->frameLayout());
        if (mirrorGlass_)
            mirrorGlass_->setSamples(samples);
    }
    const auto side = [&](std::uint32_t window) {
        const auto most = static_cast<double>(device_.largestImage());
        return static_cast<std::uint32_t>(std::clamp(std::round(window * plan_.scale), 1.0, most));
    };
    const VkExtent2D size{side(extent().width), side(extent().height)};
    if (plan_.multisampled)
        samples_.resize(size);
    depth_.resize(size);
    if (scene_.resize(size)) {
        graded_.resize(size);
        picture_.read(graded_);
        glass_.read(graded_);
    }
    ToneMap::Pictures pictures{scene_.view()};
    if (plan_.glows) {
        bloom_.read(scene_);
        pictures.glow = bloom_.view();
    }
    // Also read by the water on the glass, whenever it rains
    if (plan_.multisampled)
        depthOnce_.resize(size);
    if (plan_.airHaze)
        airHaze_->read(depths());
    clouds_.read(depths(), plan_.clouds);
    if (plan_.occlusionSamples > 0) {
        occlusion_.read(depths());
        pictures.creases = occlusion_.view();
        pictures.depths = depths().view();
    }
    toneMap_.read(pictures);
    glassWater_.setDetail(plan_.glassWater);
    glassWater_.read(scene_);
}

bool Renderer::drawFrame(const SceneState& scene) {
    if (!swapchain_ || stale_)
        return false;

    const Frame& frame = frames_[frame_];
    check(vkWaitForFences(device_.handle(), 1, &frame.done, VK_TRUE, kForever), "vkWaitForFences");
    GpuTimer& timer = timers_[frame_];
    if (const auto ms = timer.milliseconds())
        gpuMs_ = ms;
    if (pictures_)
        pictures_->give(frame_, onPicture);
    if (scene.keep && (!pictures_ || pictures_->size().width != scene.keep->width ||
                       pictures_->size().height != scene.keep->height)) {
        finishPictures();
        if (!pictures_)
            pictures_ = std::make_unique<PictureTaker>(device_, kFramesInFlight);
        pictures_->resize(*scene.keep);
    }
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
    framesDrawn_++;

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

void Renderer::finishPictures() {
    device_.waitIdle();
    // The next frame's place is the oldest's
    for (std::size_t i = 0; pictures_ && i < kFramesInFlight; i++)
        pictures_->give((frame_ + i) % kFramesInFlight, onPicture);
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

    moment_ = scene.sky;
    daylight_ = skyLight(moment_, plan_.airHaze);
    clouds_.prepare(frame_, scene.clouds, moment_, scene.camera);
    sky_.show(moment_, daylight_.sky, scene.clouds.clock, plan_.physicalSky, clouds_.shown());
    adaptEye(scene);
    drawScene(commands, scene);
    drawEffects(commands, scene);
    drawGraded(commands, scene);
    if (scene.keep)
        pictures_->take(commands, frame_, graded_);
    glass_.prepare(frame_, panes_, static_cast<float>(blur_ * plan_.scale));
    glass_.draw(commands, frame_);
    transition(commands, target.image, VK_IMAGE_ASPECT_COLOR_BIT, unused, kColourTarget);
    overlay_.beginReading(commands);
    drawPicture(commands, target);
    overlay_.endReading(commands);
    transition(commands, target.image, VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, presenting);
    timer.end(commands);
    check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
}

std::array<float, 2> Renderer::groundBlur(const Camera& camera) {
    const Vec3 now = camera.position;
    const Vec3 before = std::exchange(cameraBefore_, now).value_or(now);
    const float x = now[0] - before[0];
    const float z = now[2] - before[2];
    if (!plan_.groundBlur || x * x + z * z >= kCameraCut * kCameraCut)
        return {};
    return {x * kShutter, z * kShutter};
}

void Renderer::drawScene(VkCommandBuffer commands, const SceneState& scene) {
    const VkExtent2D size = sceneExtent();
    const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
    const std::array<float, 4>& light = daylight_.light.toSun;
    const Vec3 toSun{light[0], light[1], light[2]};
    if (renewal_.due(moment_, scene.seconds, plan_.physicalSky))
        environment_.renew(commands, moment_, daylight_, plan_.physicalSky);
    const auto cascades = sunCascades(scene.camera, aspect, toSun, shadow_.shape());
    const WetRoad water(scene.water);
    road_->setRubber(scene.rubber);
    road_->advance(commands, frame_, plan_.groundDetail, scene.seconds,
                   scene.rolling ? &*scene.rolling : nullptr, water);
    rings_.advance(scene.seconds, water.rain);
    std::vector<RoadLamp> roadLamps;
    std::vector<RoadBeam> roadBeams;
    const Vec3& at = scene.camera.position;
    const Vector3 eye{at[0], at[1], at[2]};
    if (water.mirrorsLamps()) {
        roadLamps = pickRoadLamps(scene.roadLamps, eye, plan_.water);
        roadBeams = pickRoadBeams(scene.roadBeams, eye, plan_.water, nightShare(moment_.elevation));
    }
    const ModelView::Scene drawn{scene.camera,
                                 daylight_.light,
                                 aspect,
                                 static_cast<float>(size.height),
                                 plan_.shadows,
                                 cascades,
                                 plan_.groundDetail,
                                 groundBlur(scene.camera),
                                 plan_.carFinishes,
                                 scene.carGrime,
                                 scene.headlamps,
                                 {water, plan_.water, rings_.now(), roadLamps, roadBeams}};
    nowMs_ += scene.seconds * 1000.0;
    pace_.setRate(plan_.reflections);
    std::optional<VkDescriptorImageInfo> reflects;
    // The first are drawn whole, before the car
    if (plan_.reflections != ReflectionPace::Rate::Off)
        reflects = reflections_.reflected();
    car_->prepare(frame_,
                  {scene.car, scene.carHidden, scene.carUnseen, scene.carGlow, scene.carShares,
                   scene.carTyres, scene.carMaterials, reflects},
                  drawn);
    car_->parts()->renewPictures(commands, frame_);
    ModelView::Shown circuit;
    const std::vector<RoadBeam> othersBeams =
        nearestBeams(std::span(scene.roadBeams).subspan(std::min(scene.ownBeams, scene.roadBeams.size())),
                     eye, plan_.othersBeams);
    circuit.beams = othersBeams;
    othersBeamsShown_ = othersBeams.size();
    circuit.beamsShaped = plan_.othersBeamsShaped;
    if (reflects) {
        const Vec3 car{static_cast<float>(scene.carPlace[0]), static_cast<float>(scene.carPlace[1]),
                       static_cast<float>(scene.carPlace[2])};
        circuit.mirrored = {*reflects, CarReflections::camera(0, car).position};
    }
    circuitHidden_.clear();
    if (plan_.crowd != CrowdDetail::None)
        circuitHidden_ = crowdStandIns_;
    if (!circuitTiles_.empty()) {
        // As the web's THREE.LOD, from the camera: the shadows and the pictures aside keep the view's pick
        circuitLevels_.pick(circuitTiles_.tiles,
                            {static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2])},
                            sceneryBlends_ ? plan_.treesReach : 1.0);
        hiddenByTiles(circuitTiles_, circuitLevels_, circuitHidden_);
    }
    circuit.hidden = circuitHidden_;
    track_->prepare(frame_, circuit, drawn);
    if (field_)
        field_->prepare(frame_, scene.others, drawn, plan_.farCarPixels, reflects);
    for (const auto& scenery : sceneries_)
        scenery->prepare(frame_, drawn, plan_.trees, plan_.treesReach, plan_.cityReach);
    crowd_->prepare(
        frame_,
        {.seconds = scene.frozen ? 0.0 : scene.seconds,
         .detail = plan_.crowd,
         .car = scene.carPlace,
         .flashes = scene.crowdFlashes ? smoothStep(nightShare(moment_.elevation), 0.4, 0.9) : 0.0},
        scene.camera);
    particles_.prepare(frame_, scene.particles, scene.fumes, scene.fumesBody);
    fumes_.prepare(frame_, scene.fumes, scene.fumesBody);
    prepareWater(scene, size);
    racingLine_.prepare(frame_, scene.racingLine, scene.pitMarks, scene.roadEdges);
    glassWater_.prepare(frame_, scene.glassWater, scene.glassBody, scene.camera, dayLevel(moment_));
    if (glassWater_.shown())
        glassWater_.drawMap(commands);
    shadow_.begin(commands);
    for (std::size_t i = 0; i < kSunCascades && plan_.shadows != SunShadows::None; i++) {
        SunShadow::aim(commands, cascades[i]);
        car_->drawShadow(commands, frame_, cascades[i], i);
        if (field_)
            field_->drawShadow(commands, i);
        track_->drawShadow(commands, frame_, cascades[i], i);
        for (const auto& scenery : sceneries_)
            scenery->drawShadow(commands, i);
    }
    shadow_.end(commands);
    drawReflections(commands, scene, drawn);
    drawMirrors(commands, scene, drawn);
    clouds_.drawFromSun(commands);

    if (plan_.multisampled)
        transition(commands, samples_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kSamplesBefore, kColourTarget);
    transition(commands, scene_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kSceneBefore, kColourTarget);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthBefore, kDepthDrawing);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = scene_.view();
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    // The sky covers whatever the car and the track don't
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (plan_.multisampled) {
        colour.imageView = samples_.view();
        colour.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        colour.resolveImageView = scene_.view();
        colour.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colour.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    VkRenderingAttachmentInfo depthTarget{};
    depthTarget.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthTarget.imageView = depth_.view();
    depthTarget.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depthTarget.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthTarget.clearValue.depthStencil.depth = depth::kFarthest;
    const bool depthsRead = readsDepths();
    if (depthsRead && plan_.multisampled) {
        transition(commands, depthOnce_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthOnceBefore,
                   kDepthResolving);
        // Every card can do this one
        depthTarget.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
        depthTarget.resolveImageView = depthOnce_.view();
        depthTarget.resolveImageLayout = kDepthResolving.layout;
    } else if (depthsRead) {
        depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    beginRendering(commands, size, colour, &depthTarget);
    // The nearest first, so that less is drawn only to be covered
    car_->drawSolid(commands, frame_);
    if (mirrorGlass_ && scene.mirrors.body)
        mirrorGlass_->draw(commands, scene.camera.viewProjection(aspect), *scene.mirrors.body);
    if (field_)
        field_->drawSolid(commands);
    track_->drawSolid(commands, frame_);
    for (const auto& scenery : sceneries_)
        scenery->draw(commands);
    crowd_->draw(commands, track_->frameSet(frame_));
    const Particles::View particlesSeen{scene.camera, aspect, daylight_.light, moment_};
    particles_.drawChunks(commands, Particles::Into::Scene, particlesSeen);
    sky_.draw(commands, scene.camera, aspect);
    particles_.drawMarks(commands, Particles::Into::Scene, particlesSeen);
    if (scene.carFootprint)
        contactShadow_.draw(commands, ContactShadow::Of::Car, *scene.carFootprint, scene.camera, aspect);
    for (const Footprint& other : scene.othersFootprints)
        contactShadow_.draw(commands, ContactShadow::Of::Car, other, scene.camera, aspect);
    for (const Footprint& tyre : scene.tyreFootprints)
        contactShadow_.draw(commands, ContactShadow::Of::Tyre, tyre, scene.camera, aspect);
    track_->drawSeeThrough(commands, frame_);
    if (field_)
        field_->drawSeeThrough(commands);
    car_->drawSeeThrough(commands, frame_);
    racingLine_.draw(commands, scene.camera, aspect, scene.racingLineOpacity, daylight_.light.haze);
    spray_.draw(commands);
    rain_.drawBeams(commands, scene.camera, aspect, daylight_.light.haze[3]);
    fumes_.draw(commands, false, scene.camera, aspect);
    particles_.drawPuffs(commands, Particles::Into::Scene, particlesSeen);
    flares_.draw(commands, scene.flares, scene.camera, aspect);
    rain_.drawStreaks(commands);
    vkCmdEndRendering(commands);
    transition(commands, scene_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
    if (depthsRead)
        transition(commands, depths().image(), VK_IMAGE_ASPECT_DEPTH_BIT,
                   plan_.multisampled ? kDepthResolving : kDepthDrawing, kDepthReading);
    clouds_.drawShade(commands, scene_);
    if (plan_.airHaze)
        airHaze_->draw(commands, scene_, scene.camera, hazeLook(moment_, scene.camera.position[1]));
    clouds_.draw(commands, scene_);
    // Over everything else that is outside
    if (glassWater_.shown())
        glassWater_.draw(commands, scene_, depths());
}

void Renderer::prepareWater(const SceneState& scene, VkExtent2D size) {
    FallingRain::Shown shown{.scene = {}, .most = plan_.streaks, .beamCars = plan_.beamCars};
    RainScene& rain = shown.scene;
    rain.rain = moment_.rain;
    rain.spray = scene.sprayAhead;
    rain.windX = scene.wind[0];
    rain.windZ = scene.wind[1];
    rain.day = dayLevel(moment_);
    rain.toSun = sunPlace(moment_);
    rain.sun = sunOnRain(moment_);
    rain.beams = scene.roadBeams;
    if (scene.cabin)
        rain.dry = {*scene.cabin, scene.toCabin};
    rain_.prepare(frame_, scene.frozen ? 0.0 : scene.seconds, shown, scene.camera, size);
    const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
    spray_.prepare(frame_, scene.spray,
                   sprayFrame(rain, scene.camera, aspect, daylight_.light, plan_.groundDetail));
}

void Renderer::drawReflections(VkCommandBuffer commands, const SceneState& scene,
                               const ModelView::Scene& drawn) {
    if (scene.frozen && pace_.ready())
        return;
    const ReflectionPace::Step step = pace_.next(nowMs_, scene.carPlace);
    const Vec3 car{static_cast<float>(scene.carPlace[0]), static_cast<float>(scene.carPlace[1]),
                   static_cast<float>(scene.carPlace[2])};
    for (int i = step.side; i < step.side + step.sides; i++) {
        const auto side = static_cast<std::uint32_t>(i);
        const Camera camera = CarReflections::camera(side, car);
        const ModelView::Scene seen{camera,
                                    drawn.daylight,
                                    1.0F,
                                    static_cast<float>(reflections_.size()),
                                    drawn.shadows,
                                    drawn.cascades,
                                    drawn.groundDetail,
                                    drawn.groundBlur,
                                    drawn.carFinishes,
                                    {},
                                    {},
                                    drawn.wet};
        track_->prepareAside(frame_, side, seen);
        if (field_)
            field_->prepareAside(side, seen);
        for (const auto& scenery : sceneries_)
            scenery->prepareAside(side, seen);
        reflections_.beginSide(commands, side);
        if (field_)
            field_->drawAsideSolid(commands, side);
        track_->drawAsideSolid(commands, frame_, side);
        for (const auto& scenery : sceneries_)
            scenery->drawAside(commands, side);
        sky_.drawReflected(commands, camera);
        track_->drawAsideSeeThrough(commands, frame_, side);
        if (field_)
            field_->drawAsideSeeThrough(commands, side);
        reflections_.endSide(commands, side);
    }
    if (step.blurs)
        reflections_.blur(commands);
}

void Renderer::drawMirrors(VkCommandBuffer commands, const SceneState& scene, const ModelView::Scene& drawn) {
    const bool due = mirrorClock_.next(scene.seconds * 1000.0);
    const bool glass = mirrorGlass_ && scene.mirrors.body;
    // In the first frame that shows them in any case
    if (glass && (due || !glassDrawn_))
        drawBehind(commands, mirrorGlass_->behind(), mirrorGlass_->camera(*scene.mirrors.body),
                   ModelView::kMirrorsAside, drawn);
    glassDrawn_ = glass;
    const bool strip = scene.mirrors.strip.has_value();
    if (strip && (due || !stripDrawn_))
        drawBehind(commands, mirrorStrip_.behind(), MirrorStrip::camera(scene.mirrors.strip->car),
                   ModelView::kStripAside, drawn);
    stripDrawn_ = strip;
}

void Renderer::drawBehind(VkCommandBuffer commands, const RearView& view, const RearCamera& from,
                          std::uint32_t picture, const ModelView::Scene& drawn) {
    const ModelView::Scene seen{from.camera,
                                drawn.daylight,
                                from.aspect,
                                static_cast<float>(view.picture().extent().height),
                                drawn.shadows,
                                drawn.cascades,
                                drawn.groundDetail,
                                drawn.groundBlur,
                                drawn.carFinishes,
                                {},
                                {},
                                drawn.wet};
    track_->prepareAside(frame_, picture, seen);
    if (field_)
        field_->prepareAside(picture, seen);
    for (const auto& scenery : sceneries_)
        scenery->prepareAside(picture, seen);
    view.begin(commands);
    if (field_)
        field_->drawAsideSolid(commands, picture);
    track_->drawAsideSolid(commands, frame_, picture);
    for (const auto& scenery : sceneries_)
        scenery->drawAside(commands, picture);
    const Particles::View particlesSeen{from.camera, from.aspect, daylight_.light, moment_};
    particles_.drawChunks(commands, Particles::Into::Mirror, particlesSeen);
    sky_.drawBehind(commands, from.camera, from.aspect);
    particles_.drawMarks(commands, Particles::Into::Mirror, particlesSeen);
    track_->drawAsideSeeThrough(commands, frame_, picture);
    if (field_)
        field_->drawAsideSeeThrough(commands, picture);
    fumes_.draw(commands, true, from.camera, from.aspect);
    particles_.drawPuffs(commands, Particles::Into::Mirror, particlesSeen);
    view.end(commands);
}

void Renderer::adaptEye(const SceneState& scene) {
    const Vec3& back = scene.camera.axes.back;
    const SunGlare::Direction view{-double{back[0]}, -double{back[1]}, -double{back[2]}};
    // Not the moon
    const std::array<float, 4>& sun = daylight_.sky.toSun;
    const SunGlare::Direction toSun{sun[0], sun[1], sun[2]};
    glare_.advance(scene.seconds,
                   SunGlare::dazzling(view, toSun, moment_.elevation, moment_.cloud, moment_.rain));
}

void Renderer::drawEffects(VkCommandBuffer commands, const SceneState& scene) {
    if (plan_.glows)
        bloom_.draw(commands, static_cast<float>(glare_.glowsFrom()));
    if (plan_.occlusionSamples > 0)
        occlusion_.draw(commands, scene.camera, plan_.occlusionSamples);
}

void Renderer::drawGraded(VkCommandBuffer commands, const SceneState& scene) {
    transition(commands, graded_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kSceneBefore, kColourTarget);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = graded_.view();
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, sceneExtent(), colour, nullptr);
    const float exposure = static_cast<float>(daylight_.light.exposure * glare_.exposure()) * scene.exposure;
    toneMap_.draw(commands,
                  {exposure, sharpensLater() ? 0.0F : plan_.sharpness, !plan_.multisampled, plan_.glows,
                   plan_.occlusionSamples > 0, scene.speedBlur, scene.darkening, colourLook(moment_)});
    if (scene.mirrors.strip) {
        // From the window's pixels to the scene's
        MirrorStrip::Place place = scene.mirrors.strip->place;
        const float across = static_cast<float>(sceneExtent().width) / static_cast<float>(extent().width);
        const float down = static_cast<float>(sceneExtent().height) / static_cast<float>(extent().height);
        place.x *= across;
        place.width *= across;
        place.y *= down;
        place.height *= down;
        place.unit *= across;
        mirrorStrip_.draw(commands, place, exposure);
    }
    vkCmdEndRendering(commands);
    transition(commands, graded_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

void Renderer::setCrowd(const Crowd& crowd) {
    auto next = std::make_unique<CrowdView>(device_, crowd, kFramesInFlight, sceneSamples(plan_.multisampled),
                                            track_->frameLayout());
    device_.waitIdle();
    crowd_ = std::move(next);
    crowdStandIns_ = crowd.standIns;
}

bool Renderer::sharpensLater() const {
    return plan_.edgeAdaptive && plan_.scale < 1.0;
}

void Renderer::drawPicture(VkCommandBuffer commands, const Swapchain::Image& target) {
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, extent(), colour, nullptr);
    picture_.draw(commands, sharpensLater(), plan_.sharpness, glass_.pictureSet(frame_), overlay_.set());
    vkCmdEndRendering(commands);
}

} // namespace lcd
