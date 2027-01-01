#pragma once

#include "content/scenery.hpp"
#include "render/model_view.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// Draws a circuit's scenery (content/scenery): each mesh once for all of its copies in the picture. Which
/// those are is told anew for every picture, by tiles, and near where a level changes by copies.
class SceneryView {
public:
    /// @param around as ModelView::Around; what it refers to has to last as long as this
    /// @param parts of the scenery's model
    /// @param circuit what is drawn in the same pictures, and lasts as long: they share what a picture is
    /// drawn with
    SceneryView(const Device& device, const ModelView::Around& around, std::shared_ptr<ModelParts> parts,
                const Scenery& scenery, const ModelView& circuit, std::size_t framesInFlight,
                bool multisampled);

    /// The scene now has several samples for each pixel, or one. The card must not be drawing.
    void setMultisampled(bool multisampled);

    /// Before drawing a frame, after the circuit's
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param density how many of the copies are there, 0 to 1
    /// @param reach how much further out the levels change, where they do so copy by copy
    /// @param cityReach the same for a city
    void prepare(std::size_t frame, const ModelView::Scene& scene, double density, double reach, double cityReach);
    /// Between SunShadow::begin and end, aimed at that map
    void drawShadow(VkCommandBuffer commands, std::size_t cascade) const;
    void draw(VkCommandBuffer commands) const;

    /// The same for one of the other pictures, after prepare() and before anything of the next one
    /// @param picture up to ModelView::kAside
    void prepareAside(std::uint32_t picture, const ModelView::Scene& scene);
    void drawAside(VkCommandBuffer commands, std::uint32_t picture) const;

    /// How many copies the scene shows in the frame prepared last, and how many throw shadows
    std::size_t shown() const { return pictures_[kScene].total; }
    std::size_t casting() const { return pictures_[0].total + pictures_[1].total; }

private:
    // The sun's maps, the scene, and then the pictures aside
    static constexpr std::size_t kScene = kSunCascades;
    static constexpr std::size_t kFirstAside = kScene + 1;
    static constexpr std::size_t kPictures = kFirstAside + ModelView::kAside;

    /// One copy in a picture: in Scenery::copies, and which of ranges_ its level has
    struct Seen {
        std::uint32_t copy;
        std::uint32_t range;
    };
    struct Picture {
        /// By mesh
        std::vector<std::vector<Seen>> seen;
        std::vector<std::uint32_t> first;
        std::size_t total = 0;
        bool turned = false;
    };
    struct Pipelines {
        std::optional<Pipeline> solid;
        std::optional<Pipeline> cutOut;
    };
    /// Dry and wet
    using Both = std::array<Pipelines, 2>;
    /// What the shaders are told of one picture in one frame in flight
    struct Told {
        std::unique_ptr<Buffer> seen;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };

    void createBuffers();
    void createSets(const ModelView& circuit, std::size_t framesInFlight);
    void createPipelines(Both& made, bool multisampled) const;
    void createShadowPipelines();
    template <typename InPicture>
    void gather(std::size_t picture, std::span<const SceneryPicker::Shown> from, const InPicture& inPicture);
    void tell(std::size_t picture);
    void drawAll(VkCommandBuffer commands, std::size_t picture, const Both& pipelines,
                 bool multisampled) const;
    void bindSets(VkCommandBuffer commands, const Pipeline& pipeline, std::size_t picture) const;

    const Device& device_;
    ModelView::Around around_;
    std::shared_ptr<ModelParts> model_;
    std::vector<Scenery::Copy> copies_;
    std::vector<Scenery::Tile> tiles_;
    bool blends_;
    bool city_;
    bool multisampled_;
    SceneryPicker picker_;
    /// Of all levels, each once; and for each tile, each level's place there
    std::vector<std::array<float, 4>> ranges_;
    std::vector<std::vector<std::uint32_t>> rangeOf_;
    /// Meshes, those that are drawn nearest first
    std::vector<std::size_t> order_;
    /// By mesh
    std::vector<std::vector<ModelParts::Part>> parts_;
    std::optional<Buffer> copiesBuffer_;
    std::optional<Buffer> rangesBuffer_;
    std::optional<Descriptors> descriptors_;
    VkDescriptorSetLayout frameLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout copiesLayout_ = VK_NULL_HANDLE;
    /// For each frame in flight: the scene's, and then those aside
    std::vector<VkDescriptorSet> frameSets_;
    /// For each frame in flight, by picture
    std::vector<std::array<Told, kPictures>> told_;
    Both scene_;
    Both aside_;
    std::optional<Pipeline> shadow_;
    std::optional<Pipeline> cutShadow_;

    // Of the frame being drawn
    std::size_t frame_ = 0;
    double density_ = 1.0;
    Vec3 eye_{};
    float nearness_ = 1.0F;
    bool wet_ = false;
    std::array<Picture, kPictures> pictures_;
};

} // namespace lcd
