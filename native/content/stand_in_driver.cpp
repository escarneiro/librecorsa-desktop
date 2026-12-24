#include "content/stand_in_driver.hpp"

#include "content/car_rig.hpp"
#include "core/jsmath.hpp"
#include "embedded/kStandInDriver.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <string_view>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;

/// The helmet's centre from the driver's eye
constexpr Vector3 kFromEye{0.0, 0.005, -0.055};

// Of the figure (m). The left side's; the right mirrors it
constexpr Vector3 kShoulder{0.185, -0.24, -0.03};
constexpr double kUpperArm = 0.31;
constexpr double kForearm = 0.27;
constexpr double kUpperArmRadius = 0.058;
constexpr double kForearmRadius = 0.045;
/// An arm doesn't get straighter than this share of its length; the shoulder comes forward for the rest, up
/// to so much
constexpr double kReach = 0.985;
constexpr double kShoulderGives = 0.07;
/// In the steering wheel's space (z is away from the driver)
constexpr Vector3 kWrist{0.14, -0.012, -0.112};

/// The elbow's turn from straight down to the outside, and with the hand down and across under the other arm
constexpr double kElbowOut = 18.0 * kPerDegree;
constexpr double kElbowUnder = 48.0 * kPerDegree;
/// From the middle of the driver
constexpr double kElbowWidest = 0.208;

/// The hands take the other grips here, and go back there
constexpr double kChangeAt = 150.0 * kPerDegree;
constexpr double kChangeBack = 90.0 * kPerDegree;
/// Never carried round farther
constexpr double kFarthest = 165.0 * kPerDegree;
constexpr double kChangeSeconds = 0.26;
/// Off the wheel on their way (m)
constexpr double kChangeLift = 0.03;

double smoothstep(double x, double from, double to) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

/// @param over how far round the hand is: + over the top of the wheel
double elbowTurn(double over) {
    if (over >= 0.0)
        return kElbowOut * (1.0 - smoothstep(over, 0.0, 70.0 * kPerDegree));
    return kElbowOut + (kElbowUnder - kElbowOut) * smoothstep(-over, 0.0, 80.0 * kPerDegree);
}

/// From z to a direction, the short way
Quaternion alongZ(const Vector3& way) {
    const double r = way.z + 1.0;
    // Straight back
    if (r < 1e-8)
        return {0.0, -1.0, 0.0, 0.0};
    return normalized(Quaternion{-way.y, way.x, 0.0, r});
}

} // namespace

std::optional<StandInDriver> StandInDriver::in(Model& model) {
    const auto named = [&](std::string_view name) -> std::optional<std::size_t> {
        const auto found = std::ranges::find(model.nodes, name, &Node::name);
        return found == model.nodes.end()
                   ? std::nullopt
                   : std::optional(static_cast<std::size_t>(found - model.nodes.begin()));
    };
    if (named("DRIVER"))
        return std::nullopt;
    const std::optional<CarEye> eye = eyeOf(model, "cockpit");
    if (!eye)
        return std::nullopt;

    StandInDriver out;
    out.helmet_ = eye->position + kFromEye;
    const std::optional<std::size_t> steer = named("STEER");
    if (steer)
        out.wheel_ = takenApart(model.worldMatrices()[*steer]);

    static const Model kFigure = parseModel(std::as_bytes(std::span(kStandInDriver)));
    const std::size_t materials = model.materials.size();
    model.materials.insert(model.materials.end(), kFigure.materials.begin(), kFigure.materials.end());
    const auto add = [&](std::string_view name) {
        const auto from = std::ranges::find(kFigure.nodes, name, &Node::name);
        Mesh mesh = kFigure.meshes[*from->mesh];
        for (MeshPart& part : mesh.parts)
            *part.material += materials;
        model.meshes.push_back(std::move(mesh));
        Node node;
        node.name = name;
        node.local = placement(out.helmet_, {});
        node.mesh = model.meshes.size() - 1;
        model.nodes.push_back(std::move(node));
        return model.nodes.size() - 1;
    };
    out.head_.push_back(add("DRIVER_HELMET"));
    if (!steer)
        return out;
    out.head_.push_back(add("DRIVER_NECK"));
    out.body_.push_back(add("DRIVER_TORSO"));
    const auto arm = [&](const std::string& side) {
        const Arm made{add("DRIVER_UPPER_ARM_" + side), add("DRIVER_FOREARM_" + side),
                       add("DRIVER_GLOVE_" + side)};
        out.body_.insert(out.body_.end(), {made.upper, made.fore, made.glove});
        out.limbs_.insert(out.limbs_.end(),
                          {{made.upper, kUpperArm, kUpperArmRadius}, {made.fore, kForearm, kForearmRadius}});
        return made;
    };
    const Arm left = arm("L");
    out.arms_ = {left, arm("R")};
    // As it sits before anyone asks
    Memory still;
    for (const CarDriver::Posed& part : out.pose(still, 0.0, 0.0))
        model.nodes[part.node].local = part.local;
    return out;
}

std::vector<CarDriver::Posed> StandInDriver::pose(Memory& memory, double rim, double seconds) const {
    std::vector<CarDriver::Posed> out;
    if (!arms_ || !std::isfinite(rim))
        return out;
    const double onGrips = rim - std::numbers::pi * memory.grips;
    if (onGrips > kChangeAt || (memory.grips < 0 && onGrips > kChangeBack))
        memory.grips++;
    else if (onGrips < -kChangeAt || (memory.grips > 0 && onGrips < -kChangeBack))
        memory.grips--;
    const double step = js::max(0.0, seconds) / kChangeSeconds;
    memory.held += std::clamp(memory.grips - memory.held, -step, step);

    const double whole = std::floor(memory.held);
    const double t = memory.held - whole;
    const double eased = t * t * (3.0 - 2.0 * t);
    const double turned = std::clamp(rim - std::numbers::pi * (whole + eased), -kFarthest, kFarthest);
    const double lift = kChangeLift * 4.0 * eased * (1.0 - eased);
    const double c = js::cos(turned);
    const double s = js::sin(turned);
    for (std::size_t i = 0; i < arms_->size(); i++) {
        const double side = i == 0 ? 1.0 : -1.0;
        const double x = side * kWrist.x;
        const Vector3 wrist =
            rotated({x * c - kWrist.y * s, x * s + kWrist.y * c, kWrist.z - lift}, wheel_.turn) +
            wheel_.position;
        Vector3 shoulder = Vector3{side * kShoulder.x, kShoulder.y, kShoulder.z} + helmet_;
        const Vector3 span = wrist - shoulder;
        double reach = length(span);
        const Vector3 along = span / reach;
        const double gives = std::clamp(reach - kReach * (kUpperArm + kForearm), 0.0, kShoulderGives);
        shoulder = shoulder + along * gives;
        reach = std::min(reach - gives, kUpperArm + kForearm);

        // The elbow is on the circle that both bones allow
        const double toElbow = (kUpperArm * kUpperArm - kForearm * kForearm + reach * reach) / (2.0 * reach);
        const double radius = std::sqrt(js::max(0.0, kUpperArm * kUpperArm - toElbow * toElbow));
        const Vector3 down = normalized(Vector3{0.0, -1.0, 0.0} + along * along.y);
        const Vector3 outwards = cross(along, down) * side;
        double turn = elbowTurn(side * turned);
        // And between the car's sides
        const double middle = side * (shoulder.x + toElbow * along.x - helmet_.x);
        const double downX = radius * side * down.x;
        const double outX = radius * side * outwards.x;
        if (middle + downX * js::cos(turn) + outX * js::sin(turn) > kElbowWidest)
            if (const double most = js::hypot(downX, outX); most > 1e-6)
                turn =
                    js::atan2(outX, downX) - js::acos(std::clamp((kElbowWidest - middle) / most, -1.0, 1.0));
        const Vector3 elbow = shoulder + along * toElbow + down * (radius * js::cos(turn)) +
                              outwards * (radius * js::sin(turn));

        const Arm& arm = (*arms_)[i];
        out.push_back({arm.upper, placement(shoulder, alongZ(normalized(elbow - shoulder)))});
        out.push_back({arm.fore, placement(elbow, alongZ(normalized(wrist - elbow)))});
        out.push_back({arm.glove, placement(wrist, wheel_.turn * aroundAxis({0.0, 0.0, 1.0}, turned))});
    }
    return out;
}

bool cutByNearPlane(const StandInDriver::Limb& limb, const Matrix& toCamera, const Vector3& near) {
    constexpr int kSteps = 6;
    for (int i = 0; i <= kSteps; i++) {
        const Vector3 at = transformed({0.0, 0.0, limb.length * i / kSteps}, toCamera);
        if (std::abs(-at.z - near.z) < limb.radius && std::abs(at.x) < near.x + limb.radius &&
            std::abs(at.y) < near.y + limb.radius)
            return true;
    }
    return false;
}

} // namespace lcd
