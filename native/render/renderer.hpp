#pragma once

#include "render/air_haze.hpp"
#include "render/atmosphere.hpp"
#include "render/attachment.hpp"
#include "render/bloom.hpp"
#include "render/car_field.hpp"
#include "render/car_reflections.hpp"
#include "render/circuit_tiles.hpp"
#include "render/cloud_view.hpp"
#include "render/contact_shadow.hpp"
#include "render/crowd_view.hpp"
#include "render/environment.hpp"
#include "render/falling_rain.hpp"
#include "render/fumes.hpp"
#include "render/glass.hpp"
#include "render/glass_water.hpp"
#include "render/gpu_timer.hpp"
#include "render/graphics_plan.hpp"
#include "render/lamp_flares.hpp"
#include "render/mirror_clock.hpp"
#include "render/mirror_glass.hpp"
#include "render/mirror_strip.hpp"
#include "render/model_view.hpp"
#include "render/occlusion.hpp"
#include "render/overlay.hpp"
#include "render/particles.hpp"
#include "render/picture.hpp"
#include "render/picture_taker.hpp"
#include "render/racing_line.hpp"
#include "render/road_surface.hpp"
#include "render/scenery_view.hpp"
#include "render/sky.hpp"
#include "render/spray.hpp"
#include "render/sun_glare.hpp"
#include "render/sun_shadow.hpp"
#include "render/surface_maps.hpp"
#include "render/swapchain.hpp"
#include "render/tone_map.hpp"
#include "render/wet_road.hpp"
#include "sim/tyre_spray.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// The mirrors that show the road behind in a frame
struct SceneMirrors {
    /// The car's own (CarMirrors): from its model to the world. None while they are out of the picture or
    /// off.
    std::optional<Mat4> body;
    struct Strip {
        /// The car's axes, from its origin on the ground, to the world
        Mat4 car;
        /// In the window's pixels
        MirrorStrip::Place place;
    };
    /// The HUD's
    std::optional<Strip> strip;
};

/// A car to draw, in its livery. Nothing of it is needed once it is on the graphics card.
struct ShownCar {
    const Model& model;
    const LiveryPaint& paint;
    const CarMirrors& mirrors;
    const CarGlass& glass;
    /// Its model has windscreen wipers
    bool wipers;
};

/// A circuit to draw, in the world's coordinates; not needed once it is on the card either
struct ShownCircuit {
    const Model& model;
    const RoadPlan& road;
    const Crowd& crowd;
    std::span<const Scenery> sceneries{};
};

/// The cars besides the player's: of each model once
struct ShownFieldCar {
    /// None for the player's own
    const Model* model;
    const CarLevels& levels;
    std::vector<const LiveryPaint*> paints;
};

/// What the picture shows
struct SceneState {
    Camera camera;
    SkyMoment sky;
    ShownClouds clouds;
    /// From each of the car model's nodes to the world
    std::vector<Mat4> car;
    /// Of those nodes, the ones not drawn, but in shadows: the driver's head, from the driver's eye
    std::vector<std::size_t> carUnseen;
    /// And those that aren't there at all, not even in shadows: another livery's parts
    std::vector<std::size_t> carHidden;
    /// The car's lamps and instruments
    std::vector<PartGlow> carGlow;
    /// Its headlamps' beams, and the glare of its lamps
    std::vector<LampSpot> headlamps;
    std::vector<LampFlare> flares;
    /// What a wet road shows of the lamps around: its lamps' streaks, and the pools of light before headlamps
    std::vector<RoadLamp> roadLamps;
    std::vector<RoadBeam> roadBeams;
    /// How many of those are the car's own, the first ones: `headlamps` are its light
    std::size_t ownBeams = 0;
    RoadWater water;
    /// On the road's racing line, 0 to 1
    double rubber = 0.65;
    /// What the cars ahead throw up from a wet road into the way, 0 to 1
    double sprayAhead = 0.0;
    /// Where the falling rain blows to (m/s), and where a closed car keeps it out, with the way from the
    /// world to the car's axes
    std::array<double, 2> wind{};
    std::optional<CabinRoom> cabin;
    Mat4 toCabin{};
    /// The other cars, and their shadows on the ground
    std::vector<FieldCar> others;
    std::vector<Footprint> othersFootprints;
    /// Its rims' parts that aren't there whole, and its tyres on the road
    std::vector<PartShare> carShares;
    std::vector<ShapedPart> carTyres;
    std::vector<PartMaterial> carMaterials;
    SceneMirrors mirrors;
    /// Where the car stands, and each of its tyres
    std::optional<Footprint> carFootprint;
    std::vector<Footprint> tyreFootprints;
    Grime carGrime;
    /// Its place, around which it reflects the circuit
    std::array<double, 3> carPlace{};
    /// Whether cameras flash in the stands at night
    bool crowdFlashes = false;
    /// Whether nothing moves, as in a pause: what the car reflects then stays, too
    bool frozen = false;
    /// Since the last frame
    double seconds = 0.0;
    /// The car as it leaves rubber and marks on the road, while it is driven
    std::optional<RoadMarks::Car> rolling;
    /// What its tyres threw up and left beside the road; has to last until the frame is drawn
    const CarParticles* particles = nullptr;
    /// The water its tyres threw up, which must last as long
    std::span<const SeenSpray> spray;
    /// The racing line, with its opacity, and the lines along the road's edges, which must last as long
    std::span<const LinePiece> racingLine;
    float racingLineOpacity = 1.0F;
    /// The way into the pit box, and the box; the start's lamps and the marshals' panels
    std::span<const LinePiece> pitMarks;
    std::span<const LinePiece> roadEdges;
    /// The rain on the glass before the driver, which must last as long, and that car's body's place in the
    /// world
    const WindscreenWater* glassWater = nullptr;
    Mat4 glassBody{};
    /// What its exhausts and brakes give off, which must last as long, and its body's place in the world
    const CarFumes* fumes = nullptr;
    Mat4 fumesBody{};
    /// Away from the middle the picture is blurred and darker, as at speed: 0 to 1
    float speedBlur = 0.0F;
    float darkening = 0.0F;
    /// How much brighter than outside, as in a closed cabin
    float exposure = 1.0F;
    /// The picture is also wanted for a video, this large: it comes to `Renderer::onPicture` a little later
    std::optional<VkExtent2D> keep;
};

/// Draws to one window. The window's surface may come and go; what is loaded onto the graphics card stays.
class Renderer {
public:
    Renderer(VkInstance instance, VkSurfaceKHR surface, const ShownCar& car, const ShownCircuit& circuit,
             std::span<const ShownFieldCar> field = {});
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Shows another car and circuit from the next frame. The new ones are loaded onto the card first; the
    /// old ones go once the card has finished with them. Unchanged if this throws.
    void setModels(const ShownCar& car, const ShownCircuit& circuit, std::span<const ShownFieldCar> field = {});
    /// Other people in the circuit's stands from the next frame
    void setCrowd(const Crowd& crowd);
    /// Another livery on the car from the next frame. Unchanged if this throws.
    void setPaint(const LiveryPaint& paint) { car_->setPaint(paint); }
    /// Another picture on the car from the next frame, of the same size
    /// @param texture in the car's Model::textures
    void setCarPicture(std::size_t texture, Image picture) { car_->parts()->setPicture(texture, std::move(picture)); }

    /// How the next frames are drawn. A change in the scene's size or samples waits for the card.
    void setGraphics(const GraphicsPlan& plan);

    /// The window has a new surface
    void attach(VkSurfaceKHR surface);
    /// The window's surface is about to go
    void detach();
    bool attached() const { return swapchain_.has_value(); }

    /// Makes ready to draw for a window of this many pixels. To be called before every frame: the window's
    /// images also need making again for other reasons.
    /// @returns false when there is nothing to draw to: no surface, or one without area
    bool resize(VkExtent2D windowSize);

    /// Draws and presents one frame, with overlay() over it, which has to have been drawn since its version
    /// last changed
    /// @returns false when nothing was shown, as the window changed meanwhile. Start again with resize().
    bool drawFrame(const SceneState& scene);
    /// Frames given to the card so far, also those that the window then didn't show
    std::uint64_t framesDrawn() const { return framesDrawn_; }
    /// Each picture that a frame was to keep, in their order, without the interface
    PictureTaker::Give onPicture;
    /// Waits for those that are still being drawn, and hands them on
    void finishPictures();

    /// The panes of glass that the next frames show, until it is called again
    /// @param blur standard deviation of the blur behind them, in pixels
    void setGlass(std::span<const GlassPane> panes, float blur);

    const Device& device() const { return device_; }
    const Overlay& overlay() const { return overlay_; }
    /// The window's size in pixels
    VkExtent2D extent() const { return overlay_.picture().extent(); }
    /// Rain on the glass before the driver was drawn in the last frame
    bool wetsGlass() const { return glassWater_.shown(); }
    /// Clouds were drawn in the last frame
    bool cloudsShown() const { return clouds_.shown(); }
    /// Pieces of the racing line and of the road's edges in the last frame
    std::size_t linePieces() const { return racingLine_.shown(); }
    /// How many of the other cars the last frame showed: whole, plainer, and as from far away
    std::array<std::size_t, ModelParts::kLevels> othersShown() const {
        return field_ ? field_->shown() : std::array<std::size_t, ModelParts::kLevels>{};
    }
    /// It showed the ghost
    bool ghostShown() const { return field_ && field_->ghostShown(); }
    /// How many of the other cars' beams lit the circuit in the last frame
    std::size_t othersBeamsShown() const { return othersBeamsShown_; }
    /// People in the stands in the last frame
    std::size_t crowdShown() const { return crowd_->shown(); }
    /// Of a circuit's scenery in the last frame: how many trees the picture had, and how many the sun's maps
    std::pair<std::size_t, std::size_t> sceneryShown() const {
        std::pair<std::size_t, std::size_t> out;
        for (const auto& scenery : sceneries_) {
            out.first += scenery->shown();
            out.second += scenery->casting();
        }
        return out;
    }
    /// The scene's
    VkExtent2D sceneExtent() const { return scene_.extent(); }
    /// How long the card took for the latest frame it has finished, if it can tell
    std::optional<double> gpuMilliseconds() const { return gpuMs_; }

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

    ModelView::Around around(const RoadSurface& road) const {
        return {environment_, shadow_, surfaces_, road};
    }
    std::shared_ptr<ModelParts> partsOf(const Model& model, const CarLevels* levels = nullptr) const {
        return std::make_shared<ModelParts>(device_, surfaces_, model, levels);
    }
    /// @returns null without any
    std::vector<std::unique_ptr<SceneryView>>
    sceneriesOf(std::span<const Scenery> sceneries, const ModelView& circuit, const RoadSurface& road) const;
    /// Its own meshes with levels
    void setCircuitTiles(const ShownCircuit& circuit);
    std::unique_ptr<CarField> fieldOf(std::span<const ShownFieldCar> field, const ModelView& car,
                                      const ModelView& circuit, const RoadSurface& road) const;
    void createFrame(Frame& frame) const;
    void destroyFrames();
    /// What depends on the window's size and on the plan
    void remakeScene();
    void record(VkCommandBuffer commands, const Swapchain::Image& target, GpuTimer& timer,
                const SceneState& scene);
    /// How far the ground's detail is blurred in this frame, as the camera has moved since the last
    std::array<float, 2> groundBlur(const Camera& camera);
    void drawScene(VkCommandBuffer commands, const SceneState& scene);
    /// The part of what the car reflects that is due in this frame, after the shadows
    void prepareWater(const SceneState& scene, VkExtent2D size);
    void drawReflections(VkCommandBuffer commands, const SceneState& scene, const ModelView::Scene& drawn);
    /// What the mirrors show, if it is due in this frame, after the shadows
    void drawMirrors(VkCommandBuffer commands, const SceneState& scene, const ModelView::Scene& drawn);
    void drawBehind(VkCommandBuffer commands, const RearView& view, const RearCamera& from,
                    std::uint32_t picture, const ModelView::Scene& drawn);
    /// Whether something reads how far each pixel of the scene is
    bool readsDepths() const {
        return plan_.occlusionSamples > 0 || plan_.airHaze || clouds_.shown() || glassWater_.shown();
    }
    /// The scene's own, of one sample
    const Attachment& depths() const { return plan_.multisampled ? depthOnce_ : depth_; }
    /// The exposure for an eye that looks where this camera does
    void adaptEye(const SceneState& scene);
    /// What tone_map.frag adds to the scene
    void drawEffects(VkCommandBuffer commands, const SceneState& scene);
    void drawGraded(VkCommandBuffer commands, const SceneState& scene);
    /// Sharpened once enlarged along its edges, not before
    bool sharpensLater() const;
    void drawPicture(VkCommandBuffer commands, const Swapchain::Image& target);

    Device device_;
    std::optional<Swapchain> swapchain_;
    VkFormat colourFormat_;
    GraphicsPlan plan_;
    GraphicsPlan wanted_;
    /// The scene with several samples for each pixel, if it is drawn so, and then with one
    Attachment samples_;
    Attachment depth_;
    /// One of those samples, for what reads depths
    Attachment depthOnce_;
    Attachment scene_;
    /// As a screen shows it
    Attachment graded_;
    /// Of the frame
    SkyMoment moment_;
    SkyLight daylight_;
    SkyRenewal renewal_;
    Atmosphere atmosphere_;
    Environment environment_;
    SunShadow shadow_;
    Sky sky_;
    /// If the card can do it
    std::optional<AirHaze> airHaze_;
    CloudView clouds_;
    ContactShadow contactShadow_;
    LampFlares flares_;
    Particles particles_;
    Fumes fumes_;
    FallingRain rain_;
    Spray spray_;
    RacingLineView racingLine_;
    GlassWater glassWater_;
    CarReflections reflections_;
    ReflectionPace pace_;
    /// Of the frames, added up
    double nowMs_ = 0.0;
    SurfaceMaps surfaces_;
    std::unique_ptr<RoadSurface> road_;
    std::unique_ptr<ModelView> car_;
    std::unique_ptr<ModelView> track_;
    /// None while there are no others; it reads what track_ has on the card
    std::unique_ptr<CarField> field_;
    std::vector<std::unique_ptr<SceneryView>> sceneries_;
    std::unique_ptr<CrowdView> crowd_;
    /// Of the circuit's nodes, what stands for people
    std::vector<std::size_t> crowdStandIns_;
    /// The circuit's own meshes with levels, which of them the last frame drew, and what it left out of the
    /// circuit
    CircuitTiles circuitTiles_;
    SceneryPicker circuitLevels_;
    std::vector<std::size_t> circuitHidden_;
    /// Its scenery's levels change copy by copy: the tiles' distances then reach as far as the trees'
    bool sceneryBlends_ = false;
    /// Of a car whose own can show the road behind
    std::unique_ptr<MirrorGlass> mirrorGlass_;
    MirrorStrip mirrorStrip_;
    MirrorClock mirrorClock_;
    // Whether they have something to show yet
    bool glassDrawn_ = false;
    bool stripDrawn_ = false;
    Glass glass_;
    Overlay overlay_;
    Bloom bloom_;
    Occlusion occlusion_;
    ToneMap toneMap_;
    Picture picture_;
    /// Where the camera was in the last frame, for the ground's blur
    std::optional<Vec3> cameraBefore_;
    SunGlare glare_;
    RingClock rings_;
    std::vector<GlassPane> panes_;
    float blur_ = 0.0F;
    /// Made for the first video
    std::unique_ptr<PictureTaker> pictures_;
    std::uint64_t framesDrawn_ = 0;
    std::array<GpuTimer, kFramesInFlight> timers_;
    std::optional<double> gpuMs_;
    std::array<Frame, kFramesInFlight> frames_{};
    std::size_t frame_ = 0;
    /// The window size the swapchain was made for
    VkExtent2D madeFor_{};
    bool stale_ = true;
    std::size_t othersBeamsShown_ = 0;
};

} // namespace lcd
