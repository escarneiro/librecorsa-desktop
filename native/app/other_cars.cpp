#include "app/other_cars.hpp"

#include "content/shadow_casters.hpp"
#include "content/standing_car.hpp"
#include "core/matrix.hpp"
#include "render/wet_road.hpp"
#include "sim/lap_ghost.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <utility>

namespace lcd {

namespace {

// Two abreast, a row every so far (m), and the first ones so far from the player's; two of three are ahead of
// it
constexpr double kRows = 9.0;
constexpr double kNearestRow = 10.0;
constexpr double kLane = 0.2;
/// Of a wheel whose tyre isn't known (m), and how far a car's weight presses one in
constexpr double kUsualRadius = 0.33;
constexpr double kPressed = 0.006;
/// Over the middle of the road, to look for it from (m)
constexpr double kAbove = 2.0;
/// Of a ghost near the player's car: not worth drawing under it
constexpr double kLeastSeen = 0.01;
/// Farther than any car on a circuit (m)
constexpr double kNowhere = 1e9;

/// How far off cars throw up water that is drawn (m): SPRAY_REACH_M
constexpr double sprayReach(GraphicsChoice::Quality quality) {
    using Quality = GraphicsChoice::Quality;
    return quality == Quality::Low ? 90.0 : quality == Quality::Medium ? 130.0 : 170.0;
}

/// From here on the air leaves no drops on a car, but a sheet of water (m/s)
constexpr double kSheetSpeed = 50.0;

double apart(const Vector3& a, const Vector3& b) {
    return length(a - b);
}

} // namespace

Grime grimeOn(const Matrix& road, const CarGrime& grime, double speed) {
    const Vector3 at = transformed({0.0, 0.0, 0.0}, road);
    const Vector3 up = normalized(transformed({0.0, 1.0, 0.0}, road) - at);
    return {static_cast<float>(grime.dirt),
            {static_cast<float>(up.x), static_cast<float>(up.y), static_cast<float>(up.z),
             static_cast<float>(-dot(up, at))},
            static_cast<float>(grime.wet),
            static_cast<float>(std::min(1.0, std::abs(speed) / kSheetSpeed))};
}

void OtherCars::setKinds(std::vector<Kind> kinds, const Track& track) {
    cars_.clear();
    ghosts_.clear();
    models_.clear();
    shapes_.clear();
    kinds_ = std::move(kinds);
    track_ = &track;
    apart_.reset();
    s_.reset();
    for (const Kind& kind : kinds_) {
        const LoadedCar& car = *kind.car;
        OtherCarModel& model = models_.emplace_back();
        model.rig = kind.rig;
        model.wheels = &car.wheels;
        model.standIn = car.standIn ? &*car.standIn : nullptr;
        model.headlamps = &car.headlamps;
        model.extras = &car.extras;
        // Switched off, once and for all: their screens are the player's
        CarDash::Memory memory;
        model.dash = car.dash.update(memory, {}, {}, 0.0).glow;
        model.footprint = contactFootprint(car.data ? car.data->model : std::string());
        CarShape& shape = shapes_.emplace_back(car.data ? shapeOf(*car.data) : CarShape{});
        // Below it is where the model's origin is
        shape.middle -= kind.rig->axlesAhead();
    }
}

void OtherCars::add(const Worn& worn, double ahead, double lane) {
    cars_.push_back({.kind = worn.kind,
                     .paint = worn.paint,
                     .moves = OtherCar(models_[worn.kind]),
                     .ahead = ahead,
                     .lane = lane,
                     .now = {},
                     .around = {},
                     .spray = {},
                     .drawn = {}});
    seen_.assign(cars_.size(), {});
}

void OtherCars::setContent(std::vector<Kind> kinds, const std::vector<Worn>& cars, const Track& track) {
    setKinds(std::move(kinds), track);
    for (const Worn& worn : cars)
        add(worn, 0.0, 0.0);
}

void OtherCars::setContent(std::vector<Kind> kinds, std::size_t cars, const Track& track,
                           std::optional<double> apart) {
    setKinds(std::move(kinds), track);
    apart_ = apart;
    if (kinds_.empty())
        return;
    int ahead = 0;
    int behind = 0;
    for (std::size_t i = 0; i < cars; i++) {
        const std::size_t kind = i % kinds_.size();
        const std::size_t paint = i / kinds_.size() % kinds_[kind].hidden.size();
        int& place = i % 3 == 2 ? behind : ahead;
        const double away = kNearestRow + kRows / 2.0 * place;
        add({kind, paint}, i % 3 == 2 ? -away : away, place % 2 == 0 ? kLane : -kLane);
        place++;
    }
}

Traffic::Wish OtherCars::wish() const {
    Traffic::Wish out;
    for (const Kind& kind : kinds_) {
        // Without its data nobody can drive it
        if (!kind.car->data)
            return {};
        out.kinds.push_back(*kind.car->data);
    }
    out.cars = cars_.size();
    out.apart = apart_;
    return out;
}

ReplayedModel OtherCars::model(std::size_t car) const {
    const std::size_t kind = cars_[car].kind;
    const std::optional<CarData>& data = kinds_[kind].car->data;
    return {.rig = *models_[kind].rig,
            .wheels = *models_[kind].wheels,
            .middle = shapes_[kind].middle,
            .lock = data ? data->chassis.steeringLock * (std::numbers::pi / 180.0) : 0.0};
}

OtherCars::Seated OtherCars::seated(std::size_t car) const {
    const std::size_t kind = cars_[car].kind;
    return {.car = *kinds_[kind].car, .rig = *models_[kind].rig, .shape = shapes_[kind]};
}

void OtherCars::follow(Car& car, const DriveThread::Other& driven) const {
    const DriveState& state = *driven.state;
    OtherCarNow& now = car.now;
    now.pose = driven.pose;
    now.shape = shapes_[car.kind];
    now.speed = state.place.forwards;
    now.throttle = state.throttle;
    now.brake = state.brake;
    now.steer = 0.5 * (now.pose.wheels[kLeftFront].steer + now.pose.wheels[kRightFront].steer);
    now.gear = state.gear;
    now.rpm = state.engineRpm;
    now.wheelSpeed =
        std::accumulate(state.wheelSpeeds.begin(), state.wheelSpeeds.end(), 0.0) / double{kWheels};
    for (std::size_t i = 0; i < kWheels; i++)
        now.tyreDirt[i] = state.tyres[i].dirt;
}

void OtherCars::stand(Car& car, const PodiumSet::Slot& slot, Ground& ground) const {
    const OtherCarModel& model = models_[car.kind];
    // As dirty, in the same gear: the driver's hand stays on the lever
    OtherCarNow& now = car.now;
    now.pose = standingCar(*model.rig, *model.wheels, slot.position, slot.turn, ground);
    now.shape.middle = 0.0;
    now.speed = now.throttle = now.brake = now.steer = 0.0;
    now.wheelSpeed = 0.0;
}

void OtherCars::place(Car& car, double s, const Player& player, Ground& ground) const {
    const OtherCarModel& model = models_[car.kind];
    const double lap = track_->length();
    const TrackSample road = track_->sampleAt(std::fmod(std::fmod(s, lap) + lap, lap));
    const Vector3 middle = road.position + road.binormal * (car.lane * road.width);
    const Vector3 ahead = normalized(Vector3{road.tangent.x, 0.0, road.tangent.z});
    const Vector3 left = cross({0.0, 1.0, 0.0}, ahead);

    OtherCarNow& now = car.now;
    now = {};
    now.shape.middle = -model.rig->axlesAhead();
    const TyreSeating::Wheels wheels = model.rig->seatedWheels(model.wheels->tyres());
    std::array<Vector3, kWheels> feet;
    std::array<Vector3, kWheels> hubs;
    for (std::size_t i = 0; i < kWheels; i++) {
        const Vector3 usual{i % 2 == 0 ? 0.75 : -0.75, kUsualRadius, i < 2 ? 1.3 : -1.3};
        hubs[i] = wheels[i] ? wheels[i]->centre : usual;
        hubs[i].z += now.shape.middle;
        feet[i] = middle + left * hubs[i].x + ahead * hubs[i].z;
        GroundHit hit;
        if (ground.at({feet[i].x, feet[i].z}, middle.y + kAbove, hit))
            feet[i].y = hit.height;
    }
    const Vector3 front = (feet[kLeftFront] + feet[kRightFront]) * 0.5;
    const Vector3 rear = (feet[kLeftRear] + feet[kRightRear]) * 0.5;
    const Vector3 z = normalized(front - rear);
    const Vector3 across = feet[kLeftFront] + feet[kLeftRear] - feet[kRightFront] - feet[kRightRear];
    const Vector3 y = normalized(cross(z, across));
    const Vector3 x = cross(y, z);
    CarPose& pose = now.pose;
    pose.orientation =
        rotationOf({x.x, x.y, x.z, 0.0, y.x, y.y, y.z, 0.0, z.x, z.y, z.z, 0.0, 0.0, 0.0, 0.0, 1.0});
    const double share = -hubs[kLeftRear].z / (hubs[kLeftFront].z - hubs[kLeftRear].z);
    pose.position = rear + (front - rear) * share;
    pose.velocity = z * player.speed;
    // As far round as the bend asks of its wheels
    now.steer = -std::atan(road.curvature * (hubs[kLeftFront].z - hubs[kLeftRear].z));
    pose.steering = player.steering;
    now.speed = player.speed;
    now.throttle = player.throttle;
    now.brake = player.brake;
    const Quaternion back = inverted(pose.orientation);
    for (std::size_t i = 0; i < kWheels; i++) {
        const std::optional<TyreSection>& tyre = model.wheels->tyres()[i];
        const double radius = tyre ? tyre->radius : kUsualRadius;
        WheelPose& wheel = pose.wheels[i];
        wheel.steer = i < 2 ? now.steer : 0.0;
        wheel.road = feet[i].y;
        TyreStand stand;
        stand.foot = rotated(feet[i] - pose.position, back);
        stand.hub = {hubs[i].x, stand.foot.y + radius - kPressed, hubs[i].z};
        stand.radius = radius;
        stand.pressed = kPressed;
        stand.onRoad = true;
        stand.spinSpeed = player.speed / radius;
        wheel.hubHeight = (rotated(stand.hub, pose.orientation) + pose.position).y;
        wheel.stand = stand;
    }
}

void OtherCars::advance(const Player& player, std::span<const std::optional<DriveThread::Other>> driven,
                        const Podium* podium, const Around& around, Ground& ground, TyreSpray& spray,
                        double seconds) {
    if (cars_.empty())
        return;
    s_ = track_->project(player.position.x, player.position.z, s_).s;
    const bool high = around.quality == GraphicsChoice::Quality::High;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        Car& car = cars_[i];
        const DriveThread::Other* own = i < driven.size() && driven[i] ? &*driven[i] : nullptr;
        const PodiumSet::Slot* slot = podium != nullptr ? podium->slotOf(i) : nullptr;
        car.there = podium != nullptr ? slot != nullptr : driven.empty() || own != nullptr;
        if (!car.there) {
            // It takes no other's place in the picture
            seen_[i].toCamera = seen_[i].toPlayer = kNowhere;
            continue;
        }
        if (slot != nullptr)
            stand(car, *slot, ground);
        else if (own != nullptr)
            follow(car, *own);
        else
            place(car, *s_ + car.ahead, player, ground);
        car.moves.advance(car.now, seconds);
        const Vector3& at = car.now.pose.position;
        seen_[i].toCamera = apart(at, around.camera);
        seen_[i].toPlayer = apart(at, player.position);
    }
    chooseDrawn(seen_, around.most.value_or(usualMostCars(high)), around.now);
    const bool low = around.quality == GraphicsChoice::Quality::Low;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        Car& car = cars_[i];
        const double away = seen_[i].toPlayer;
        car.plainer = car.moves.plainer(away, low);
        car.around = {.lamps = around.lamps,
                      .wetness = around.wetness,
                      .rain = around.rain,
                      .toPlayer = away,
                      .ground = low ? nullptr : &ground};
        car.drawn.reset();
        if (!seen_[i].drawn || !car.there)
            continue;
        car.drawn = car.moves.draw(car.now, car.around, seconds);
        if (isGhost(i))
            continue;
        if (const auto water = car.moves.sprays(car.now, car.around, sprayReach(around.quality)))
            spray.throwUp(seconds, *water, around.water, car.spray);
    }
}

std::vector<OtherCars::Seen> OtherCars::seen() const {
    std::vector<Seen> out;
    for (std::size_t i = 0; i < cars_.size(); i++)
        if (cars_[i].there)
            out.push_back({.car = i, .pose = &cars_[i].now.pose, .drawn = cars_[i].drawn.has_value()});
    return out;
}

void OtherCars::show(SceneState& state, double seconds) {
    const Vec3& at = state.camera.position;
    const Vector3 eye{at[0], at[1], at[2]};
    const bool mirrors = WetRoad(state.water).mirrorsLamps();
    for (std::size_t i = 0; i < cars_.size(); i++) {
        Car& car = cars_[i];
        if (!car.drawn)
            continue;
        const double shows = isGhost(i) ? ghostFade(seen_[i].toPlayer) : 1.0;
        if (shows <= kLeastSeen)
            continue;
        OtherCar::Drawn& drawn = *car.drawn;
        const OtherCarModel& model = models_[car.kind];
        FieldCar& out = state.others.emplace_back();
        out.kind = car.kind;
        out.paint = car.paint;
        const Matrix body = model.rig->body(car.now.pose, car.now.shape);
        out.place = {static_cast<float>(body[12]), static_cast<float>(body[13]),
                     static_cast<float>(body[14])};
        out.nodes.reserve(drawn.nodes.size());
        std::ranges::transform(drawn.nodes, std::back_inserter(out.nodes),
                               [](const Matrix& m) { return single(m); });
        out.hidden = kinds_[car.kind].hidden[car.paint];
        if (from_ && &car == &cars_[from_->car]) {
            const auto leaveOut = [&out](const std::vector<std::size_t>& nodes) {
                out.hidden.insert(out.hidden.end(), nodes.begin(), nodes.end());
            };
            const auto leaves = [&](const auto& driver) {
                if (from_->cockpit)
                    leaveOut(driver.head());
                if (from_->bodyGone)
                    leaveOut(driver.body());
            };
            if (model.rig->driver())
                leaves(*model.rig->driver());
            else if (model.standIn != nullptr)
                leaves(*model.standIn);
        }
        out.glow = std::move(drawn.glow);
        out.shares = std::move(drawn.shares);
        out.tyres = std::move(drawn.tyres);
        out.grime = grimeOn(drawn.road, drawn.grime, car.now.speed);
        out.plainer = car.plainer;
        if (isGhost(i)) {
            out.ghost = static_cast<float>(kGhostOpacity * shows);
            continue;
        }
        state.othersFootprints.push_back(
            {single(drawn.road),
             {static_cast<float>(model.footprint[0]), static_cast<float>(model.footprint[1])}});
        for (const TyrePatch& patch : drawn.patches)
            state.tyreFootprints.push_back(
                {single(patch.place),
                 {static_cast<float>(patch.across), static_cast<float>(patch.along)},
                 static_cast<float>(patch.darkness)});
        const std::vector<LampFlare> flares = car.moves.flares(car.now, car.around, eye, seconds);
        state.flares.insert(state.flares.end(), flares.begin(), flares.end());
        if (mirrors) {
            const std::vector<RoadLamp> lamps = car.moves.roadLamps(car.now, car.around);
            state.roadLamps.insert(state.roadLamps.end(), lamps.begin(), lamps.end());
        }
        if (const std::optional<RoadBeam> beam = car.moves.roadBeam(car.now, car.around))
            state.roadBeams.push_back(*beam);
    }
}

} // namespace lcd
