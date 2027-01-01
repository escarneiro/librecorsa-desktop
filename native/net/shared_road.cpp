#include "net/shared_road.hpp"

#include "content/car_file.hpp"
#include "core/jsmath.hpp"
#include "net/room_race.hpp"
#include "sim/own_line.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd::net {

namespace {

/// rad/s for each turn a minute
constexpr double kPerRpm = std::numbers::pi / 30.0;
/// The packets name the wheels from the right
constexpr std::array<std::size_t, kWheels> kToldAs{1, 0, 3, 2};
/// A pedal or the wheel moved so far is somebody driving
constexpr double kHeld = 0.05;
/// Over a car's place, to look for the ground from (m)
constexpr double kAbove = 0.5;

} // namespace

SharedRoad::SharedRoad(const Track& track, const CarData& car, std::string trackId)
    : track_(track), car_(car), trackId_(std::move(trackId)) {}

void SharedRoad::setRules(Rules rules) {
    const std::string race = rules.race ? rules.race->id : std::string();
    rules_ = std::move(rules);
    if (race == guarded_)
        return;
    guarded_ = race;
    guard_.reset();
    hold_.reset();
    if (race.empty())
        return;
    if (rules_.collisions == Collisions::Protected)
        guard_.emplace();
    else if (rules_.collisions == Collisions::GhostFirstLap)
        hold_.emplace();
}

CarPacket SharedRoad::tell(const Own& own) {
    const DriveState& car = own.car;
    const double speed = std::abs(car.place.forwards);
    const bool racing = rules_.race && rules_.race->racing;
    if (guard_ && racing)
        guard_->own.update(own.seconds, {.speed = speed,
                                         .s = car.place.s,
                                         .lapLength = track_.length(),
                                         .offTrack = car.place.offTrack,
                                         .usual = [&] { return usual(car.place.s); }});
    const Vector3& at = own.pose.position;
    // On a race's grid each has a place of their own
    if (own.heldOnGrid)
        safety_.clear();
    else if (placements_ != car.placements)
        safety_.put(own.now / 1000.0);
    placements_ = car.placements;
    OwnSafety::Now now{.now = own.now / 1000.0,
                       .seconds = own.seconds,
                       .paused = own.parked,
                       .inPits = car.place.pit.has_value(),
                       .speed = speed,
                       .driven =
                           std::abs(own.pose.steering) > kHeld || car.throttle > kHeld || car.brake > kHeld,
                       .heldOnGrid = own.heldOnGrid};
    for (const GroundPoint& other : places_)
        now.nearest = js::min(now.nearest, js::hypot(other.x - at.x, other.z - at.z));
    why_ = safety_.update(now);

    CarPacket out;
    putInto(out, car, own.pose);
    if (own.parked) {
        CarPacket still;
        still.position = out.position;
        still.turn = out.turn;
        still.along = out.along;
        still.inPits = out.inPits;
        still.offTrack = out.offTrack;
        out = std::move(still);
    }
    out.hazard = (guard_ && racing && guard_->own.told()) || why_ != OwnSafety::Why::None;
    out.info.track = trackId_;
    return out;
}

std::optional<double> SharedRoad::usual(double s) {
    if (track_.data().pointToPoint)
        return std::nullopt;
    if (!pace_)
        pace_ = std::make_unique<OwnPace>(track_, drivenLine(car_), car_.autopilot.paceLimits);
    return pace_->at(s);
}

std::optional<double> SharedRoad::usualOf(const std::string& vehicle, double s) {
    if (track_.data().pointToPoint)
        return std::nullopt;
    const auto [it, fresh] = paces_.try_emplace(vehicle);
    if (fresh && hasOwnCar(vehicle)) {
        const CarData car = ownCar(vehicle);
        it->second = std::make_unique<OwnPace>(track_, drivenLine(car), car.autopilot.paceLimits);
    }
    return it->second ? std::optional(it->second->at(s)) : std::nullopt;
}

std::size_t SharedRoad::seatOf(const RemoteCar& car) {
    const Look look{car.info.vehicle.value_or(""), car.info.livery.value_or("")};
    auto seat = std::ranges::find(seats_, car.peer, &Seat::peer);
    if (seat == seats_.end() || seat->look != look) {
        if (seat != seats_.end())
            seat->peer.clear();
        seat = std::ranges::find_if(seats_,
                                    [&](const Seat& free) { return free.peer.empty() && free.look == look; });
        if (seat == seats_.end())
            seat = seats_.insert(seats_.end(), Seat{});
        *seat = Seat{.peer = car.peer, .look = look, .info = {}, .car = {}};
        changes_++;
    }
    if (seat->info != car.info) {
        // Its race changes with each lap, who it is does not
        if (seat->info.code != car.info.code || seat->info.colour != car.info.colour ||
            seat->info.name != car.info.name)
            changes_++;
        seat->info = car.info;
    }
    return static_cast<std::size_t>(seat - seats_.begin());
}

const SharedRoad::Kind& SharedRoad::kindOf(const Look& look, const CarData* data) {
    const auto [at, fresh] = kinds_.try_emplace(data != nullptr ? look.livery : look.vehicle);
    Kind& kind = at->second;
    if (!fresh)
        return kind;
    ContactBody& body = kind.body;
    // Of a car that isn't known here
    body.mass = 778.0;
    body.yawInertia = 1120.0;
    if (data != nullptr || hasOwnCar(look.vehicle)) {
        kind.car = std::make_shared<const CarData>(data != nullptr ? *data : ownCar(look.vehicle));
        const CarData& car = *kind.car;
        body.mass = car.chassis.mass;
        body.yawInertia = car.chassis.yawInertia;
        body.box = contactBoxOf(car, car.compounds[car.fitted[0]]);
    }
    return kind;
}

bool SharedRoad::inPits(const RemoteCar& car, Ground& ground) const {
    GroundHit hit;
    return car.inPits || (ground.at({car.position.x, car.position.z}, car.position.y + kAbove, hit) &&
                          hit.surface == Surface::PitLane);
}

TouchVerdict SharedRoad::judge(const RemoteCar& car, const GuardBody& own, bool pits) {
    std::optional<TouchRules::Race> race;
    if (rules_.race) {
        const Rules::Race& ours = *rules_.race;
        TouchRules::Race& it = race.emplace();
        it.same = car.info.race && car.info.race->race == ours.id;
        it.racing = ours.racing;
        it.finished = ours.racing && it.same && (ours.finished || car.info.race->finish);
        it.open =
            it.same && ours.racing && rules_.collisions != Collisions::Off && (!ours.open || ours.open(car));
        if (it.open && !it.finished) {
            const GuardBody other{.at = {car.position.x, car.position.z},
                                  .velocity = {car.velocity.x, car.velocity.z},
                                  .brake = car.brake};
            if (guard_) {
                it.keptApart = guard_->keepsApart(car.peer, own, other, car.hazard);
                it.rammed = guard_->rammed(car.peer);
            } else if (hold_) {
                it.keptApart = hold_->holds(car.peer, own.at, other.at);
            }
        }
    }
    return judgeTouch(
        {.ghosts = rules_.collisions == Collisions::Off, .ownLets = why_ != OwnSafety::Why::None},
        {.ready = car.solid,
         .silent = car.silent,
         .faltering = car.faltering,
         .hazard = car.hazard,
         .inPits = pits},
        race);
}

void SharedRoad::see(const std::vector<const RemoteCar*>& cars, const Own& own, const ModelOf& modelOf,
                     Ground& ground) {
    std::vector<bool> here(seats_.size());
    drive_.clear();
    places_.clear();
    const Vector3 still;
    const Vector3& velocity = own.parked ? still : own.pose.velocity;
    const GuardBody me{.at = {own.pose.position.x, own.pose.position.z},
                       .velocity = {velocity.x, velocity.z},
                       .brake = own.car.brake};
    touch_.reset();
    // Of who it touched last, for the sound
    if (own.car.touched.times > touched_ && own.car.touched.car > 0 &&
        static_cast<std::size_t>(own.car.touched.car) <= seats_.size()) {
        Seat& seat = seats_[static_cast<std::size_t>(own.car.touched.car) - 1];
        seat.touches += own.car.touched.times - touched_;
        if (!seat.peer.empty())
            touch_ = {.peer = seat.peer, .speed = own.car.touched.speed};
    }
    touched_ = own.car.touched.times;

    DriveState like = own.car;
    for (WheelPose& wheel : like.pose.wheels)
        wheel.spin = 0.0;
    for (const RemoteCar* const car : cars) {
        const bool elsewhere = car->info.track && *car->info.track != trackId_;
        const bool ofNoRace =
            car->computer && !(rules_.race && car->info.race && car->info.race->race == rules_.race->id);
        if (elsewhere || ofNoRace)
            continue;
        const std::size_t i = seatOf(*car);
        here.resize(seats_.size());
        here[i] = true;
        Seat& seat = seats_[i];
        seat.computer = car->computer;
        if (!car->computer)
            places_.push_back({car->position.x, car->position.z});
        const bool pits = inPits(*car, ground);
        const TouchVerdict verdict = judge(*car, me, pits);
        seat.ghost = verdict.ghost || car->silent;

        const std::optional<Built> built = modelOf(i);
        if (!built) {
            seat.car.reset();
            continue;
        }
        const double speed = js::max(0.0, car->speedKmh) / 3.6;
        const Track::Projection place = track_.project(car->position.x, car->position.z, car->along);
        OnlineCar& out = drive_.emplace_back();
        out.seen = {.id = static_cast<int>(i) + 1,
                    .position = car->position,
                    .orientation = car->turn,
                    .speedKmh = car->speedKmh,
                    .steering = js::max(-1.0, js::min(1.0, car->steering / kToldLock)),
                    .throttle = car->throttle,
                    .brake = car->brake,
                    .s = place.s,
                    .pit = pits,
                    .offTrack = car->offTrack};
        const Kind& kind = kindOf(seat.look, built->data);
        out.body = kind.body;
        out.body.at = {car->position.x, car->position.z};
        out.body.height = car->position.y;
        out.body.forward = noseOf(car->turn);
        out.body.velocity = {car->velocity.x, car->velocity.z};
        out.body.turning = -car->yawRate;
        out.wake = {place.s, place.lateral, speed};
        out.solid = verdict.solid && !own.parked;
        out.safety = {.ready = car->solid,
                      .silent = car->silent,
                      .faltering = car->faltering,
                      .hazard = car->hazard,
                      .inPits = pits};
        out.model = kind.car;
        if (rules_.race && car->info.race && car->info.race->race == rules_.race->id)
            out.race = {.distance = raceDistance(*car, place.s, track_.length()),
                        .finished = car->info.race->finish.has_value(),
                        .slot = rules_.race->slot ? rules_.race->slot(car->peer) : 0};
        if (const auto run =
                std::ranges::find(own.computers, car->peer,
                                  [](const ComputerCar& it) -> const std::string& { return it.driver.id; });
            run != own.computers.end()) {
            // It is driven here: all of it is known
            out.computer = run->place;
            seat.car = run->car;
            seat.car->pose = run->pose;
            continue;
        }

        seat.rolled = std::fmod(seat.rolled + speed * own.seconds, 1e6);
        DriveState& state =
            seat.car.emplace(replayed(out.seen, car->velocity, like, built->model, seat.rolled, 1.0, ground));
        for (std::size_t w = 0; w < kWheels; w++)
            state.wheelSpeeds[w] = state.pose.wheels[w].stand->spinSpeed =
                car->wheelSpeeds[kToldAs[w]] * kPerRpm;
        // Nobody says that their flaps are open: fast and straight ahead they are taken to be (visual-fx.ts)
        const bool straight = car->speedKmh > 250.0 && std::abs(car->steering) < 0.05;
        seat.flaps += ((straight ? 1.0 : 0.0) - seat.flaps) * js::min(1.0, own.seconds * 6.0);
        state.pose.flaps = {seat.flaps, seat.flaps};
        state.place.lateral = place.lateral;
        state.place.turning = car->yawRate;
        state.touches = seat.touches;
    }
    for (std::size_t i = 0; i < seats_.size(); i++)
        if (!here[i]) {
            seats_[i].car.reset();
            // Who is only elsewhere keeps their place too: they are known by it when they come back
            if (std::ranges::none_of(cars,
                                     [&](const RemoteCar* car) { return car->peer == seats_[i].peer; }) &&
                !std::exchange(seats_[i].peer, {}).empty())
                changes_++;
        }
}

} // namespace lcd::net
