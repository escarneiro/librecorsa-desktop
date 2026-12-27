#pragma once

#include "content/model.hpp"

#include <optional>

namespace lcd {

/// Where a camera on the hood goes: on the middle of the car, just ahead of the windscreen, as high as the driver's
/// eye or, over a tall hood, clear of it. Neither the web version nor its converter has such a view, and the place
/// Assetto Corsa's files give is inside many a car, so it is worked out from the body.
/// @param eye the driver's, in the model
/// @return in the model; nothing for a model without `BODY` or a shape ahead of the eye
std::optional<Vector3> hoodPlace(const Model& model, const Vector3& eye);

} // namespace lcd
