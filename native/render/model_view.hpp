#pragma once

#include "content/car_lamps.hpp"
#include "content/car_livery.hpp"
#include "content/car_mirrors.hpp"
#include "content/car_wheels.hpp"
#include "content/headlamps.hpp"
#include "content/model.hpp"
#include "content/tyre_seating.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/descriptors.hpp"
#include "render/environment.hpp"
#include "render/model_parts.hpp"
#include "render/pipeline.hpp"
#include "render/road_beams.hpp"
#include "render/road_surface.hpp"
#include "render/sun_shadow.hpp"
#include "render/surface_maps.hpp"
#include "render/wet_road.hpp"
#include "render/windscreen_look.hpp"

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

/// The dirt and the rain on a car (sim/car_grime)
struct Grime {
    /// 0 to 1
    float dirt = 0.0F;
    /// A place's height over the ground under the car is the first three times it, and the last added
    std::array<float, 4> ground{0.0F, 1.0F, 0.0F, 0.0F};
    /// 0 to 1, and how fast it drives, 1 where the air leaves no drops
    float wet = 0.0F;
    float fast = 0.0F;
    DryCabin dry{};
};

/// What a wet road shows in a frame
struct WetRoadLook {
    WetRoad road{};
    WaterDetail detail = WaterDetail::Full;
    /// RingClock
    double rings = 0.0;
    /// At most kMostRoadLamps and kMostRoadBeams
    std::span<const RoadLamp> lamps{};
    std::span<const RoadBeam> beams{};
};

/// A model on the card, ready to draw
class ModelView {
public:
    /// What its shaders read besides its own; all of it has to last as long as this
    struct Around {
        /// What it reflects
        const Environment& environment;
        /// The sun's, on this and thrown by it
        const SunShadow& shadow;
        const SurfaceMaps& surfaces;
        /// The road's own, for the materials that are the road
        const RoadSurface& road;
    };
    /// @param framesInFlight how many frames may be drawing at once
    /// @param multisampled whether the scene it is drawn to has several samples for each pixel
    /// @param aside whether it is also drawn to other pictures than the scene (kAside)
    ModelView(const Device& device, const Around& around, std::shared_ptr<ModelParts> parts,
              std::size_t framesInFlight, bool multisampled, bool aside);

    /// Those: the sides of what the car reflects (car_reflections.hpp), and then what its mirrors and the
    /// HUD's show. They have one sample for each pixel.
    static constexpr std::uint32_t kSidesAside = 6;
    static constexpr std::uint32_t kMirrorsAside = kSidesAside;
    static constexpr std::uint32_t kStripAside = kSidesAside + 1;
    static constexpr std::uint32_t kAside = kSidesAside + 2;

    static constexpr std::size_t kHeadlamps = 2;

    /// Set 0 of its shaders (model.glsl) in the frame prepared last, for others that are drawn into the scene
    /// in the same light, and its layout
    VkDescriptorSet frameSet(std::size_t frame) const { return scene_.sets[frame]; }
    VkDescriptorSetLayout frameLayout() const { return frameLayout_; }
    /// What it draws, for others that show the same model
    const std::shared_ptr<ModelParts>& parts() const { return model_; }

    // For others that draw with its shaders, in its pictures: the same layout, sets for another model, how many
    // of what those take, and what a picture is drawn with (once prepared), in the scene or aside
    static VkDescriptorSetLayout makeFrameLayout(Descriptors& descriptors);
    static std::vector<VkDescriptorPoolSize> frameSetSizes(std::uint32_t sets);
    static void writeFrameSet(const Descriptors& descriptors, VkDescriptorSet set, const Around& around,
                              const ModelParts& model, VkBuffer constants, VkBuffer bones);
    VkBuffer constants(std::size_t frame, std::optional<std::uint32_t> aside) const;

    /// The scene now has several samples for each pixel, or one. The card must not be drawing.
    void setMultisampled(bool multisampled);

    /// Another paint on its materials, or its own again. Waits for the card to finish the frames it draws; unchanged if
    /// this throws.
    /// @param paint read for this model
    void setPaint(const LiveryPaint& paint);

    /// What a frame shows
    struct Shown {
        /// From each of the model's nodes to the world, or none to leave them as the model has them
        std::span<const Mat4> nodes;
        /// Of Model::nodes: their own meshes aren't drawn in this frame
        std::span<const std::size_t> hidden;
        /// Nor these, but they throw shadows
        std::span<const std::size_t> unseen;
        /// The parts whose light in this frame isn't their material's own
        std::span<const PartGlow> glowing;
        /// The parts that aren't there whole
        std::span<const PartShare> shares{};
        /// A car's tyres that stand on a road
        std::span<const ShapedPart> tyres{};
        /// The parts with another material than their own
        std::span<const PartMaterial> materials{};
        /// What it reflects in this frame (a samplerCube), if not Around::environment
        std::optional<VkDescriptorImageInfo> reflects{};
        /// What a wet road mirrors of the surroundings of the car, and from where they were seen; none for
        /// the sky alone
        struct Mirrored {
            VkDescriptorImageInfo picture;
            Vec3 from;
        };
        std::optional<Mirrored> mirrored{};
        /// The other cars' beams that light it (nearestBeams), and whether they have a dipped beam's shape
        std::span<const RoadBeam> beams{};
        bool beamsShaped = false;
    };
    /// What a frame is drawn with, the same for all models in it
    struct Scene {
        const Camera& camera;
        const Daylight& daylight;
        float aspect = 1.0F;
        /// The picture's height in pixels
        float pixelsTall = 1.0F;
        SunShadows shadows = SunShadows::Soft;
        /// The sun's shadow maps in this frame
        std::span<const SunCascade, kSunCascades> cascades;
        /// Whether the ground has its scanned detail
        bool groundDetail = true;
        /// How far along x and z the ground's detail is blurred (m); 0 for not at all
        std::array<float, 2> groundBlur{};
        /// Whether a car's surfaces have their detail (CarFinish)
        bool carFinishes = true;
        Grime grime{};
        /// The car's that are on, kHeadlamps at most
        std::span<const LampSpot> headlamps{};
        WetRoadLook wet{};
    };
    /// Before drawing a frame
    /// @param frame which of the frames in flight this is; the card has finished its last one
    void prepare(std::size_t frame, const Shown& shown, const Scene& scene);
    /// What throws shadows, to one of the sun's maps. Between SunShadow::begin and end, aimed at that map
    void drawShadow(VkCommandBuffer commands, std::size_t frame, const SunCascade& map,
                    std::size_t cascade) const;
    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    void drawSolid(VkCommandBuffer commands, std::size_t frame) const;
    /// What can be seen through, once everything solid and the sky are there
    void drawSeeThrough(VkCommandBuffer commands, std::size_t frame) const;

    /// The same for one of the other pictures, after prepare() and before anything of the next one
    /// @param picture up to kAside
    void prepareAside(std::size_t frame, std::uint32_t picture, const Scene& scene);
    void drawAsideSolid(VkCommandBuffer commands, std::size_t frame, std::uint32_t picture) const;
    void drawAsideSeeThrough(VkCommandBuffer commands, std::size_t frame, std::uint32_t picture) const;

private:
    using Part = ModelParts::Part;

    void createDescriptors(std::size_t framesInFlight);
    /// Something that it is drawn to: the scene, or the other pictures
    struct Target {
        bool multisampled = false;
        /// For each frame in flight, all the pictures it may draw
        std::vector<std::unique_ptr<Buffer>> constants;
        std::vector<VkDescriptorSet> sets;
        struct Pipelines {
            std::optional<Pipeline> solid;
            std::optional<Pipeline> cutOut;
            std::optional<Pipeline> seeThrough;
        };
        Pipelines dry;
        Pipelines wet;
        std::vector<Part> solidParts;
        std::vector<Part> seeThroughParts;
        /// Of the picture prepared last: from the world to it, and whether it is a mirror's
        Mat4 toPicture{};
        bool turned = false;
        /// Whether anything in that picture is wet
        bool rainy = false;

        const Pipelines& pipelines() const { return rainy ? wet : dry; }
    };

    VkDescriptorSet texturesOf(std::size_t material) const;
    float shareOf(const Part& part) const;
    std::uint32_t tyreOf(const Part& part) const;
    std::uint32_t materialOf(const Part& part) const;
    void createPipelines(Target& target) const;
    void createShadowPipelines();
    /// Shares the parts out to the solid and the others
    void arrange(Target& target) const;
    /// @param picture in target.constants
    void aim(Target& target, std::size_t picture, const Scene& scene);
    void draw(VkCommandBuffer commands, const Target& target, std::size_t picture, const Pipeline& pipeline,
              const Pipeline* cutOut, const std::vector<Part>& parts) const;

    const Device& device_;
    Around around_;
    std::shared_ptr<ModelParts> model_;
    /// Of the livery it wears; none for the model's own
    std::unique_ptr<ModelParts::Paint> paint_;
    std::vector<std::unique_ptr<Buffer>> bones_;
    VkDescriptorSetLayout frameLayout_ = VK_NULL_HANDLE;
    std::optional<Descriptors> descriptors_;
    Target scene_;
    std::optional<Target> aside_;
    /// What the scene's sets have it reflect, and the wet road mirror
    std::vector<VkImageView> reflects_;
    std::vector<VkImageView> mirrored_;
    /// Where that was seen from in the frame being drawn
    std::optional<Vec3> mirroredFrom_;
    std::vector<RoadBeam> beams_;
    bool beamsShaped_ = false;
    /// For what throws shadows, without holes and with
    std::optional<Pipeline> shadow_;
    std::optional<Pipeline> cutShadow_;

    /// Where the frame being drawn has the model's nodes
    std::vector<Mat4> nodes_;
    std::vector<bool> hidden_;
    std::vector<bool> unseen_;
    // By node and piece
    std::map<std::pair<std::size_t, std::size_t>, double> shares_;
    std::map<std::pair<std::size_t, std::size_t>, std::uint32_t> tyres_;
    std::vector<ShapedPart> shapes_;
    std::map<std::pair<std::size_t, std::size_t>, std::uint32_t> remade_;
    std::map<std::pair<std::size_t, std::size_t>, PartGlow> glow_;
    std::vector<Mat4> boneMatrices_;
};

} // namespace lcd
