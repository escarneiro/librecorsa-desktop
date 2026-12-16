#include "content/car_rig.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr double kPerDegree = std::numbers::pi / 180.0;
/// Each way. The web version's for the car whose physics the Bonneville has (device-input.ts); it belongs in
/// the car's file, which step 3.2 reads.
constexpr double kSteeringLock = 450.0 * kPerDegree;
constexpr std::array<const char*, kWheels> kSides{"LF", "RF", "LR", "RR"};

Matrix moved(const Vector3& by) {
    return {1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, by.x, by.y, by.z, 1.0};
}

Matrix turnedX(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {1.0, 0.0, 0.0, 0.0, 0.0, c, s, 0.0, 0.0, -s, c, 0.0, 0.0, 0.0, 0.0, 1.0};
}

Matrix turnedY(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {c, 0.0, -s, 0.0, 0.0, 1.0, 0.0, 0.0, s, 0.0, c, 0.0, 0.0, 0.0, 0.0, 1.0};
}

Matrix turnedZ(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {c, s, 0.0, 0.0, -s, c, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
}

std::optional<std::size_t> find(const Model& model, const std::string& name) {
    const auto found = std::ranges::find(model.nodes, name, &Node::name);
    if (found == model.nodes.end())
        return std::nullopt;
    return static_cast<std::size_t>(found - model.nodes.begin());
}

std::optional<CarRig::Eye> eyeIn(const std::string& extras) {
    // Mods come from anywhere: what isn't as it should be isn't there
    const Json notes = Json::parse(extras, nullptr, false);
    const Json::json_pointer where("/cameras/cockpit");
    if (notes.is_discarded() || !notes.contains(where))
        return std::nullopt;
    try {
        const Json& camera = notes.at(where);
        const auto at = camera.at("pos").get<std::array<double, 3>>();
        return CarRig::Eye{{at[0], at[1], at[2]},
                           camera.at("pitchDeg").get<double>() * kPerDegree,
                           std::clamp(camera.at("fov").get<double>(), 10.0, 120.0)};
    } catch (const Json::exception&) {
        return std::nullopt;
    }
}

} // namespace

Matrix placement(const Vector3& position, const Quaternion& orientation) {
    const Vector3 x = rotated({1.0, 0.0, 0.0}, orientation);
    const Vector3 y = rotated({0.0, 1.0, 0.0}, orientation);
    const Vector3 z = rotated({0.0, 0.0, 1.0}, orientation);
    return {x.x, x.y, x.z, 0.0, y.x,        y.y,        y.z,        0.0,
            z.x, z.y, z.z, 0.0, position.x, position.y, position.z, 1.0};
}

CarRig::CarRig(const Model& model) {
    for (const Node& node : model.nodes) {
        skeleton_.nodes.push_back({node.name, node.local, node.parent, std::nullopt, {}});
        if (!eye_)
            eye_ = eyeIn(node.extras);
    }
    const std::vector<Matrix> world = model.worldMatrices();
    for (std::size_t i = 0; i < kWheels; i++) {
        Corner& corner = corners_[i];
        corner.wheel = find(model, std::string("WHEEL_") + kSides[i]);
        corner.hub = find(model, std::string("HUB_") + kSides[i]);
        if (corner.wheel) {
            const Matrix& at = world[*corner.wheel];
            corner.centre = {at[12], at[13], at[14]};
        }
    }
    steeringWheel_ = find(model, "STEER");
}

CarPose CarRig::atRest(const Vector3& position, double yaw) const {
    CarPose out;
    out.position = position;
    out.orientation = {0.0, std::sin(yaw / 2.0), 0.0, std::cos(yaw / 2.0)};
    for (std::size_t i = 0; i < kWheels; i++)
        out.wheels[i].hubHeight = position.y + corners_[i].centre.y;
    return out;
}

std::vector<Matrix> CarRig::pose(const CarPose& car, const CarShape& shape) const {
    Model posed = skeleton_;
    const Vector3 forward{0.0, 0.0, shape.middle};
    const Vector3 up = rotated({0.0, 1.0, 0.0}, car.orientation);
    for (std::size_t i = 0; i < kWheels; i++) {
        const Corner& corner = corners_[i];
        const WheelPose& wheel = car.wheels[i];
        // Up along the car until the hub is as high as it should be. Not on a car that lies on its side.
        const Vector3 foot{corner.centre.x, 0.0, corner.centre.z + shape.middle};
        const double ground = car.position.y + rotated(foot, car.orientation).y;
        const double height = (wheel.hubHeight - ground) / std::max(0.5, up.y);
        // The wheels' nodes are in the car's space: their parent has none of its own
        const Matrix turn = multiply(moved({corner.centre.x, height, corner.centre.z}),
                                     multiply(turnedY(wheel.steer), moved(corner.centre * -1.0)));
        if (corner.hub)
            posed.nodes[*corner.hub].local = multiply(turn, posed.nodes[*corner.hub].local);
        if (corner.wheel) {
            Matrix& local = posed.nodes[*corner.wheel].local;
            local = multiply(turn, multiply(local, turnedX(wheel.spin)));
        }
    }
    if (steeringWheel_) {
        Matrix& local = posed.nodes[*steeringWheel_].local;
        local = multiply(local, turnedZ(car.steering * kSteeringLock));
    }
    const Matrix place = multiply(placement(car.position, car.orientation), moved(forward));
    std::vector<Matrix> out = posed.worldMatrices();
    for (Matrix& node : out)
        node = multiply(place, node);
    return out;
}

} // namespace lcd
