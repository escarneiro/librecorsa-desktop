#include "render/graphics_plan.hpp"

#include <algorithm>

namespace lcd {

GraphicsPlan graphicsPlan(const GraphicsChoice& choice, double pixelRatio) {
    using Quality = GraphicsChoice::Quality;
    const bool low = choice.quality == Quality::Low;
    const double native = std::max(1.0, pixelRatio);
    // More pixels than this for each of the interface's units can hardly be told apart
    const double most = std::min(native, low && !choice.sharpLow ? 1.0 : 1.5);
    const double drawn = std::max(0.35, most * choice.renderScale);
    const double whole = std::max(0.35, most * std::max(1.0, choice.renderScale));
    // So near to the whole size, making the scene smaller saves nothing
    const double effective = !low && drawn / whole >= 0.99 ? whole : drawn;

    GraphicsPlan plan;
    plan.multisampled = choice.quality == Quality::High;
    plan.shadows = low ? SunShadows::None : plan.multisampled ? SunShadows::Soft : SunShadows::Even;
    plan.groundDetail = !low;
    plan.carFinishes = !low;
    using Rate = ReflectionPace::Rate;
    plan.reflections = low ? Rate::Off : plan.multisampled ? Rate::High : Rate::Medium;
    plan.water = low ? WaterDetail::Plain : plan.multisampled ? WaterDetail::Full : WaterDetail::Puddles;
    plan.streaks = (low                 ? 1200.0
                    : plan.multisampled ? 4800.0
                                        : 2800.0) *
                   std::clamp(choice.renderScale, 0.5, 1.0);
    plan.glassWater = low                 ? GlassWaterDetail::Low
                      : plan.multisampled ? GlassWaterDetail::High
                                          : GlassWaterDetail::Medium;
    plan.crowd = low ? CrowdDetail::None : plan.multisampled ? CrowdDetail::High : CrowdDetail::Medium;
    plan.trees = low ? 0.5 : plan.multisampled ? 1.0 : 0.8;
    plan.treesReach = plan.multisampled ? 1.25 : 1.0;
    plan.cityReach = low ? 0.6 : plan.multisampled ? 1.0 : 0.8;
    plan.beamCars = low ? 1 : plan.multisampled ? 4 : 2;
    plan.othersBeams = low ? 2 : plan.multisampled ? 8 : 4;
    plan.othersBeamsShaped = plan.multisampled;
    plan.farCarPixels = plan.multisampled ? 62.0 : 95.0;
    plan.groundBlur = choice.groundBlur;
    plan.physicalSky = !low;
    plan.clouds = low ? CloudDetail::None : plan.multisampled ? CloudDetail::High : CloudDetail::Medium;
    plan.airHaze = plan.multisampled;
    plan.glows = plan.multisampled;
    plan.occlusionSamples = low ? 0 : plan.multisampled ? 12 : 8;
    plan.scale = effective / native;
    plan.edgeAdaptive = !low;
    // More for a smaller scene, which is blurred by being enlarged
    plan.sharpness = choice.sharpen ? static_cast<float>(std::clamp((1.0 - plan.scale) * 1.15, 0.4, 0.55)) : 0.0F;
    return plan;
}

} // namespace lcd
