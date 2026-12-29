#include "app/ghost_car.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace lcd {

namespace {

/// With less than this share of it left, nothing is drawn
constexpr double kLeastSeen = 0.004;
// As the web draws a car of which only this is known: how far its front wheels turn at full lock (rad), and
// how big all its wheels are (m)
constexpr double kLock = 0.36;
constexpr double kWheelRadius = 0.36;

} // namespace

void GhostCar::setBody(const std::optional<Body>& body) {
    moves_.reset();
    body_ = body;
    if (!body_)
        return;
    const LoadedCar& car = *body_->car;
    model_ = {.rig = body_->rig,
              .wheels = &car.wheels,
              .standIn = car.standIn ? &*car.standIn : nullptr,
              .headlamps = &car.headlamps,
              .extras = &car.extras,
              .dash = {},
              .footprint = {}};
    CarDash::Memory memory;
    model_.dash = car.dash.update(memory, {}, {}, 0.0).glow;
    shape_ = car.data ? shapeOf(*car.data) : CarShape{};
    // Below it is where the model's origin is
    shape_.middle -= body_->rig->axlesAhead();
    moves_.emplace(model_);
}

void GhostCar::show(SceneState& state, double time, const Vector3& player, const CarSurroundings& lamps,
                    double seconds) {
    if (!moves_ || !player_)
        return;
    const std::optional<GhostPlayer::Moment> at = player_->at(time);
    if (!at)
        return;
    OtherCarNow now;
    now.pose.position = at->position;
    now.pose.orientation = at->orientation;
    now.pose.steering = at->steering;
    now.shape = shape_;
    now.speed = at->kmh / 3.6;
    now.pose.velocity = rotated({0.0, 0.0, now.speed}, at->orientation);
    now.throttle = at->throttle;
    now.brake = at->brake;
    // The lap has + to the right
    now.steer = -at->steering * kLock;
    now.wheelSpeed = now.speed / kWheelRadius;
    for (const std::size_t wheel : {kLeftFront, kRightFront})
        now.pose.wheels[wheel].steer = now.steer;
    body_->rig->standOn(now.pose, now.shape);
    // Also while it can't be seen, for its wheels to go on turning
    moves_->advance(now, seconds);
    const double left = ghostFade(length(at->position - player));
    if (left <= kLeastSeen)
        return;
    OtherCar::Around around;
    around.lamps = lamps;
    around.lamps.headlights = false;
    OtherCar::Drawn drawn = moves_->draw(now, around, seconds);
    FieldCar& out = state.others.emplace_back();
    out.kind = body_->kind;
    const Matrix body = body_->rig->body(now.pose, now.shape);
    out.place = {static_cast<float>(body[12]), static_cast<float>(body[13]), static_cast<float>(body[14])};
    out.nodes.reserve(drawn.nodes.size());
    std::ranges::transform(drawn.nodes, std::back_inserter(out.nodes),
                           [](const Matrix& m) { return single(m); });
    out.glow = std::move(drawn.glow);
    out.shares = std::move(drawn.shares);
    out.ghost = static_cast<float>(kGhostOpacity * left);
}

} // namespace lcd
