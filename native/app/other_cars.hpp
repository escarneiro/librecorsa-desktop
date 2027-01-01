#pragma once

#include "app/loaded_scene.hpp"
#include "content/car_rig.hpp"
#include "content/other_car.hpp"
#include "content/replayed_car.hpp"
#include "render/graphics_plan.hpp"
#include "render/renderer.hpp"
#include "sim/drive_thread.hpp"
#include "sim/ground.hpp"
#include "sim/podium.hpp"
#include "sim/track.hpp"
#include "sim/traffic.hpp"
#include "sim/visible_cars.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

/// @param road from the car's axes to the world, on the ground under it
/// @param speed m/s
Grime grimeOn(const Matrix& road, const CarGrime& grime, double speed);

/// The cars about the player's in the picture: those that the computer drives, or, where nobody does (a
/// recorded lap, a car that stands), about the player's car and as fast as it is, to be looked at.
class OtherCars {
public:
    /// What one of the field's models is made of, which has to last as long as this shows it
    struct Kind {
        const LoadedCar* car = nullptr;
        const CarRig* rig = nullptr;
        /// Of each livery, what of the model isn't there
        std::vector<std::vector<std::size_t>> hidden;
    };
    /// What one of the cars is, by its place among the models and their liveries
    struct Worn {
        std::size_t kind = 0;
        std::size_t paint = 0;

        bool operator==(const Worn&) const = default;
    };
    /// Other players' cars, each as it is told
    void setContent(std::vector<Kind> kinds, const std::vector<Worn>& cars, const Track& track);
    /// Which of them are drawn see-through, without a shadow or lamps, as the player drives through them;
    /// none when empty
    void setGhosts(std::vector<bool> ghosts) { ghosts_ = std::move(ghosts); }
    /// Of this many cars, the models in turn, each in its liveries in turn
    /// @param apart Traffic::Wish::apart
    void setContent(std::vector<Kind> kinds, std::size_t cars, const Track& track,
                    std::optional<double> apart = {});
    /// The same cars, for the computer to drive
    Traffic::Wish wish() const;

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
        /// How many are drawn, 0 for all of them; none for as many as the quality has
        std::optional<int> most{};
        /// Where the camera is, or was in the last frame
        Vector3 camera;
        /// By any clock (s)
        double now = 0.0;
    };
    /// @param driven where the computer has them, if it drives them
    /// @param podium those of the first three stand there instead, and no others are seen
    /// @param spray takes the water they throw up
    /// @param seconds since the last frame; 0 while everything stands still
    void advance(const Player& player, std::span<const std::optional<DriveThread::Other>> driven,
                 const Podium* podium, const Around& around, Ground& ground, TyreSpray& spray,
                 double seconds);
    /// Into the picture, with their shadows and lamps, once its camera is known
    void show(SceneState& state, double seconds);

    std::size_t count() const { return cars_.size(); }
    /// Of one of them, for a replay
    ReplayedModel model(std::size_t car) const;
    /// What one of them is
    struct Seated {
        const LoadedCar& car;
        const CarRig& rig;
        CarShape shape;
    };
    Seated seated(std::size_t car) const;
    /// The picture is from one of them; none from none
    struct From {
        std::size_t car = 0;
        /// From its driver's eyes, whose head isn't seen then
        bool cockpit = false;
        /// Nor the rest of its driver
        bool bodyGone = false;
    };
    void watchFrom(const std::optional<From>& from) { from_ = from; }
    /// Those on the circuit, as `advance` left them
    struct Seen {
        std::size_t car = 0;
        const CarPose* pose = nullptr;
        /// In the picture, not only near
        bool drawn = false;
    };
    std::vector<Seen> seen() const;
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
        /// It is on the circuit
        bool there = true;
        std::optional<OtherCar::Drawn> drawn;
    };
    void setKinds(std::vector<Kind> kinds, const Track& track);
    void add(const Worn& worn, double ahead, double lane);
    bool isGhost(std::size_t car) const { return car < ghosts_.size() && ghosts_[car]; }
    /// On the road at a place of the lap
    void place(Car& car, double s, const Player& player, Ground& ground) const;
    /// Where its driver has it
    void follow(Car& car, const DriveThread::Other& driven) const;
    /// Still, on the podium
    void stand(Car& car, const PodiumSet::Slot& slot, Ground& ground) const;

    std::vector<Kind> kinds_;
    /// As `kinds_`; the cars point into it
    std::vector<OtherCarModel> models_;
    std::vector<CarShape> shapes_;
    std::vector<Car> cars_;
    std::vector<SeenCar> seen_;
    std::vector<bool> ghosts_;
    const Track* track_ = nullptr;
    std::optional<double> apart_;
    std::optional<double> s_;
    std::optional<From> from_;
};

} // namespace lcd
