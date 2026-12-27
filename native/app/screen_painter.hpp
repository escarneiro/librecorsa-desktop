#pragma once

#include "content/car_dash.hpp"

namespace lcd {

/// Paints a page of a car's screen, as the web version does on its canvases. Needs the QGuiApplication, for its fonts.
/// @returns on nothing (white where it is clear, for the smaller copies' sake), or over the change's own picture
Image paintScreen(const CarDash::Change& change);

} // namespace lcd
