#pragma once

#include "render/cloud_field.hpp"
#include "render/crowd_look.hpp"
#include "render/reflection_pace.hpp"
#include "render/sun_shadow.hpp"
#include "render/wet_road.hpp"
#include "render/windscreen_look.hpp"

#include <cstddef>

namespace lcd {

/// What the player chose in Settings > Display > Graphics
struct GraphicsChoice {
    enum class Quality { Low, Medium, High };
    Quality quality = Quality::High;
    /// Of the preset's own resolution, per side: 0.5 to 1.5
    double renderScale = 1.0;
    /// Low at the resolution of the others
    bool sharpLow = false;
    bool sharpen = false;
    /// The ground's detail is blurred along the camera's way
    bool groundBlur = false;

    bool operator==(const GraphicsChoice&) const = default;
};

/// What the renderer does for it: the web version's `presetPlan`, `renderSizes` and `applyGraphicsQuality`
/// (adaptive-quality.ts, golden-hour-environment.ts)
struct GraphicsPlan {
    /// Several samples for each pixel; without them the edges are smoothed afterwards
    bool multisampled = true;
    SunShadows shadows = SunShadows::Soft;
    /// The ground has its scanned detail from nearby, and cars leave marks on the road
    /// (`setSurfaceDetailQuality`, TrackStateMap's `setQuality`)
    bool groundDetail = true;
    bool groundBlur = false;
    /// Cars' paint, glass, cloth and brushed metal are finer from nearby, and cars get dirty
    /// (`setCarSurfaceQuality`)
    bool carFinishes = true;
    /// How often what the car reflects of the circuit is drawn (`plan.reflections`); without it, it reflects
    /// the sky alone
    ReflectionPace::Rate reflections = ReflectionPace::Rate::High;
    /// `setAsphaltQuality`, WET_LAMPS_BY_QUALITY, WET_BEAMS_BY_QUALITY
    WaterDetail water = WaterDetail::Full;
    /// Streaks in the heaviest rain, and the cars whose beams show in it (rain-fx.ts, headlight-cones.ts)
    double streaks = 4800.0;
    std::size_t beamCars = 4;
    /// The other cars whose headlamps light the circuit, and whether with a dipped beam's shape (`MAX_BEAMS`)
    std::size_t othersBeams = 8;
    bool othersBeamsShaped = true;
    /// Other cars shorter than this in a picture are drawn as from far away: half-way through the web's fade
    double farCarPixels = 62.0;
    /// The rain on the glass before the driver
    GlassWaterDetail glassWater = GlassWaterDetail::High;
    /// Of the people in the stands (drive-session.ts's `crowdTier`)
    CrowdDetail crowd = CrowdDetail::High;
    /// How many of a circuit's trees there are (scenery-instances.ts's DENSITY), and how much further out
    /// than its file says they change to plainer ones, where they do so one by one (BLEND_REACH_HIGH)
    double trees = 1.0;
    double treesReach = 1.25;
    /// How far a city's houses, lamps and trees keep their detail, and how far away the small ones are drawn at all
    double cityReach = 1.0;
    /// The sky and the air's light by how air scatters it, not the plain sky (`plan.volumetricSky`)
    bool physicalSky = true;
    /// With clouds that have depth (`cloudsQualityFor`)
    CloudDetail clouds = CloudDetail::High;
    /// And far things are seen through that air
    bool airHaze = true;
    /// Bright things glow (`plan.bloom`)
    bool glows = true;
    /// Around each pixel, to find how dark creases are (`plan.ao`); 0 if they aren't darkened
    int occlusionSamples = 12;
    /// The scene's pixels for each of the window's, per side
    double scale = 1.0;
    /// A smaller scene is enlarged along its edges, not merely stretched
    bool edgeAdaptive = true;
    /// 0 to 1
    float sharpness = 0.0F;

    bool operator==(const GraphicsPlan&) const = default;
};

/// @param pixelRatio the screen's pixels for each of the interface's units: 2 on a screen set to 200 %
GraphicsPlan graphicsPlan(const GraphicsChoice& choice, double pixelRatio);

} // namespace lcd
