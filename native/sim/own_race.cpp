#include "sim/own_race.hpp"

#include "sim/driven_car.hpp"
#include "sim/pit_lane.hpp"
#include "sim/pit_run.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

OwnRace::OwnRace(const Start& start) : start_(start) {
    // Its race is on
    if (start.backAt)
        started_ = true;
}

void OwnRace::place(DrivenCar& car, const PitLane* lane) const {
    car.autopilotDrives = false;
    if (start_.backAt) {
        // As new, and then to its box
        car.toGrid(start_.slot, true);
        if (lane != nullptr)
            car.toPitBox(boxOf(*lane, start_.slot, start_.cars));
        else
            car.toPlace(*start_.backAt);
    } else if (start_.rolling) {
        car.toRollingStart(start_.slot, start_.cars);
    } else {
        car.toGrid(start_.slot, true);
    }
    if (start_.outside && lane != nullptr)
        car.toPitBox(boxOf(*lane, start_.slot, start_.cars));
    car.vehicle().racing = true;
}

void OwnRace::judgeFlaps(DrivenCar& car) const {
    if (!car.vehicle().car().aero.flaps)
        return;
    FlapRules& rules = car.vehicle().flapRules;
    rules.barred = false;
    rules.earned = nullptr;
    // No flag takes the overtake mode away in a room, as in the web
    car.raceAids = {.racing = races(),
                    .earns = [earns = now_.race != nullptr && now_.race->earnsOvertake] { return earns; }};
    if (races())
        rules.earned = [earns = now_.race != nullptr && now_.race->earnsFlaps](const DrsZone&) {
            return earns;
        };
}

void OwnRace::step(double moment) {
    if (!started_)
        started_ = now_.starts && moment >= *now_.starts;
    lit_ = !started_ && now_.lights && moment >= *now_.lights;
}

std::optional<double> OwnRace::formationPace() const {
    return races() && now_.race != nullptr && now_.race->formation ? std::optional(now_.race->formation->pace)
                                                                   : std::nullopt;
}

RoomComputers::Now OwnRace::forComputers(double moment, bool away) const {
    const RaceState* const race = now_.race.get();
    // How fast they roll is known a picture after the start
    const bool ready = !start_.rolling || (race != nullptr && race->phase != RaceState::Phase::Lights);
    RoomComputers::Now out{.racing = started_ && ready && now_.starts.has_value()};
    if (!out.racing)
        return out;
    out.now = moment - *now_.starts;
    if (race != nullptr && race->formation)
        out.rolls = race->formation->pace;
    out.flag = now_.flag;
    out.lastLap = now_.lastLap;
    out.safetyCar = now_.safetyCar;
    out.away = away;
    out.lets = now_.lets;
    out.over = now_.over || now_.out;
    return out;
}

void OwnRace::costs(double seconds, RaceFault why, double limit) {
    if (!start_.penalties || seconds == 0.0)
        return;
    penalty_ += seconds;
    calls_.push_back({.kind = RaceCall::Kind::Penalty, .why = why, .seconds = seconds, .limit = limit});
}

void OwnRace::judge(double seconds, const DrivenCar& car, double lapLength, const LaunchPedals& pedals) {
    if (start_.backAt || now_.over || now_.out)
        return;
    if (holds()) {
        jumpWaits_ = true;
        jump_.watch(car.place().s, lapLength,
                    now_.race != nullptr && now_.race->position > 0 ? now_.race->position : start_.slot + 1);
    } else if (started_ && std::exchange(jumpWaits_, false)) {
        const double before = penalty_;
        costs(jump_.penalty(), jump_.big() ? RaceFault::BigJumpStart : RaceFault::JumpStart);
        startPenalty_ += penalty_ - before;
    }
    if (start_.rolling && !car.autopilotDrives) {
        const double before = penalty_;
        const double penalty = tooFast_.watch(seconds, formationPace(), std::abs(car.place().forwards) * 3.6);
        costs(penalty, tooFast_.big() ? RaceFault::BigJumpStart : RaceFault::JumpStart);
        startPenalty_ += penalty_ - before;
    }
    if (!start_.rolling && (lit_ || started_))
        reaction_.watch(seconds, lit_, start_.byHand, pedals);
}

void OwnRace::speeding(double limit) {
    constexpr double kSpeedingInPits = 5.0;
    if (races())
        costs(kSpeedingInPits, RaceFault::PitSpeeding, limit);
}

OwnRace::Reading OwnRace::reading(const LimitsReading& limits, double limitsPenalty,
                                  bool disqualified) const {
    return {.run = start_.run,
            .started = started_,
            .penalty = start_.penalties ? penalty_ + limitsPenalty : 0.0,
            .disqualified = start_.penalties && disqualified,
            .strikes = limits.strikes,
            .spoilt = spoilt_,
            .calls = calls_};
}

void OwnRace::complete(RaceState& race) const {
    race.byHand = start_.byHand && !start_.rolling;
    race.startPenalty = startPenalty_;
    race.jumped = jump_.jumped();
    race.bigPenalty = jump_.big() || tooFast_.big();
    race.reaction = race.jumped ? std::nullopt : reaction_.time();
}

std::vector<LimitsRival> rivalsIn(const RaceState& race, std::span<const OnlineCar> seen) {
    std::vector<LimitsRival> out;
    for (std::size_t i = 0; i < race.order.size(); i++) {
        const RaceState::Standing& standing = race.order[i];
        if (standing.player)
            continue;
        LimitsRival& rival = out.emplace_back(LimitsRival{.car = standing.car,
                                                          .position = i + 1,
                                                          .inPits = standing.inPits,
                                                          .out = standing.out || standing.disqualified});
        const auto car = std::ranges::find(seen, static_cast<int>(standing.car) + 1,
                                           [](const OnlineCar& it) { return it.seen.id; });
        if (car == seen.end())
            continue;
        rival.inPits = rival.inPits || car->seen.pit;
        rival.offTrack = car->seen.offTrack;
        rival.hazard = car->safety.hazard;
        rival.speed = std::abs(car->seen.speedKmh) / 3.6;
    }
    return out;
}

} // namespace lcd
