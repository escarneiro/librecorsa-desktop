#include "sim/room_computers.hpp"

#include "core/jsmath.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/lap_ring.hpp"
#include "sim/race_order.hpp"
#include "sim/race_stops.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// A touch slower than this breaks nothing (m/s)
constexpr double kBreaks = 1.0;
/// Slower than this nobody rolls to a start (m/s)
constexpr double kMoves = 5.0;

std::string nameOf(std::size_t driver) {
    return "computer " + std::to_string(driver);
}

GroundPoint placeOf(const DrivenCar& car) {
    return {car.place().position.x, car.place().position.z};
}

/// Of a car that points there in the world, against the road (rad)
double askewOn(const TrackSample& road, double heading) {
    const double off = heading - js::atan2(road.tangent.x, road.tangent.z);
    return js::atan2(js::sin(off), js::cos(off));
}

/// Where on a car, from its middle, another one is that touches it: on the edge of its body
CarDamage::Hit hitFrom(const DrivenCar& car, GroundPoint other, double speed) {
    constexpr double kHalfLength = 2.5;
    const Quaternion& q = car.vehicle().state().orientation;
    const GroundPoint nose{2.0 * (q.x * q.z + q.w * q.y), 1.0 - 2.0 * (q.x * q.x + q.y * q.y)};
    const double x = other.x - car.place().position.x;
    const double z = other.z - car.place().position.z;
    const double ahead = x * nose.x + z * nose.z;
    const double left = x * nose.z - z * nose.x;
    const double size = js::max(js::max(std::abs(ahead) / kHalfLength, std::abs(left)), 1e-6);
    return {.left = left / size, .forward = ahead / size, .speed = speed, .wall = false};
}

} // namespace

void RoomComputers::start(const Start& start, DrivenCar& host, Weather* weather) {
    start_ = start;
    host_ = &host;
    now_ = {};
    going_ = rolling_ = false;
    const auto& drivers = field_.drivers();
    lets_.assign(drivers.size(), false);
    touched_.assign(drivers.size(), {});
    places_.clear();
    hold_ = {};
    lapped_ = {};
    touches_ = 0;
    untouched_ = 0.0;
    for (std::size_t i = 0; i < drivers.size(); i++) {
        drivers[i]->setSkill(start.skill);
        if (start.standing)
            drivers[i]->car().toGrid(start.places[i], true);
        else
            drivers[i]->car().toRollingStart(start.places[i], start.cars);
    }
    field_.stops.reset();
    if (const PitLane* lane = host.pitLane(); lane != nullptr && !drivers.empty()) {
        RaceStops asked{.lane = lane, .required = start.stops};
        asked.plannedLast = true;
        asked.expected = start.minutes > 0 ? lapsIn(start.minutes, field_.lapSeconds()) : start.laps;
        asked.laps = field_.raceLaps = asked.expected;
        field_.stops = std::move(asked);
    }
    DriverField::Shared shared{.guests = start.cars};
    shared.touch = [this, host = drivers.size()](std::size_t a, std::size_t b) {
        return b == host ? touchesHost(a) : touchEachOther(a, b);
    };
    field_.shared = std::move(shared);
    field_.start(start.seed, start.standing, start.damage, weather, &host);
}

bool RoomComputers::inTruce(double distance) const {
    return inOpeningTruce(distance, track_.length());
}

bool RoomComputers::lets(std::size_t driver) const {
    const ComputerDriver& it = *field_.drivers()[driver];
    return it.retired() || it.hands().lost() || it.inPits() || it.car().place().pit.has_value();
}

bool RoomComputers::touchesHost(std::size_t driver) {
    const ComputerDriver& it = *field_.drivers()[driver];
    const DrivenCar& host = *host_;
    const double mine = field_.playerClock().distance();
    const double its = it.clock().distance();
    const bool over = now_.over || field_.playerClock().finishedAt() || it.clock().finishedAt();
    const std::string name = nameOf(driver);
    TouchRules::Race race{.same = true, .racing = true, .finished = over};
    race.open = start_.touch && !over && !lapped_.lets("host", mine, name, its, track_.length()) &&
                (!start_.truce || (!inTruce(mine) && !inTruce(its)));
    race.keptApart =
        race.open && start_.truce && hold_.holds("host>" + name, placeOf(host), placeOf(it.car()));
    return judgeTouch({.ghosts = !start_.touch, .ownLets = now_.lets},
                      {.hazard = lets_[driver], .inPits = it.inPits() || it.car().place().pit.has_value()},
                      race)
        .solid;
}

bool RoomComputers::touchEachOther(std::size_t a, std::size_t b) {
    if (!start_.touch || !start_.truce)
        return start_.touch;
    const ComputerDriver& first = *field_.drivers()[a];
    const ComputerDriver& second = *field_.drivers()[b];
    return !inTruce(first.clock().distance()) && !inTruce(second.clock().distance()) &&
           !hold_.holds(nameOf(a) + ">" + nameOf(b), placeOf(first.car()), placeOf(second.car()));
}

void RoomComputers::placeOthers(std::span<const OnlineCar> others, double since) {
    std::vector<std::optional<DriverField::Guest>> now(start_.cars);
    for (const OnlineCar& car : others) {
        if (car.computer || !car.race || car.safety.silent)
            continue;
        const std::size_t place = places_.try_emplace(car.seen.id, places_.size()).first->second;
        if (place >= now.size())
            continue;
        DriverField::Guest& guest = now[place].emplace();
        guest.car = car.model;
        guest.air = car.wake;
        guest.air.s = wrap(car.wake.s + car.wake.speed * since, track_.length());
        const TrackSample road = track_.sampleAt(guest.air.s);
        const Vector3& right = road.binormal;
        const Quaternion& q = car.seen.orientation;
        const Vector3 forward = rotated({0.0, 0.0, 1.0}, q);
        const GroundPoint& velocity = car.body.velocity;
        const double heading = js::atan2(2.0 * (q.x * q.z + q.w * q.y), 1.0 - 2.0 * (q.x * q.x + q.y * q.y));
        guest.seen = {.there = true,
                      .s = guest.air.s,
                      .lateral = guest.air.lateral,
                      .speed = velocity.x * forward.x + velocity.z * forward.z,
                      .across = (velocity.x * right.x + velocity.z * right.z) /
                                orElse(js::hypot(right.x, right.z), 1.0),
                      .heading = heading,
                      .askew = askewOn(road, heading),
                      .throttle = car.seen.throttle,
                      .brake = car.seen.brake,
                      .inPits = car.safety.inPits,
                      .line = car.model != nullptr ? drivenLine(*car.model) : RacingLine::F1,
                      .distance = car.race->distance,
                      .grid = car.race->slot};
    }
    for (std::size_t i = 0; i < now.size(); i++)
        field_.setGuest(i, now[i]);
}

void RoomComputers::touchOthers(std::span<const OnlineCar> others, double since, double seconds) {
    const auto& drivers = field_.drivers();
    for (std::size_t i = 0; i < drivers.size(); i++) {
        ComputerDriver& driver = *drivers[i];
        if (driver.removed())
            continue;
        const double mine = driver.clock().distance();
        for (const OnlineCar& car : others) {
            if (car.computer)
                continue;
            ContactBody body = car.body;
            body.at.x += body.velocity.x * since;
            body.at.z += body.velocity.z * since;
            const std::string pair = std::to_string(car.seen.id);
            TouchRules::Race race{.same = car.race.has_value(), .racing = true};
            if (car.race) {
                race.finished = driver.clock().finishedAt() || car.race->finished;
                race.open = start_.touch && !race.finished &&
                            !lapped_.lets(nameOf(i), mine, pair, car.race->distance, track_.length()) &&
                            (!start_.truce || (!inTruce(mine) && !inTruce(car.race->distance)));
                race.keptApart = race.open && start_.truce &&
                                 hold_.holds(nameOf(i) + ">" + pair, placeOf(driver.car()), body.at);
            }
            if (!judgeTouch({.ghosts = !start_.touch, .ownLets = lets_[i]}, car.safety, race).solid)
                continue;
            const ContactBody own = driver.car().contactBody();
            const std::optional<Shove> shove = shoveFrom(own, body, seconds);
            if (!shove)
                continue;
            const Vector3 velocity = driver.car().vehicle().state().velocity;
            const double speed = js::hypot(velocity.x - body.velocity.x, velocity.z - body.velocity.z);
            driver.car().shove(*shove);
            touches_++;
            touched_[i] = {.car = car.seen.id, .speed = speed, .times = touched_[i].times + 1};
            if (speed > kBreaks)
                driver.bumped(hitFrom(driver.car(), body.at, speed));
        }
    }
}

void RoomComputers::lookAtOrder() {
    const auto& drivers = field_.drivers();
    std::vector<Racer> racers;
    const auto add = [&](const LapClock& clock, double speed, std::size_t slot, bool out) {
        racers.push_back({.car = racers.size(),
                          .distance = clock.distance(),
                          .speed = speed,
                          .finishedAt = clock.finishedAt(),
                          .finishLaps = clock.finishLaps(),
                          .grid = slot,
                          .out = out});
    };
    for (std::size_t i = 0; i < drivers.size(); i++)
        add(drivers[i]->clock(), drivers[i]->car().place().forwards, start_.places[i], drivers[i]->retired());
    add(field_.playerClock(), host_->place().forwards, start_.slot, false);
    for (const auto& [id, place] : places_)
        if (place < start_.cars)
            add(field_.guestClock(place), 0.0, start_.cars, false);
    putInOrder(racers, track_.length());
    field_.order.clear();
    for (const Racer& racer : racers)
        field_.order.push_back(racer.car);
}

void RoomComputers::drive(double seconds, const Now& now, std::span<const OnlineCar> others, double since,
                          Weather* weather) {
    // About as often as a picture in the web version (s)
    constexpr double kEvery = 0.01;
    now_ = now;
    if (!now.racing)
        return;
    if (!std::exchange(going_, true)) {
        rolling_ = !start_.standing && now.rolls.has_value();
        if (rolling_ && *now.rolls > kMoves) {
            std::vector<std::size_t> grid = start_.places;
            grid.push_back(start_.slot);
            field_.roll(*now.rolls, std::move(grid));
        }
    }
    const auto& drivers = field_.drivers();
    if (rolling_ && !now.rolls) {
        rolling_ = false;
        field_.green(field_.now(), false);
    }
    field_.shared->now = now.now;
    field_.shared->flag = now.flag;
    field_.shared->playerAway = now.away;
    field_.shared->safetyCar = now.safetyCar;
    if (now.lastLap)
        for (const auto& driver : drivers)
            driver->finishAfter(*now.lastLap);
    placeOthers(others, since);
    double laps = start_.minutes > 0 ? kMostTimedLaps : start_.laps;
    if (now.lastLap)
        laps = js::min(laps, *now.lastLap);
    if (field_.stops)
        field_.raceLaps = start_.minutes > 0 ? now.lastLap.value_or(field_.stops->expected) : start_.laps;
    if (field_.looksAtWeather(seconds))
        lookAtOrder();
    field_.drive(seconds, weather, laps);
    for (std::size_t i = 0; i < drivers.size(); i++)
        lets_[i] = lets(i);
    untouched_ += seconds;
    if (untouched_ > kEvery - 0.5 * kVehicleStep)
        touchOthers(others, since, std::exchange(untouched_, 0.0));
}

RoomComputers::Reading RoomComputers::reading(std::size_t driver) const {
    const ComputerDriver& it = *field_.drivers()[driver];
    const LapClock& clock = it.clock();
    Reading out{.distance = clock.distance(),
                .finishedAt = clock.finishedAt(),
                .finishLaps = clock.finishLaps(),
                .best = clock.best(),
                .last = clock.last(),
                .out = it.retired(),
                .removed = it.removed(),
                .lets = lets_[driver],
                .inPits = it.inPits() || it.car().place().pit.has_value(),
                .touched = touched_[driver].car,
                .touchSpeed = touched_[driver].speed,
                .touches = touched_[driver].times};
    if (const double limit = start_.minutes * 60.0; limit > 0.0 && now_.now >= limit)
        out.lapsAtTimeUp = clock.lapsBy(limit);
    return out;
}

} // namespace lcd
