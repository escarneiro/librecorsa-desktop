#include "hud/hud_mirror.hpp"

#include "core/jsmath.hpp"

#include <algorithm>

namespace lcd::hud {

namespace {

/// Its width over its height, as its picture has it
constexpr double kAspect = 4.0;
constexpr double kHoldMs = 1000.0;

} // namespace

bool mirrorWanted(const MirrorScene& scene) {
    if (scene.choice == MirrorChoice::Off || scene.view == HudMirror::Never)
        return false;
    if (scene.choice == MirrorChoice::Always)
        return true;
    // Practice and hotlaps are driven alone
    const bool others = scene.racing || scene.othersAbout;
    switch (scene.view) {
    case HudMirror::Alone:
        return others;
    case HudMirror::WithoutCars:
        return others && !scene.carMirrorsCoverSides;
    default:
        return scene.racing;
    }
}

std::optional<MirrorPlace> mirrorPlace(double windowWidth) {
    if (windowWidth < 640.0)
        return std::nullopt;
    const double width = js::round(std::clamp(windowWidth * 0.26, 260.0, 460.0));
    return MirrorPlace{js::round((windowWidth - width) / 2.0), 12.0, width, js::round(width / kAspect)};
}

bool SeenMirrors::update(bool seen, double nowMs) {
    if (seen != held_ && (!changedMs_ || nowMs - *changedMs_ >= kHoldMs)) {
        held_ = seen;
        changedMs_ = nowMs;
    }
    return held_;
}

} // namespace lcd::hud
