#pragma once

#include "content/body_floor.hpp"
#include "content/car_driver.hpp"
#include "content/car_fumes.hpp"
#include "content/car_lamps.hpp"
#include "content/car_look.hpp"
#include "content/formula_car.hpp"
#include "content/model.hpp"
#include "content/tyre_seating.hpp"
#include "sim/car_pose.hpp"
#include "sim/driving_view.hpp"

#include <optional>
#include <span>

namespace lcd {

/// The one that the converter noted by this name ("cockpit", "bumper"...), if it is as it should be
std::optional<CarEye> eyeOf(const Model& model, const char* name);

/// The moving parts of a car's model: wheels that steer, roll and follow the road, and the steering wheel; and its lamps.
/// Found by the names that the car converter gives them (scripts/cars/port_ac_car.py). A model without some
/// of them, or with none, is drawn with those parts still.
class CarRig {
public:
    /// @param seat how the body, and all on it but the wheels, stands against the model's
    /// @param wheelLock how far the steering wheel turns lock to lock (degrees), as CarData::wheelLock
    /// @param middle CarShape::middle
    /// @param look where its views are, if it says so
    explicit CarRig(const Model& model, const BodySeat& seat = {}, double wheelLock = 360.0,
                    double middle = 0.0, const CarLook& look = {});

    /// From each node's space to the world
    /// @param shape has the place of the axles
    /// @param driver what of the driver moves (CarDriver::pose)
    /// @param lean of its body about the ground under it, but not of its wheels
    std::vector<Matrix> pose(const CarPose& car, const CarShape& shape,
                             std::span<const CarDriver::Posed> driver = {}, const Matrix* lean = nullptr) const;
    /// From the car's axes, whose origin is on the ground between the axles, to the world
    static Matrix axes(const CarPose& car, const CarShape& shape);
    /// How far ahead of the model's origin the point between its axles is
    double axlesAhead() const { return axlesAhead_; }
    /// The same from its body's place in the model
    Matrix body(const CarPose& car, const CarShape& shape) const;
    /// From the car's axes to the world on the road under its centre of gravity: where its contact shadow
    /// lies. The body itself sinks under the road as the tyres and springs give way, and rises over kerbs
    Matrix onRoad(const CarPose& car, const CarShape& shape) const;
    /// How far the steering wheel is turned, in degrees, + to the right
    double rimDegrees(const CarPose& car) const;
    /// The figure in the seat, if the model has one
    const std::optional<CarDriver>& driver() const { return driver_; }
    const CarLamps& lamps() const { return lamps_; }
    /// Its node
    std::optional<std::size_t> wheel(std::size_t which) const { return corners_[which].wheel; }
    /// What comes out of its exhausts, before any drive
    const CarFumes& fumes() const { return fumes_; }
    /// Its wheels that have a tyre, for TyreSeating
    /// @param tyres CarWheels::tyres
    TyreSeating::Wheels seatedWheels(const std::array<std::optional<TyreSection>, kWheels>& tyres) const;
    /// On level ground at this place, with its wheels straight
    CarPose atRest(const Vector3& position, double yaw) const;
    /// Puts the wheels of a car of which only the place is known where they are at rest
    void standOn(CarPose& car, const CarShape& shape) const;

    /// The place on the car that a view is from, with the body as low as it sits, before the player's own
    /// seat and field of view (seatedEye); none for a view from outside, or one this car's model doesn't have
    const CarEye* eye(DrivingView view) const {
        const std::optional<CarEye>& there = eyes_[static_cast<std::size_t>(view)];
        return there ? &*there : nullptr;
    }

private:
    void placeEyes(const Model& model, const CarLook& look);

    struct Corner {
        std::optional<std::size_t> wheel;
        /// What steers and moves with the wheel, but doesn't roll
        std::optional<std::size_t> hub;
        Vector3 centre;
    };

    /// Without meshes
    Model skeleton_;
    std::array<Corner, kWheels> corners_;
    std::optional<std::size_t> steeringWheel_;
    std::array<std::optional<CarEye>, kDrivingViews> eyes_;
    std::optional<CarDriver> driver_;
    CarLamps lamps_;
    CarFumes fumes_;
    BodySeat seat_;
    /// seat_'s
    Matrix bodyPlace_;
    WingFlaps flaps_;
    SuspensionArms arms_;
    double axlesAhead_ = 0.0;
    /// Each way
    double steeringLock_ = 0.0;
    /// For each node, whether it is a wheel, a hub or a part of one
    std::vector<bool> onWheel_;
};

} // namespace lcd
