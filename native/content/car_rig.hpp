#pragma once

#include "content/car_driver.hpp"
#include "content/car_lamps.hpp"
#include "content/model.hpp"
#include "content/tyre_seating.hpp"
#include "sim/car_pose.hpp"

#include <optional>
#include <span>

namespace lcd {

/// A place on a car's body to watch from, looking forwards
struct CarEye {
    /// In the model
    Vector3 position;
    /// + looks up
    double pitch;
    double fieldOfViewDeg;
};
/// The one that the converter noted by this name ("cockpit", "bumper"...), if it is as it should be
std::optional<CarEye> eyeOf(const Model& model, const char* name);

/// The moving parts of a car's model: wheels that steer, roll and follow the road, and the steering wheel; and its lamps.
/// Found by the names that the car converter gives them (scripts/cars/port_ac_car.py). A model without some
/// of them, or with none, is drawn with those parts still.
class CarRig {
public:
    /// @param bodyDrop how far the body, and all on it but the wheels, sits lower than in the model
    /// @param wheelLock how far the steering wheel turns lock to lock (degrees), as CarData::wheelLock
    /// @param middle CarShape::middle
    explicit CarRig(const Model& model, double bodyDrop = 0.0, double wheelLock = 360.0, double middle = 0.0);

    /// From each node's space to the world
    /// @param shape has the place of the axles
    /// @param driver what of the driver moves (CarDriver::pose)
    std::vector<Matrix> pose(const CarPose& car, const CarShape& shape,
                             std::span<const CarDriver::Posed> driver = {}) const;
    /// From the car's axes to the world on the road under its centre of gravity: where its contact shadow
    /// lies. The body itself sinks under the road as the tyres and springs give way, and rises over kerbs
    Matrix onRoad(const CarPose& car, const CarShape& shape) const;
    /// How far the steering wheel is turned, in degrees, + to the right
    double rimDegrees(const CarPose& car) const;
    /// The figure in the seat, if the model has one
    const std::optional<CarDriver>& driver() const { return driver_; }
    const CarLamps& lamps() const { return lamps_; }
    /// Its wheels that have a tyre, for TyreSeating
    /// @param tyres CarWheels::tyres
    TyreSeating::Wheels seatedWheels(const std::array<std::optional<TyreSection>, kWheels>& tyres) const;
    /// On level ground at this place, with its wheels straight
    CarPose atRest(const Vector3& position, double yaw) const;

    /// With the body as low as it sits
    using Eye = CarEye;
    const std::optional<Eye>& driversEye() const { return eye_; }
    /// Just over the front bumper, as the converter measured it (the web's nose view)
    const std::optional<Eye>& bumper() const { return bumper_; }
    /// Ahead of the windscreen (`hoodPlace`), in a car with a driver's eye
    const std::optional<Eye>& hood() const { return hood_; }

private:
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
    std::optional<Eye> eye_;
    std::optional<Eye> bumper_;
    std::optional<Eye> hood_;
    std::optional<CarDriver> driver_;
    CarLamps lamps_;
    double bodyDrop_ = 0.0;
    /// Each way
    double steeringLock_ = 0.0;
    /// For each node, whether it is a wheel, a hub or a part of one
    std::vector<bool> onWheel_;
};

} // namespace lcd
