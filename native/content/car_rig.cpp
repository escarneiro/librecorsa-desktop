#include "content/car_rig.hpp"

#include "content/extfx_values.hpp"
#include "content/hood_view.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr double kPerDegree = std::numbers::pi / 180.0;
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

/// The hood view's, as the converter's cameras on the car
constexpr double kHoodPitch = -3.0 * kPerDegree;
constexpr double kHoodFieldOfView = 60.0;

std::optional<CarEye> eyeIn(const std::string& extras, const char* name) {
    // Mods come from anywhere: what isn't as it should be isn't there
    const Json notes = Json::parse(extras, nullptr, false);
    const Json::json_pointer where(std::string("/cameras/") + name);
    if (notes.is_discarded() || !notes.contains(where))
        return std::nullopt;
    try {
        const Json& camera = notes.at(where);
        const auto at = camera.at("pos").get<std::array<double, 3>>();
        return CarEye{{at[0], at[1], at[2]},
                      camera.at("pitchDeg").get<double>() * kPerDegree,
                      std::clamp(camera.at("fov").get<double>(), 10.0, 120.0)};
    } catch (const Json::exception&) {
        return std::nullopt;
    }
}

} // namespace

std::optional<CarEye> eyeOf(const Model& model, const char* name) {
    for (const Node& node : model.nodes)
        if (const std::optional<CarEye> eye = eyeIn(node.extras, name))
            return eye;
    return std::nullopt;
}

/// The models' anchors, and those the web places from the driver's eye (ported-car-model.ts,
/// onboard-views.ts)
void CarRig::placeEyes(const Model& model, const CarLook& look) {
    const auto at = [&](DrivingView view) -> std::optional<CarEye>& {
        return eyes_[static_cast<std::size_t>(view)];
    };
    at(DrivingView::Bumper) = eyeOf(model, "bumper");
    at(DrivingView::Pod) = eyeOf(model, "tcam");
    if (const std::optional<CarEye> eye = eyeOf(model, "cockpit")) {
        at(DrivingView::Cockpit) = eye;
        at(DrivingView::Cockpit)->position.z += look.cockpitForward;
        // Over the steering wheel's rim. The models' own "dash" leaves the dash out of the picture
        at(DrivingView::Dash) = CarEye{eye->position + Vector3{0.0, -0.05, 0.25}, -8.0 * kPerDegree, 58.0};
        if (const std::optional<CarLook::OverWheel>& own = look.overWheel)
            at(DrivingView::Dash) =
                CarEye{eye->position + own->fromEye, own->pitchDeg * kPerDegree, own->fieldOfViewDeg};
        if (const std::optional<Vector3> place = hoodPlace(model, eye->position))
            at(DrivingView::Hood) = CarEye{*place, kHoodPitch, kHoodFieldOfView};
        std::optional<CarEye>& shoulder = at(DrivingView::Shoulder);
        shoulder = eyeOf(model, "shoulder");
        if (!find(model, "DRIVER")) {
            // Straight behind, the stand-in driver's helmet would be in the way
            const double inboard = std::abs(eye->position.x) > 0.1 ? -js::sign(eye->position.x) : 1.0;
            shoulder = CarEye{eye->position + Vector3{0.2 * inboard, 0.2, -0.22}, -9.0 * kPerDegree,
                              eye->fieldOfViewDeg + 3.0};
        } else if (!shoulder) {
            shoulder = CarEye{eye->position + Vector3{0.0, 0.18, -0.3}, -8.0 * kPerDegree,
                              eye->fieldOfViewDeg + 3.0};
        }
    }
    for (std::optional<CarEye>& eye : eyes_)
        if (eye) {
            eye->position = transformed(eye->position, bodyPlace_);
            eye->pitch += seat_.tilt;
        }
}

// The steering wheel on the screen turns like the player's own, as far as the car's turns
CarRig::CarRig(const Model& model, const BodySeat& seat, double wheelLock, double middle, const CarLook& look)
    : driver_(CarDriver::in(model)), lamps_(model, middle),
      fumes_(effectsIn(carNotes(model, threeTree(model, "")))), seat_(seat), bodyPlace_(seat.place()),
      flaps_(model), arms_(model), steeringLock_(wheelLock / 2.0 * kPerDegree) {
    for (const Node& node : model.nodes) {
        skeleton_.nodes.push_back({node.name, node.local, node.parent, {}, std::nullopt, {}, false, std::nullopt});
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
    if (corners_[0].wheel && corners_[2].wheel)
        axlesAhead_ = (corners_[0].centre.z + corners_[2].centre.z) / 2.0;
    steeringWheel_ = find(model, "STEER");
    placeEyes(model, look);
    for (std::size_t i = 0; i < model.nodes.size(); i++) {
        std::optional<std::size_t> at = i;
        while (at &&
               std::ranges::none_of(corners_, [&](const Corner& c) { return c.wheel == at || c.hub == at; }))
            at = model.nodes[*at].parent;
        onWheel_.push_back(at.has_value());
    }
}

TyreSeating::Wheels CarRig::seatedWheels(const std::array<std::optional<TyreSection>, kWheels>& tyres) const {
    TyreSeating::Wheels out;
    for (std::size_t i = 0; i < kWheels; i++)
        if (const Corner& corner = corners_[i]; corner.wheel && tyres[i])
            out[i] = {corner.centre,
                      multiply(moved(corner.centre * -1.0), skeleton_.nodes[*corner.wheel].local), *tyres[i]};
    return out;
}

CarPose CarRig::atRest(const Vector3& position, double yaw) const {
    CarPose out;
    out.position = position;
    out.orientation = {0.0, std::sin(yaw / 2.0), 0.0, std::cos(yaw / 2.0)};
    for (std::size_t i = 0; i < kWheels; i++)
        out.wheels[i].hubHeight = position.y + corners_[i].centre.y;
    return out;
}

void CarRig::standOn(CarPose& car, const CarShape& shape) const {
    for (std::size_t i = 0; i < kWheels; i++) {
        const Vector3& hub = corners_[i].centre;
        car.wheels[i].hubHeight =
            car.position.y + rotated({hub.x, hub.y, hub.z + shape.middle}, car.orientation).y;
    }
}

double CarRig::rimDegrees(const CarPose& car) const {
    return car.steering * steeringLock_ / kPerDegree;
}

Matrix CarRig::axes(const CarPose& car, const CarShape& shape) {
    return multiply(placement(car.position, car.orientation), moved({0.0, 0.0, shape.middle}));
}

Matrix CarRig::body(const CarPose& car, const CarShape& shape) const {
    return multiply(axes(car, shape), bodyPlace_);
}

Matrix CarRig::onRoad(const CarPose& car, const CarShape& shape) const {
    // Up along the car to the road under each wheel, from the plane the body has under it
    const double up = std::max(0.5, rotated({0.0, 1.0, 0.0}, car.orientation).y);
    double sum = 0.0;
    double count = 0.0;
    for (std::size_t i = 0; i < kWheels; i++) {
        if (!car.wheels[i].road)
            continue;
        const Vector3 foot{corners_[i].centre.x, 0.0, corners_[i].centre.z + shape.middle};
        sum += (*car.wheels[i].road - car.position.y - rotated(foot, car.orientation).y) / up;
        count++;
    }
    return multiply(placement(car.position, car.orientation),
                    moved({0.0, count > 0.0 ? sum / count : 0.0, 0.0}));
}

std::vector<Matrix> CarRig::pose(const CarPose& car, const CarShape& shape,
                                 std::span<const CarDriver::Posed> driver, const Matrix* lean) const {
    Model posed = skeleton_;
    for (const CarDriver::Posed& part : driver)
        posed.nodes[part.node].local = part.local;
    const Vector3 up = rotated({0.0, 1.0, 0.0}, car.orientation);
    std::array<SuspensionArms::Hub, kWheels> hubs;
    for (std::size_t i = 0; i < kWheels; i++) {
        const Corner& corner = corners_[i];
        const WheelPose& wheel = car.wheels[i];
        // Up along the car until the hub is as high as it should be. Not on a car that lies on its side.
        const Vector3 foot{corner.centre.x, 0.0, corner.centre.z + shape.middle};
        const double ground = car.position.y + rotated(foot, car.orientation).y;
        const double height = (wheel.hubHeight - ground) / std::max(0.5, up.y);
        hubs[i] = {{corner.centre.x, height, corner.centre.z}, wheel.steer};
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
        local = multiply(local, turnedZ(car.steering * steeringLock_));
    }
    const Matrix place = axes(car, shape);
    const Matrix bodyPlace =
        lean != nullptr ? multiply(multiply(place, *lean), bodyPlace_) : body(car, shape);
    std::vector<CarDriver::Posed> moved;
    flaps_.pose(car.flaps, moved);
    arms_.pose(hubs, lean != nullptr ? inverted(multiply(*lean, bodyPlace_)) : inverted(bodyPlace_), moved);
    for (const CarDriver::Posed& part : moved)
        posed.nodes[part.node].local = part.local;
    std::vector<Matrix> out = posed.worldMatrices();
    for (std::size_t i = 0; i < out.size(); i++)
        out[i] = multiply(onWheel_[i] ? place : bodyPlace, out[i]);
    return out;
}

} // namespace lcd
