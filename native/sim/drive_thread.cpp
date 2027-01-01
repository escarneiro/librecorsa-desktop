#include "sim/drive_thread.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace lcd {

namespace {

/// Simulated seconds made up for at once. What is left of a longer stop is missed.
constexpr double kMostAtOnce = 0.25;
/// Away from a state's own moment (s)
constexpr double kFarthestCarried = 0.05;
/// Slower than that nobody feels another car (m/s)
constexpr double kFelt = 1.5;
/// Between looks at whether to go on
constexpr auto kPausedWait = std::chrono::milliseconds(4);
/// At a time, for a lap measured meanwhile
constexpr auto kPausedWork = std::chrono::milliseconds(6);

/// The newest input, with the gear changes of the one before, which no step has made yet
PlayerInput following(const PlayerInput& before, PlayerInput now) {
    now.shiftUp = now.shiftUp || before.shiftUp;
    now.shiftDown = now.shiftDown || before.shiftDown;
    now.neutral = now.neutral || before.neutral;
    if (now.select == 0)
        now.select = before.select;
    return now;
}

void clearShifts(PlayerInput& input) {
    input.shiftUp = input.shiftDown = input.neutral = false;
    input.select = 0;
}

double seconds(DriveThread::Clock::duration time) {
    return std::chrono::duration<double>(time).count();
}

} // namespace

DriveThread::DriveThread(const CarData& car, const Track& track, double pace, Ground* ground,
                         const Walls* walls, const Traffic::Wish& others)
    : pace_(pace), shape_(shapeOf(car)), track_(track), car_(car, track, ground, walls),
      crew_(car_,
            [chance = std::mt19937(std::random_device{}())]() mutable {
                return std::uniform_real_distribution<>(0.0, 1.0)(chance);
            }),
      others_(others, track, ground, walls, car_.edges()), online_(track.length()), limits_(car_, track) {
    car_.usePhysics(otherPhysicsFor(car));
    otherPhysics_ = car_.vehicle().otherPhysics();
    others_.setPlayerDamage(crew_.damage());
    publish(Clock::now(), true, true);
    thread_ = std::thread([this] { run(); });
}

DriveThread::~DriveThread() {
    stopping_ = true;
    thread_.join();
    const std::lock_guard lock(forceLock_);
    releaseForce();
}

void DriveThread::set(const PlayerInput& input, std::optional<double> rim) {
    const std::lock_guard lock(orders_);
    given_ = following(given_, input);
    givenAt_ = Clock::now();
    givenRim_ = rim;
}

void DriveThread::setForce(ForceOutput* output, const FfbSettings& settings) {
    const std::lock_guard lock(forceLock_);
    releaseForce();
    forceOutput_ = output;
    force_.settings = settings;
}

void DriveThread::setForceSettings(const FfbSettings& settings) {
    const std::lock_guard lock(forceLock_);
    force_.settings = settings;
}

void DriveThread::resetForceMeter() {
    const std::lock_guard lock(forceLock_);
    force_.resetMeter();
}

void DriveThread::releaseForce() {
    if (forceOutput_ != nullptr)
        forceOutput_->release();
    if (std::exchange(feeling_, false))
        force_.reset();
}

void DriveThread::ask(std::function<void(DrivenCar&)> change) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, change = std::move(change)] { change(car_); });
}

void DriveThread::askCrew(std::function<void(PitCrew&)> change) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, change = std::move(change)] { change(crew_); });
}

void DriveThread::startOthers(std::uint32_t seed, DamageLevel damage) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, seed, damage] {
        session_.reset();
        others_.start(car_, seed, damage);
        othersOut_ = true;
        forgetReplay();
    });
}

void DriveThread::setRealism(const Realism& realism, bool coldStarts) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, realism, coldStarts] {
        car_.vehicle().realism = realism;
        car_.coldStarts = coldStarts;
        others_.setRealism(realism);
    });
}

void DriveThread::startRace(std::uint32_t seed, const RaceSetup& setup, const std::optional<Qualified>& qualified) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, seed, setup, qualified] { beginRace(seed, setup, qualified); });
}

void DriveThread::beginRace(std::uint32_t seed, const RaceSetup& setup, const std::optional<Qualified>& qualified) {
    session_.reset();
    crew_.newRun();
    crew_.damage().level = setup.damage;
    others_.startRace(car_, seed, setup, qualified);
    othersOut_ = true;
    race_.reset();
    forgetReplay();
}

void DriveThread::startQualifying(double seconds, std::uint32_t seed, const RaceSetup& setup) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, seconds, seed, setup] {
        // Alone, where nobody has to start anew for a scratch
        crew_.damage().level = DamageLevel::Off;
        crew_.newRun();
        car_.toFlyingStart();
        session_.reset(new Session{
            .clock = QualifyingClock(seconds), .usual = UsualLap(car_), .seed = seed, .setup = setup});
    });
}

void DriveThread::endQualifying() {
    const std::lock_guard lock(orders_);
    asked_.push_back([this] {
        if (!session_)
            return;
        session_->clock.end();
        session_->ended = true;
    });
}

void DriveThread::measureUsualLap() {
    const std::lock_guard lock(orders_);
    asked_.push_back([this] { measured_ = std::make_unique<UsualLap>(car_); });
}

void DriveThread::qualify() {
    // Some four times as fast as the drive
    if (measured_)
        measured_->drive(1);
    if (!session_)
        return;
    // A frame of it for each of the player's steps is some four times as fast
    session_->usual.drive(1);
    const LapTimes& times = car_.times();
    if (session_->clock.update(kVehicleStep, {.laps = times.lap,
                                              .last = times.last,
                                              .lastCounts = times.lastCounts,
                                              .now = times.now,
                                              .deleted = !times.counts,
                                              .autopilot = car_.autopilotDrives}) == QualifyingClock::Stage::Done)
        session_->ended = true;
}

void DriveThread::finishQualifying() {
    // Of the others' lap at once: some milliseconds
    constexpr int kFrames = 40;
    if (!session_->usual.drive(kFrames))
        return;
    Qualified made{.best = session_->clock.best(), .usual = session_->usual.time()};
    // That lap is a dry one: in the rain they are slower
    if (made.usual && car_.weather())
        made.usual = js::round(*made.usual / js::max(0.5, paceIn(*car_.weather(), car_, track_)));
    beginRace(session_->seed, RaceSetup(session_->setup), made);
}

void DriveThread::setOnline(std::vector<OnlineCar> cars, Clock::time_point moment) {
    const std::lock_guard lock(orders_);
    onlineGiven_.emplace(std::move(cars), seconds(moment - began_));
}

void DriveThread::startOwnRace(const OwnRace::Start& start) {
    const std::lock_guard lock(orders_);
    // The last race's
    ownGiven_.reset();
    asked_.push_back([this, start] {
        session_.reset();
        qualifying_.reset();
        crew_.newRun();
        crew_.damage().level = start.damage;
        own_.emplace(start);
        own_->place(car_, crew_.stops().lane());
        others_.leaveRoom();
        if (start.computers != nullptr && !start.backAt)
            others_.startRoom(car_, start.computers->car, start.computers->start);
        placements_++;
        race_.reset();
        forgetReplay();
    });
}

void DriveThread::setOwnRace(OwnRace::Now now, std::optional<Clock::time_point> lights,
                             std::optional<Clock::time_point> starts) {
    if (lights)
        now.lights = seconds(*lights - began_);
    if (starts)
        now.starts = seconds(*starts - began_);
    const std::lock_guard lock(orders_);
    ownGiven_ = std::move(now);
}

void DriveThread::sendToBox() {
    const std::lock_guard lock(orders_);
    asked_.push_back([this] {
        if (!own_)
            return;
        if (const PitLane* lane = crew_.stops().lane())
            car_.toPitBox(boxOf(*lane, own_->start().slot, own_->start().cars));
        else
            car_.toPlace(car_.place().s);
        limits_.moved();
        own_->spoil();
        placements_++;
    });
}

void DriveThread::endOwnRace() {
    const std::lock_guard lock(orders_);
    ownGiven_.reset();
    asked_.push_back([this] {
        own_.reset();
        others_.leaveRoom();
        race_.reset();
        car_.heldOnGrid = false;
        car_.vehicle().racing = false;
    });
}

void DriveThread::setQualifying(const std::optional<QualifyingReading>& reading) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, reading] { qualifying_ = reading; });
}

void DriveThread::setPaused(bool paused) {
    paused_ = paused;
}

const DriveState& DriveThread::state() {
    return published_.read().drive;
}

CarPose DriveThread::pose(Clock::time_point moment) {
    const Published& newest = published_.read();
    if (newest.waits)
        return newest.drive.pose;
    return carriedOn(newest.drive, later(newest, moment));
}

double DriveThread::lapTime(Clock::time_point moment) {
    const Published& newest = published_.read();
    return newest.drive.times.now / 1000.0 + (newest.waits ? 0.0 : later(newest, moment));
}

double DriveThread::later(const Published& than, Clock::time_point moment) const {
    return std::clamp(seconds(moment - than.moment) * pace_, -kFarthestCarried, kFarthestCarried);
}

std::vector<std::optional<DriveThread::Other>> DriveThread::others(Clock::time_point moment) {
    const Published& newest = published_.read();
    std::vector<std::optional<Other>> out;
    for (const std::optional<DriveState>& car : newest.others) {
        std::optional<Other>& other = out.emplace_back();
        if (car)
            other = {.state = &*car,
                     .pose = newest.waits ? car->pose : carriedOn(*car, later(newest, moment))};
    }
    return out;
}

std::vector<DriveThread::Computer> DriveThread::computers(Clock::time_point moment) {
    const Published& newest = published_.read();
    std::vector<Computer> out;
    for (const Published::Computer& is : newest.computers) {
        Computer& computer = out.emplace_back(Computer{.car = {}, .race = is.race});
        if (is.car)
            computer.car = {.state = &*is.car,
                            .pose = newest.computersWait ? is.car->pose
                                                         : carriedOn(*is.car, later(newest, moment))};
    }
    return out;
}

void DriveThread::lookAtReplay(const std::function<void(const Replay&)>& look) const {
    const std::lock_guard lock(replayLock_);
    look(replay_);
}

DriveStats DriveThread::stats() const {
    const std::uint64_t made = made_;
    return {.steps = made,
            .missed = missed_,
            .late = late_,
            .longestDelayMs = longestDelayMs_,
            .stepMs = made > 0 ? busySeconds_ * 1000.0 / static_cast<double>(made) : 0.0};
}

bool DriveThread::takeOrders() {
    std::vector<std::function<void()>> asked;
    std::optional<std::pair<std::vector<OnlineCar>, double>> online;
    std::optional<OwnRace::Now> own;
    bool driven = false;
    {
        const std::lock_guard lock(orders_);
        asked.swap(asked_);
        online = std::exchange(onlineGiven_, std::nullopt);
        own = std::exchange(ownGiven_, std::nullopt);
        input_ = following(input_, given_);
        clearShifts(given_);
        driven = givenAt_ && seconds(Clock::now() - *givenAt_) < kQuietSeconds;
        if (!givenRim_)
            rim_.reset();
        else if (givenAt_)
            rim_.add(*givenRim_, seconds(*givenAt_ - began_));
    }
    if (online)
        online_.give(std::move(online->first), online->second);
    for (const auto& change : asked)
        change();
    // It is about the race that these may have begun
    if (own && own_)
        own_->set(*std::move(own));
    return driven;
}

void DriveThread::drive(std::uint64_t steps, const std::function<double(std::uint64_t)>& moment) {
    for (std::uint64_t i = 0; i < steps; i++) {
        if (session_ && session_->ended) {
            // The car stands still meanwhile
            finishQualifying();
            feel(std::nullopt);
            return;
        }
        Race* const race = others_.race();
        if (own_) {
            own_->step(moment(i));
            car_.vehicle().racing = own_->races();
            own_->judgeFlaps(car_);
        } else if (race == nullptr) {
            // Nothing may ask a race that is gone
            car_.vehicle().flapRules.earned = nullptr;
            car_.vehicle().flapRules.barred = false;
            car_.raceAids = {};
        }
        const bool over = own_ ? own_->now().over || own_->now().out
                               : race != nullptr && race->phase() == RaceState::Phase::Finished;
        // What its battery may take is another
        car_.againstTime = session_ != nullptr || qualifying_.has_value();
        coolDown_.update(car_, track_, over, over && (own_ ? own_->now().out : race->playerIsOut()),
                         kVehicleStep);
        const bool held = own_ ? !own_->started() : race != nullptr && race->holdsPlayer();
        car_.heldOnGrid = own_ ? own_->holds() : held && race->byHand() && !race->gridStands();
        if (race != nullptr)
            race->pedals = {.throttle = input_.throttle, .clutch = input_.clutch};
        rollUp(race);
        crew_.stops().inRace(stopsAskedBy(race));
        online_.drive(car_, moment(i), others_.room() == nullptr);
        for (const OnlineCars::Touch& touch : online_.touches())
            hitBy(touch.car, touch.speed);
        if (coolDown_.active())
            crew_.drive(kVehicleStep, coolDown_.input());
        else if (!held || car_.heldOnGrid)
            crew_.drive(kVehicleStep, input_, towHeld_);
        if (crew_.placed())
            placements_++;
        driveOthers(moment(i), false, held);
        judge(moment(i));
        qualify();
        steps_++;
        record(moment(i));
        feel(moment(i));
        clearShifts(input_);
    }
}

void DriveThread::driveAlone(std::uint64_t steps, const std::function<double(std::uint64_t)>& moment) {
    for (std::uint64_t i = 0; i < steps; i++) {
        own_->step(moment(i));
        driveOthers(moment(i), true, true);
    }
}

void DriveThread::driveOthers(double moment, bool away, bool held) {
    const std::optional<double> wall = held ? std::nullopt : crew_.wallBroke();
    if (others_.room() == nullptr) {
        others_.drive(kVehicleStep, wall);
        return;
    }
    const std::optional<OnlineCars::Given> given = online_.given(moment);
    others_.driveRoom(kVehicleStep, own_->forComputers(moment, away),
                      given ? given->cars : std::span<const OnlineCar>(), given ? given->since : 0.0, wall);
    hitByComputers();
}

void DriveThread::hitByComputers() {
    touchedComputer_ = false;
    const std::size_t player = others_.drivers().size();
    for (const Incident& incident : others_.room()->incidents()) {
        if (incident.kind != Incident::Kind::Contact || (incident.car != player && incident.other != player))
            continue;
        const int car = online_.computer(incident.car != player ? incident.car : incident.other).value_or(0);
        moments_.touched(car);
        // The field has seen to what it broke
        touched_ = {.times = touched_.times + 1, .speed = incident.speed, .car = car};
        if (incident.speed > kFelt) {
            touchedSoFar_.contacts++;
            touchedSoFar_.contactSpeed = incident.speed;
            touchedComputer_ = true;
        }
    }
}

void DriveThread::hitBy(int car, double speed) {
    // Slower than this it breaks nothing (m/s)
    constexpr double kBreaks = 2.0;
    touched_ = {.times = touched_.times + 1, .speed = speed, .car = car};
    // Where it was hit nobody says: at the front, as in the web version
    if (own_ && own_->races() && speed > kBreaks && crew_.damage().level != DamageLevel::Off)
        crew_.damage().hit({.left = 0.0, .forward = 2.0, .speed = speed, .wall = false});
}

ReplayCar replayCarOf(int id, const DrivenCar& car) {
    const CarPlace& place = car.place();
    const Vehicle& vehicle = car.vehicle();
    return {.id = id,
            .position = place.position,
            .orientation = vehicle.state().orientation,
            .speedKmh = js::max(0.0, car.pace() * 3.6),
            .steering = car.steering(),
            .throttle = vehicle.lastInput().throttle,
            .brake = vehicle.lastInput().brake,
            .gear = vehicle.state().drive.gear,
            .rpm = vehicle.engineRpm(),
            .s = place.s,
            .pit = place.pit.has_value(),
            .offTrack = place.offTrack};
}

DrivenCar::Before placeOf(const ReplayCar& car) {
    const Quaternion& q = car.orientation;
    const double length = js::hypot(q.x, q.y, q.z, q.w);
    const double size = length > 0.0 ? length : 1.0;
    const double x = q.x / size;
    const double y = q.y / size;
    const double z = q.z / size;
    const double w = q.w / size;
    DrivenCar::Before out{.where = {car.position.x, car.position.z},
                          .heading = js::atan2(2.0 * (x * z + w * y), 1.0 - 2.0 * (x * x + y * y)),
                          .s = car.s,
                          .speed = js::max(0.0, car.speedKmh / 3.6),
                          .inPits = car.pit};
    if (car.lap) {
        out.lap = car.lap;
        out.outLap = car.outLap;
    }
    return out;
}

void DriveThread::flashback(double time) {
    const std::lock_guard lock(orders_);
    asked_.push_back([this, time] { goBackTo(time); });
}

void DriveThread::goBackTo(double time) {
    const Race* const race = others_.race();
    if (session_ || own_ || recorded_ == 0 || (race != nullptr && race->phase() != RaceState::Phase::Racing))
        return;
    std::vector<ReplayCar> cars;
    std::vector<Replay::Lap> laps;
    {
        const std::lock_guard lock(replayLock_);
        cars = replay_.at(time);
        laps = replay_.laps();
    }
    const auto mine = std::ranges::find(cars, ReplayCar::kPlayer, &ReplayCar::id);
    if (mine == cars.end())
        return;
    const double seconds = js::max(0.0, static_cast<double>(recorded_ - 1) * kVehicleStep - time);
    const LapTimes before = car_.times();
    std::vector<std::optional<DriverField::Before>> were(others_.drivers().size() + 1);
    for (const ReplayCar& car : cars) {
        const auto i = car.id == ReplayCar::kPlayer ? were.size() - 1 : static_cast<std::size_t>(car.id - 1);
        if (i < were.size())
            were[i] = {.place = placeOf(car), .distance = car.distance};
    }
    DrivenCar::Before me = were.back()->place;
    // Its number isn't in the replay: that of the lap which came after it
    if (mine->outLap)
        me.lap = laps.empty() ? before.lap : laps.front().lap;
    car_.autopilotDrives = false;
    car_.goBackTo(me);
    if (othersOut_)
        others_.goBack(seconds, were);
    if (race == nullptr) {
        while (!brokenSince_.empty() && brokenSince_.back().first > time)
            brokenSince_.pop_back();
        crew_.goBack(brokenSince_.empty() ? CarDamage::Parts{} : brokenSince_.back().second);
    } else {
        // The field has put it back
        crew_.goBack(CarDamage::Parts(crew_.damage().parts()));
    }
    limits_.goBack(seconds, before);
    race_.reset();
    clearShifts(input_);
    moments_.reset();
    recorded_ = static_cast<std::uint64_t>(std::llround(time / kVehicleStep)) + 1;
    {
        const std::lock_guard lock(replayLock_);
        replay_.forgetAfter(time);
    }
    feel(std::nullopt);
}

void DriveThread::record(double moment) {
    // Steps
    constexpr auto kEvery = static_cast<std::uint64_t>(1.0 / (kVehicleStep * Replay::kRate) + 0.5);
    // The flag ends it
    if (coolDown_.active())
        return;
    const auto& drivers = others_.drivers();
    if (othersOut_)
        for (const Incident& incident : others_.incidents()) {
            if (incident.kind != Incident::Kind::Contact)
                continue;
            for (const std::size_t car : {incident.car, incident.other}) {
                if (car < drivers.size()) {
                    moments_.touched(static_cast<int>(car) + 1);
                } else if (incident.speed > kFelt) {
                    touchedSoFar_.contacts++;
                    touchedSoFar_.contactSpeed = incident.speed;
                }
            }
        }
    for (const OnlineCars::Touch& touch : online_.touches()) {
        moments_.touched(touch.car);
        if (touch.speed > kFelt) {
            touchedSoFar_.contacts++;
            touchedSoFar_.contactSpeed = touch.speed;
        }
    }
    if (others_.race() == nullptr &&
        (brokenSince_.empty() || brokenSince_.back().second != crew_.damage().parts()))
        brokenSince_.emplace_back(static_cast<double>(recorded_) * kVehicleStep, crew_.damage().parts());
    if (recorded_++ % kEvery != 0)
        return;
    const auto standing = [this](std::size_t car) -> const RaceState::Standing* {
        if (race_ == nullptr)
            return nullptr;
        const auto found = std::ranges::find(race_->order, car, &RaceState::Standing::car);
        return found != race_->order.end() ? &*found : nullptr;
    };
    const auto player = [this]() -> const RaceState::Standing* {
        if (race_ == nullptr)
            return nullptr;
        const auto found = std::ranges::find_if(race_->order, &RaceState::Standing::player);
        return found != race_->order.end() ? &*found : nullptr;
    };
    recordedCars_.clear();
    bests_.clear();
    const LapTimes& times = car_.times();
    ReplayCar me = replayCarOf(ReplayCar::kPlayer, car_);
    me.lap = times.lap;
    me.outLap = times.outLap;
    const RaceState::Standing* mine = own_ ? player() : standing(drivers.size());
    if (mine != nullptr)
        me.distance = mine->distance;
    recordedCars_.push_back(me);
    bests_.push_back(mine != nullptr && mine->best ? mine->best : times.best);
    for (std::size_t i = 0; othersOut_ && i < drivers.size(); i++) {
        if (drivers[i]->removed())
            continue;
        ReplayCar car = replayCarOf(static_cast<int>(i) + 1, drivers[i]->car());
        const RaceState::Standing* its = standing(i);
        // Out of a race nobody counts its laps
        bests_.push_back(its != nullptr ? its->best : std::nullopt);
        if (its != nullptr) {
            car.distance = its->distance;
            car.pit = its->inPits;
        }
        recordedCars_.push_back(car);
    }
    for (ReplayCar car : online_.seen(moment)) {
        const RaceState::Standing* its = standing(static_cast<std::size_t>(car.id - 1));
        if (its != nullptr)
            car.distance = its->distance;
        recordedCars_.push_back(car);
        bests_.push_back(its != nullptr ? its->best : std::nullopt);
    }
    touchedSoFar_.walls = car_.wallImpacts();
    touchedSoFar_.wallSpeed = car_.lastImpact() ? car_.lastImpact()->speed : 0.0;
    const double time = static_cast<double>(recorded_ - 1) * kVehicleStep;
    const std::lock_guard lock(replayLock_);
    replay_.record(time, recordedCars_);
    moments_.record(time, recordedCars_, touchedSoFar_, bests_, replay_);
    replay_.recordDamage(time, crew_.damaged());
}

void DriveThread::forgetReplay() {
    moments_.reset();
    recorded_ = 0;
    brokenSince_.clear();
    const std::lock_guard lock(replayLock_);
    replay_.clear();
}

void DriveThread::followRun() {
    const std::optional<LimitsRules> rules = limitsRules();
    const bool same = limits_.limits().inRace() == rules.has_value();
    const bool sameRun = std::exchange(run_, crew_.runs()) == crew_.runs();
    if (!sameRun)
        forgetReplay();
    if (sameRun && same)
        return;
    limits_.newRun(rules);
}

std::optional<LimitsRules> DriveThread::limitsRules() {
    if (own_)
        return own_->start().limits;
    return others_.race() != nullptr ? std::optional(others_.race()->setup().limits) : std::nullopt;
}

std::optional<PitStops::Asked> DriveThread::stopsAskedBy(const Race* race) {
    if (own_ && crew_.stops().lane() != nullptr)
        return PitStops::Asked{.required = own_->start().stops,
                               .twoCompounds = false,
                               .box = boxOf(*crew_.stops().lane(), own_->start().slot, own_->start().cars),
                               .tyres = car_.compound()};
    if (race == nullptr || !race->stops())
        return std::nullopt;
    const RaceStops& asked = *race->stops();
    return PitStops::Asked{.required = asked.required,
                           .twoCompounds = asked.asksTwoCompounds(),
                           .box = boxOf(*asked.lane, 0, race->grid().size()),
                           .tyres = car_.compound()};
}

void DriveThread::judge(double moment) {
    // s
    constexpr double kSpeedingInPits = 5.0;
    followRun();
    if (own_) {
        judgeOwnRace(moment);
        return;
    }
    Race* const race = others_.race();
    if (race != nullptr && crew_.speeding() && !race->holdsPlayer())
        race->penalise(kSpeedingInPits, RaceFault::PitSpeeding, crew_.pit().value_or(PitReading{}).limitKmh);
    if (race != nullptr)
        race->judgeStops(crew_.stops().made(), crew_.stops().used());
    if (crew_.placed())
        limits_.moved();
    limits_.judge(kVehicleStep, race);
}

void DriveThread::judgeOwnRace(double moment) {
    own_->judge(kVehicleStep, car_, track_.length(), {.throttle = input_.throttle, .clutch = input_.clutch});
    if (crew_.speeding())
        own_->speeding(crew_.pit().value_or(PitReading{}).limitKmh);
    if (crew_.placed())
        limits_.moved();
    const RaceState* const race = own_->now().race.get();
    const std::optional<OnlineCars::Given> seen = online_.given(moment);
    const PlayerLimits::InRace its{
        .racing = own_->races(),
        .position = race != nullptr && race->position > 0 ? std::optional(race->position) : std::nullopt,
        .lap = race != nullptr ? race->lap : 1,
        .rivals = race != nullptr ? rivalsIn(*race, seen ? seen->cars : std::span<const OnlineCar>())
                                  : std::vector<LimitsRival>(),
        .touched = !online_.touches().empty() || touchedComputer_};
    if (limits_.judge(kVehicleStep, its))
        own_->spoil();
}

void DriveThread::rollUp(const Race* race) {
    PitStops& stops = crew_.stops();
    std::optional<double> pace;
    if ((race != nullptr || own_) && !coolDown_.active() && !car_.place().pit)
        pace = own_ ? own_->formationPace() : race->formationPace();
    if (stops.formation && !pace && !car_.place().pit)
        stops.releaseLimiter();
    stops.formation.reset();
    if (pace)
        stops.formation = {.pace = *pace,
                           .assisted = !(own_ ? own_->start().byHand : race->setup().byHand) &&
                                       !car_.autopilotDrives};
}

void DriveThread::feel(std::optional<double> moment) {
    const std::lock_guard lock(forceLock_);
    if (forceOutput_ == nullptr)
        return;
    const std::optional<double> rim = moment ? rim_.at(*moment) : std::nullopt;
    // Only the player's hands on the rim, never against the autopilot
    if (!moment || !rim || !input_.steeringWheel || car_.autopilotDrives) {
        if (feeling_ || moment)
            releaseForce();
        return;
    }
    feeling_ = true;
    forceOutput_->play(force_.step(car_, input_.throttle, rim, car_.vehicle().car().wheelLock));
}

void DriveThread::run() {
    constexpr auto mostAtOnce = static_cast<std::uint64_t>(kMostAtOnce / kVehicleStep);
    const auto after = [this](Clock::time_point start, std::uint64_t steps) {
        const std::chrono::duration<double> time(static_cast<double>(steps) * kVehicleStep / pace_);
        return start + std::chrono::duration_cast<Clock::duration>(time);
    };
    // The clock starts anew after each wait
    Clock::time_point start;
    std::uint64_t done = 0;
    bool waits = true;
    while (!stopping_) {
        const bool goes = takeOrders() && !paused_;
        const Clock::time_point now = Clock::now();
        // Unlike these, a race in a room waits for nobody
        const bool alone = !goes && own_ && others_.room() != nullptr;
        if (alone) {
            feel(std::nullopt);
        } else if (!goes) {
            // Paused, or nobody drives: the wheel goes limp
            feel(std::nullopt);
            // Also for what was asked of a waiting car
            publish(now, true, true);
            waits = true;
            // There is time for it now
            while (measured_ && !measured_->done() && Clock::now() < now + kPausedWork)
                measured_->drive(4);
            std::this_thread::sleep_for(kPausedWait);
            continue;
        }
        if (std::exchange(waits, false)) {
            start = now;
            done = 0;
        }
        const double delayMs = seconds(now - after(start, done + 1)) * 1000.0;
        longestDelayMs_ = std::max(longestDelayMs_.load(), delayMs);
        if (delayMs > kLateMs)
            late_++;

        const auto reached = static_cast<std::uint64_t>(seconds(now - start) * pace_ / kVehicleStep);
        std::uint64_t due = reached > done ? reached - done : 0;
        if (due > mostAtOnce) {
            missed_ += due - mostAtOnce;
            done += due - mostAtOnce;
            due = mostAtOnce;
        }
        const auto moment = [&](std::uint64_t i) { return seconds(after(start, done + i + 1) - began_); };
        if (alone)
            driveAlone(due, moment);
        else
            drive(due, moment);
        done += due;
        if (due > 0) {
            publish(after(start, done), alone, false);
            made_ = steps_;
            busySeconds_ = busySeconds_ + seconds(Clock::now() - now);
        }
        std::this_thread::sleep_until(after(start, done + 1));
    }
}

void DriveThread::lookAtRace() {
    // Some twenty times a second
    constexpr std::uint64_t kEvery = 25;
    Race* const race = others_.race();
    // One that this player only watches isn't their car's
    const std::shared_ptr<const RaceState> given =
        own_ && !own_->start().outside ? own_->now().race : nullptr;
    if (race == nullptr && given == nullptr) {
        race_.reset();
        return;
    }
    if (given != nullptr) {
        if (race_ && raceFrom_ == given && steps_ < raceSeen_ + kEvery)
            return;
        RaceState now = *given;
        own_->complete(now);
        finish(now);
        raceFrom_ = given;
        return;
    }
    if (race_ && steps_ < raceSeen_ + kEvery && race_->phase == race->phase() &&
        race_->lights == race->lights() && race_->formation.has_value() == race->formationPace().has_value())
        return;
    finish(race->state());
}

void DriveThread::finish(RaceState now) {
    now.limited = !car_.autopilotDrives && crew_.stops().limiter().has_value();
    const auto mine = std::ranges::find_if(now.order, &RaceState::Standing::player);
    if (const std::optional<PitReading> pit = crew_.pit(); pit && mine != now.order.end()) {
        RaceState::Standing& me = *mine;
        me.stops = pit->stops;
        if (pit->phase == PitPhase::Servicing)
            me.box = {.done = js::round((pit->total - pit->left) * 100.0) / 100.0, .total = pit->total};
    }
    now.marks = limits_.marks();
    race_ = std::make_shared<const RaceState>(std::move(now));
    raceSeen_ = steps_;
}

std::optional<double> DriveThread::steerInput() const {
    const auto source = car_.steeringAssist().source();
    if (car_.autopilotDrives || coolDown_.active() || !source)
        return std::nullopt;
    switch (*source) {
    case SteeringAssist::Source::Keyboard:
        return input_.keys.value_or(0.0);
    case SteeringAssist::Source::Stick:
        return input_.stick.value_or(0.0);
    case SteeringAssist::Source::Direct:
        break;
    }
    return input_.steer.value_or(0.0);
}

void DriveThread::publish(Clock::time_point moment, bool waits, bool computersWait) {
    Published& next = published_.next();
    next.drive = stateOf(car_);
    next.drive.steps = steps_;
    next.drive.clutch = input_.clutch;
    next.drive.touched = touched_;
    next.drive.placements = placements_;
    next.drive.steerInput = steerInput();
    {
        const std::lock_guard lock(forceLock_);
        next.drive.force = feeling_ ? std::optional(force_.meter()) : std::nullopt;
    }
    next.drive.pit = crew_.pit();
    next.drive.recovery = crew_.recovery();
    next.drive.damage = crew_.damaged();
    lookAtRace();
    next.drive.race = race_;
    next.drive.qualifying.reset();
    if (qualifying_)
        next.drive.qualifying = qualifying_;
    if (session_)
        next.drive.qualifying = QualifyingReading{.left = session_->clock.left(),
                                                  .lastLap = session_->clock.stage() == QualifyingClock::Stage::LastLap,
                                                  .counts = session_->clock.counts(),
                                                  .best = session_->clock.best()};
    next.drive.usualLap = measured_ ? measured_->time() : std::nullopt;
    next.drive.weatherPace =
        next.drive.usualLap && car_.weather() ? paceIn(*car_.weather(), car_, track_) : 1.0;
    followRun();
    next.drive.limits = limits_.reading();
    next.drive.ownRace.reset();
    if (own_)
        next.drive.ownRace =
            own_->reading(next.drive.limits, limits_.limits().penalty(), limits_.limits().disqualified());
    next.drive.coolsDown = coolDown_.active();
    // In a race it stays out
    next.drive.wrecked = crew_.wrecked() && race_ == nullptr && !own_;
    next.others.resize(othersOut_ ? others_.drivers().size() : 0);
    for (std::size_t i = 0; i < next.others.size(); i++) {
        const ComputerDriver& driver = *others_.drivers()[i];
        if (driver.removed()) {
            next.others[i].reset();
            continue;
        }
        next.others[i] = stateOf(driver.car());
        next.others[i]->touches = driver.touches();
    }
    const RoomComputers* const room = others_.room();
    next.computers.resize(room != nullptr ? others_.drivers().size() : 0);
    for (std::size_t i = 0; i < next.computers.size(); i++) {
        Published::Computer& computer = next.computers[i];
        computer.race = room->reading(i);
        computer.car.reset();
        if (!computer.race.removed) {
            computer.car = stateOf(others_.drivers()[i]->car());
            computer.car->touches = others_.drivers()[i]->touches();
        }
    }
    next.moment = moment;
    next.waits = waits;
    next.computersWait = computersWait;
    published_.publish();
}

} // namespace lcd
