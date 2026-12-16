#pragma once

#include "content/model.hpp"
#include "sim/car_pose.hpp"

#include <optional>

namespace lcd {

/// The moving parts of a car's model: wheels that steer, roll and follow the road, and the steering wheel.
/// Found by the names that the car converter gives them (scripts/cars/port_ac_car.py). A model without some
/// of them, or with none, is drawn with those parts still.
class CarRig {
public:
    explicit CarRig(const Model& model);

    /// From each node's space to the world
    /// @param shape has the place of the axles
    std::vector<Matrix> pose(const CarPose& car, const CarShape& shape) const;
    /// On level ground at this place, with its wheels straight
    CarPose atRest(const Vector3& position, double yaw) const;

    /// Where the driver's eyes are, and which way they look
    struct Eye {
        /// In the model
        Vector3 position;
        /// + looks up
        double pitch;
        double fieldOfViewDeg;
    };
    const std::optional<Eye>& driversEye() const { return eye_; }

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
};

/// From a thing's space to the world
Matrix placement(const Vector3& position, const Quaternion& orientation);

} // namespace lcd
