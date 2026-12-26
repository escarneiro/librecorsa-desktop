#pragma once

#include "app/loaded_scene.hpp"
#include "content/car_rig.hpp"
#include "content/other_car.hpp"
#include "render/graphics_plan.hpp"
#include "render/renderer.hpp"
#include "sim/ground.hpp"
#include "sim/track.hpp"
#include "sim/visible_cars.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// @param road from the car's axes to the world, on the ground under it
/// @param speed m/s
Grime grimeOn(const Matrix& road, const CarGrime& grime, double speed);

/// The cars about the player's in the picture. Nobody drives them yet: they stay where they are around the
/// player's, as fast as it is, on the road, to be looked at and to see what they cost.
class OtherCars {
public:
    /// What one of the field's models is made of, which has to last as long as this shows it
    struct Kind {
        const LoadedCar* car = nullptr;
        const CarRig* rig = nullptr;
        /// Of each livery, what of the model isn't there
        std::vector<std::vector<std::size_t>> hidden;
    };
    /// Of this many cars, the models in turn, each in its liveries in turn
    void setContent(std::vector<Kind> kinds, std::size_t cars, const Track& track);

    /// The player's car
    struct Player {
        Vector3 position;
        /// m/s, + forwards
        double speed = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
        double steering = 0.0;
    };
    struct Around {
        CarSurroundings lamps;
        double wetness = 0.0;
        double water = 0.0;
        double rain = 0.0;
        GraphicsChoice::Quality quality = GraphicsChoice::Quality::High;
        /// Where the camera is, or was in the last frame
        Vector3 camera;
        /// By any clock (s)
        double now = 0.0;
    };
    /// @param spray takes the water they throw up
    /// @param seconds since the last frame; 0 while everything stands still
    void advance(const Player& player, const Around& around, Ground& ground, TyreSpray& spray,
                 double seconds);
    /// Into the picture, with their shadows and lamps, once its camera is known
    void show(SceneState& state, double seconds);

    std::size_t count() const { return cars_.size(); }
    /// Whether others drive on the circuit, so that the driver wants to see behind
    bool about() const { return !cars_.empty(); }

private:
    struct Car {
        std::size_t kind;
        std::size_t paint;
        OtherCar moves;
        /// Along the lap from the player's, and right of the middle as a share of the road's width
        double ahead;
        double lane;
        OtherCarNow now;
        OtherCar::Around around;
        TyreSpray::Due spray;
        bool plainer = false;
        std::optional<OtherCar::Drawn> drawn;
    };
    /// On the road at a place of the lap
    void place(Car& car, double s, const Player& player, Ground& ground) const;

    std::vector<Kind> kinds_;
    /// As `kinds_`; the cars point into it
    std::vector<OtherCarModel> models_;
    std::vector<Car> cars_;
    std::vector<SeenCar> seen_;
    const Track* track_ = nullptr;
    std::optional<double> s_;
};

} // namespace lcd
