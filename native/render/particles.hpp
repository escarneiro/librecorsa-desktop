#pragma once

#include "content/car_fumes.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/daylight.hpp"
#include "render/pipeline.hpp"
#include "sim/car_particles.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// How light the day is on smoke, 0.25 to 1: it doesn't glow in the dark (the web's `setLightLevel`)
float smokeLight(const SkyMoment& moment);
/// The same on the marks beside the road, next to nothing by night: the web's keep their colour, and glow
float markLight(const SkyMoment& moment);

/// Draws what a car's tyres throw up and leave beside the road (CarParticles), into the scene and into the
/// mirrors
class Particles {
public:
    /// What they are drawn into
    enum class Into { Scene, Mirror };
    struct View {
        const Camera& camera;
        float aspect;
        const Daylight& daylight;
        /// Of the day: how light it is on the smoke and on the marks
        const SkyMoment& moment;
    };

    Particles(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// Those of this frame
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param particles none for none
    /// @param fumes its exhausts' smoke and its brakes' dust; none for none
    /// @param body from the car's model to the world
    void prepare(std::size_t frame, const CarParticles* particles, const CarFumes* fumes, const Mat4& body);

    // Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    /// With the solid things
    void drawChunks(VkCommandBuffer commands, Into into, const View& view) const;
    /// Over the ground
    void drawMarks(VkCommandBuffer commands, Into into, const View& view) const;
    /// Over all that is solid or glass
    void drawPuffs(VkCommandBuffer commands, Into into, const View& view) const;

private:
    struct Pipelines {
        std::optional<Pipeline> chunks;
        std::optional<Pipeline> marks;
        std::optional<Pipeline> puffs;
    };
    struct Frame {
        std::unique_ptr<Buffer> chunks;
        std::unique_ptr<Buffer> marks;
        std::unique_ptr<Buffer> puffs;
    };
    void make(Pipelines& pipelines, VkSampleCountFlagBits samples) const;
    const Pipelines& pipelines(Into into) const { return into == Into::Scene ? scene_ : mirror_; }

    const Device& device_;
    Pipelines scene_;
    Pipelines mirror_;
    Buffer rock_;
    std::uint32_t rockCorners_ = 0;
    std::vector<Frame> frames_;
    // Of this frame
    std::size_t frame_ = 0;
    std::uint32_t chunks_ = 0;
    std::uint32_t marks_ = 0;
    std::uint32_t puffs_ = 0;
};

} // namespace lcd
