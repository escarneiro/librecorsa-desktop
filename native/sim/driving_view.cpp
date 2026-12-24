#include "sim/driving_view.hpp"

#include <algorithm>

namespace lcd {

namespace {

/// In the order of DrivingView
constexpr std::array<ViewTraits, kDrivingViews> kViews{{
    {.name = "cockpit", .onCar = true, .atHead = true, .inCabin = true, .usualFieldOfView = true},
    {.name = "dash", .onCar = true, .inCabin = true, .usualFieldOfView = true},
    {.name = "tv_pod", .onCar = true, .usualFieldOfView = true},
    {.name = "hood", .onCar = true},
    {.name = "nose", .onCar = true},
    {.name = "chase_close", .chases = true},
    {.name = "chase", .chases = true},
    {.name = "chase_far", .chases = true},
    {.name = "around"},
    {.name = "cockpit_shoulder", .onCar = true, .atHead = true, .inCabin = true, .usualFieldOfView = true},
    {.name = "chase_low", .chases = true},
    {.name = "helicopter"},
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
