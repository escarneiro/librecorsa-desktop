#include "sim/driver_seat.hpp"

#include "core/jsmath.hpp"

#include <numbers>

namespace lcd {

namespace {

constexpr double kMostMoved = 0.3;
constexpr double kMostTilted = 20.0;
constexpr double kMostWider = 30.0;

} // namespace

SeatShift keptShift(const SeatShift& shift) {
    const auto metres = [](double x) {
        return js::round(clamp(x, -kMostMoved, kMostMoved) * 1000.0) / 1000.0;
    };
    const auto degrees = [](double x, double most) { return js::round(clamp(x, -most, most) * 10.0) / 10.0; };
    return {.forwards = metres(shift.forwards),
            .up = metres(shift.up),
            .right = metres(shift.right),
            .tilt = degrees(shift.tilt, kMostTilted),
            .wider = degrees(shift.wider, kMostWider)};
}

SeatShift shiftedBy(const SeatShift& from, const SeatShift& step) {
    return keptShift({.forwards = from.forwards + step.forwards,
                      .up = from.up + step.up,
                      .right = from.right + step.right,
                      .tilt = from.tilt + step.tilt,
                      .wider = from.wider + step.wider});
}

SeatShift* shiftOf(CarSeat& seat, DrivingView view) {
    return view == DrivingView::Cockpit ? &seat.cockpit : view == DrivingView::Dash ? &seat.dash : nullptr;
}

const SeatShift* shiftOf(const CarSeat& seat, DrivingView view) {
    return view == DrivingView::Cockpit ? &seat.cockpit : view == DrivingView::Dash ? &seat.dash : nullptr;
}

CarEye seatedEye(const CarEye& eye, DrivingView view, const CarSeat& seat, double wider) {
    CarEye out = eye;
    if (const SeatShift* shift = shiftOf(seat, view)) {
        // The car's left is +x
        out.position = out.position + Vector3{-shift->right, shift->up, shift->forwards};
        out.pitch += shift->tilt * std::numbers::pi / 180.0;
        out.fieldOfViewDeg += shift->wider;
    }
    if (traitsOf(view).usualFieldOfView)
        out.fieldOfViewDeg = clamp(out.fieldOfViewDeg + wider, kNarrowestView, kWidestView);
    return out;
}

} // namespace lcd
