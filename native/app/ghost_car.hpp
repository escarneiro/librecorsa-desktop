#pragma once

#include "app/other_cars.hpp"
#include "content/other_car.hpp"
#include "render/renderer.hpp"
#include "sim/lap_ghost.hpp"

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace lcd {

/// The ghost of a lap in the picture: a car like the others (OtherCars), but see-through, clean, without a
/// shadow or headlights, and fading as it comes near the player's (the web's `ghostify` and its `ghost` peer,
/// src/lib/sim/visual-fx.ts and src/lib/drive-session.ts). The web's Ultra outline isn't ported.
class GhostCar {
public:
    /// What it looks like, which has to last as long as this shows it
    struct Body {
        const LoadedCar* car = nullptr;
        const CarRig* rig = nullptr;
        /// FieldCar::kind
        std::size_t kind = 0;
    };
    void setBody(const std::optional<Body>& body);
    /// The lap that it drives, until the next or `clear`
    void drive(LapRecording lap) { player_.emplace(std::move(lap)); }
    void clear() { player_.reset(); }
    const std::optional<Body>& body() const { return body_; }
    const LapRecording* lap() const { return player_ ? &player_->lap() : nullptr; }

    /// Into the picture, if there is something to see of it
    /// @param time of the lap that the player is on (s)
    /// @param player where the player's car is
    /// @param seconds since the last frame; 0 while everything stands still
    void show(SceneState& state, double time, const Vector3& player, const CarSurroundings& lamps,
              double seconds);

private:
    std::optional<Body> body_;
    OtherCarModel model_;
    CarShape shape_;
    std::optional<OtherCar> moves_;
    std::optional<GhostPlayer> player_;
};

} // namespace lcd
