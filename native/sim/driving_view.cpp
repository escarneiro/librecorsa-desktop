#include "sim/driving_view.hpp"

#include <algorithm>

namespace lcd {

namespace {

/// In the order of DrivingView
constexpr std::array<ViewTraits, kDrivingViews> kViews{{
    {.name = "cockpit",
     .onCar = true,
     .atHead = true,
     .inCabin = true,
     .usualFieldOfView = true,
     .facesMirrors = true,
     .seesMirrors = true,
     .hudMirror = HudMirror::WithoutCars},
    {.name = "dash",
     .onCar = true,
     .inCabin = true,
     .usualFieldOfView = true,
     .facesMirrors = true,
     .seesMirrors = true,
     .hudMirror = HudMirror::Alone},
    {.name = "tv_pod",
     .onCar = true,
     .usualFieldOfView = true,
     .seesMirrors = true,
     .hudMirror = HudMirror::Alone},
    {.name = "hood", .onCar = true, .hudMirror = HudMirror::Alone},
    {.name = "nose", .onCar = true, .hudMirror = HudMirror::Alone},
    {.name = "chase_close", .chases = true, .seesMirrors = true, .hudMirror = HudMirror::InRaces},
    {.name = "chase", .chases = true, .seesMirrors = true, .hudMirror = HudMirror::InRaces},
    {.name = "chase_far", .chases = true, .seesMirrors = true, .hudMirror = HudMirror::InRaces},
    {.name = "around", .seesMirrors = true, .hudMirror = HudMirror::InRaces},
    {.name = "cockpit_shoulder",
     .onCar = true,
     .atHead = true,
     .inCabin = true,
     .usualFieldOfView = true,
     .facesMirrors = true,
     .seesMirrors = true,
     .hudMirror = HudMirror::Alone},
    {.name = "chase_low", .chases = true, .seesMirrors = true, .hudMirror = HudMirror::InRaces},
    {.name = "helicopter"},
    {.name = "tv_side"},
    {.name = "free", .seesMirrors = true},
}};
constexpr DrivingView kLastOfRound = DrivingView::Around;
constexpr double kClosedCabinExposure = 1.6;

} // namespace

const ViewTraits& traitsOf(DrivingView view) {
    return kViews[static_cast<std::size_t>(view)];
}

std::optional<DrivingView> drivingViewNamed(std::string_view name) {
    const auto found = std::ranges::find(kViews, name, &ViewTraits::name);
    if (found == kViews.end())
        return std::nullopt;
    return static_cast<DrivingView>(found - kViews.begin());
}

DrivingView viewAfter(DrivingView view) {
    return view < kLastOfRound ? static_cast<DrivingView>(static_cast<int>(view) + 1) : DrivingView::Cockpit;
}

double cabinExposure(DrivingView view, bool closedCabin) {
    return closedCabin && traitsOf(view).inCabin ? kClosedCabinExposure : 1.0;
}

} // namespace lcd
