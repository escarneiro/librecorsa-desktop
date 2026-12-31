#pragma once

#include "render/model_view.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

/// One of the cars besides the player's, in a frame
struct FieldCar {
    /// What it is, and what it wears: in what CarField was made with
    std::size_t kind = 0;
    std::size_t paint = 0;
    /// Where its model's origin is
    Vec3 place{};
    /// From each of its model's nodes to the world
    std::vector<Mat4> nodes;
    /// As ModelView::Shown's
    std::vector<std::size_t> hidden;
    std::vector<PartGlow> glow;
    std::vector<PartShare> shares;
    std::vector<ShapedPart> tyres;
    Grime grime;
    /// It is far enough from the player's car to be drawn plainer (CarLevels::Part::middle)
    bool plainer = false;
    /// How much is seen of one that is only a ghost: whole, clean and without a shadow
    std::optional<float> ghost{};
};

/// Draws the cars besides the player's, which are few models many times: each part once for all the cars that
/// show it in the same paint and as plain (the web's opponent-instanced-pool.ts). In place of the web's far
/// level, which is one mesh in a few colours, its parts are only plainer, and those too small to be seen are
/// left out.
class CarField {
public:
    /// At once, in all
    static constexpr std::size_t kMostCars = 32;

    /// A car's model, and the liveries that some of the cars wear
    struct Kind {
        std::shared_ptr<ModelParts> model;
        std::vector<std::unique_ptr<ModelParts::Paint>> paints;
    };
    /// @param around as ModelView::Around; what it refers to has to last as long as this
    /// @param circuit what is drawn in the same pictures, and lasts as long: they share what a picture is
    /// drawn with
    CarField(const Device& device, const ModelView::Around& around, std::vector<Kind> kinds,
             const ModelView& circuit, std::size_t framesInFlight, bool multisampled);

    /// The scene now has several samples for each pixel, or one. The card must not be drawing.
    void setMultisampled(bool multisampled);

    /// Before drawing a frame, and before the other pictures. Those past kMostCars are left out.
    /// @param farPixels a car shorter than this in a picture is drawn as from far away
    /// @param reflects what the cars reflect (a samplerCube), if not Around::environment
    void prepare(std::size_t frame, std::span<const FieldCar> cars, const ModelView::Scene& scene,
                 double farPixels, const std::optional<VkDescriptorImageInfo>& reflects);
    /// As ModelView's
    void drawShadow(VkCommandBuffer commands, std::size_t cascade) const;
    void drawSolid(VkCommandBuffer commands) const;
    void drawSeeThrough(VkCommandBuffer commands) const;
    void prepareAside(std::uint32_t picture, const ModelView::Scene& scene);
    void drawAsideSolid(VkCommandBuffer commands, std::uint32_t picture) const;
    void drawAsideSeeThrough(VkCommandBuffer commands, std::uint32_t picture) const;

    /// How many cars the scene showed in the last frame, by how plain they were
    const std::array<std::size_t, ModelParts::kLevels>& shown() const { return shown_; }
    /// Whether it showed a ghost
    bool ghostShown() const { return !pictures_[kScene].ghosts.empty(); }

private:
    // The pictures of a frame: the sun's maps, the scene, and those aside
    static constexpr std::size_t kScene = kSunCascades;
    static constexpr std::size_t kFirstAside = kScene + 1;
    static constexpr std::size_t kPictures = kFirstAside + ModelView::kAside;
    /// In `Frame::seen` for each: the cars twice (Group), and the ghosts
    static constexpr std::size_t kGhosts = 2 * kMostCars;
    static constexpr std::size_t kSeenEach = 3 * kMostCars;

    /// Cars of one kind in a picture, in the same paint and as plain
    struct Group {
        std::size_t paint;
        std::size_t level;
        std::uint32_t count;
        // In `seen`: the nearest first, and the farthest first
        std::uint32_t nearFirst;
        std::uint32_t farFirst;
    };
    struct Picture {
        /// By kind
        std::vector<std::vector<Group>> groups;
        bool turned = false;
        /// In `cars_`, the farthest first
        std::vector<std::uint32_t> ghosts;
        Vec3 eye{};
    };
    struct Model {
        Kind kind;
        /// From its origin
        float reach = 0.0F;
        /// How long it is (m)
        float size = 0.0F;
        std::vector<ModelParts::Part> solid;
        std::vector<ModelParts::Part> seeThrough;
        /// For each frame in flight: the scene's, and those aside
        std::vector<VkDescriptorSet> sets;
        std::vector<VkImageView> reflects;
        /// By node and piece, in ModelParts::parts()
        std::map<std::pair<std::size_t, std::size_t>, std::uint32_t> places;
    };
    struct Frame {
        std::unique_ptr<Buffer> cars;
        std::unique_ptr<Buffer> nodes;
        std::unique_ptr<Buffer> states;
        std::unique_ptr<Buffer> tyres;
        std::unique_ptr<Buffer> seen;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };
    struct Pipelines {
        std::optional<Pipeline> solid;
        std::optional<Pipeline> seeThrough;
    };
    /// Dry, and wet
    using Both = std::array<Pipelines, 2>;

    void createSets(const ModelView& circuit, std::size_t framesInFlight);
    void createPipelines(Both& made, bool multisampled) const;
    void createShadowPipelines();
    /// @param finishes whether the cars' surfaces have their detail
    void fill(std::span<const FieldCar> cars, bool finishes);
    /// Which cars a picture shows
    void look(std::size_t picture, const ModelView::Scene& scene);
    void lookFromSun(std::size_t cascade, const SunCascade& map);
    /// @param level of each of cars_, or none where the picture doesn't show it
    void group(std::size_t picture, std::span<const std::optional<std::size_t>> levels, const Vec3& eye);
    void draw(VkCommandBuffer commands, std::size_t picture, const Both& pipelines, bool seeThrough) const;
    void drawGhosts(VkCommandBuffer commands, std::size_t picture, const Both& pipelines) const;
    /// @param ghost by its place in `Picture::ghosts`
    void drawGhost(VkCommandBuffer commands, std::size_t picture, const Both& pipelines,
                   std::size_t ghost) const;
    /// What of a part's look isn't in the pipeline, and which part it is
    static void setPart(VkCommandBuffer commands, const Pipeline& pipeline, const ModelParts& parts,
                        const ModelParts::Part& part, bool turned);
    const Pipeline& bindFor(VkCommandBuffer commands, const Pipeline& pipeline, const Model& model,
                            std::size_t set) const;

    const Device& device_;
    ModelView::Around around_;
    std::vector<Model> models_;
    bool multisampled_;
    std::optional<Descriptors> descriptors_;
    VkDescriptorSetLayout frameLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout fieldLayout_ = VK_NULL_HANDLE;
    std::vector<Frame> frames_;
    Both scene_;
    Both aside_;
    std::optional<Pipeline> shadow_;
    std::optional<Pipeline> cutShadow_;

    // Of the frame being drawn
    std::size_t frame_ = 0;
    struct Seen {
        std::size_t model;
        std::size_t paint;
        Vec3 place;
        bool plainer;
    };
    std::vector<Seen> cars_;
    double farPixels_ = 0.0;
    bool wet_ = false;
    /// In cars_, and where its nodes are, for the order of its parts
    /// Of the ghosts, by their place in `cars_`
    std::map<std::uint32_t, std::vector<Mat4>> ghostNodes_;
    std::array<Picture, kPictures> pictures_;
    std::array<std::size_t, ModelParts::kLevels> shown_{};
};

} // namespace lcd
