#include "sim/player_limits.hpp"

#include "sim/driven_car.hpp"
#include "sim/flying_start.hpp"
#include "sim/race.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace lcd {

PlayerLimits::PlayerLimits(DrivenCar& car, const Track& track)
    : car_(car), track_(track),
      lastCorner_(lastCornerFrom(track.length(), track.data().turns, track.data().pointToPoint.has_value())),
      flyingStart_(track.data().pointToPoint ? std::numeric_limits<double>::infinity()
                                             : flyingStart(track).s),
      laps_(track.length()),
      limits_(track.length(), [this](double from, double to) { return usualTime(from, to); }) {}

/// On the best lap, or as fast as the car could be
std::optional<double> PlayerLimits::usualTime(double from, double to) {
    if (const std::optional<double> best = laps_.referenceGapS(from, to, track_.length()))
        return best;
    if (!guides_)
        guides_.emplace(car_.vehicle().car(), track_.samples());
    return secondsBetween(guides_->at(car_.guideReading().share).plan.speed, track_.length(), from, to);
}

void PlayerLimits::newRun(std::optional<LimitsRules> rules) {
    limits_.reset(rules);
    marks_ = {};
    car_.judgedLater = rules.has_value();
    car_.undecided = false;
    run_++;
    // A race has its own best lap
    if (rules)
        laps_.reset();
}

void PlayerLimits::goBack(double seconds, const LapTimes& before) {
    const LapTimes& now = car_.times();
    limits_.goBack({.seconds = seconds,
                    .overLine = now.lap < before.lap || (now.outLap && !before.outLap),
                    .lastCorner = !track_.data().pointToPoint && car_.place().s >= lastCorner_});
    car_.undecided = limits_.undecided();
}

void PlayerLimits::judge(double seconds, Race* race) {
    if (race == nullptr) {
        watch(seconds, nullptr);
        return;
    }
    Race::Around around = race->around();
    const InRace its{.racing = race->phase() == RaceState::Phase::Racing,
                     .position = around.position,
                     .lap = race->playerLap(),
                     .rivals = std::move(around.rivals),
                     .touched = around.touched};
    watch(seconds, &its);
    race->judgeLimits(limits_.penalty(), limits_.disqualified());
}

bool PlayerLimits::watch(double seconds, const InRace* race) {
    const CarPlace& at = car_.place();
    const LapTimes& times = car_.times();
    const TrackSample here = track_.sampleAt(at.s);
    const DriverInput& input = car_.vehicle().lastInput();
    laps_.update({.lapCount = static_cast<double>(times.lap),
                  .lastLapTimeMs = times.last,
                  .bestLapTimeMs = times.best,
                  .trackDistanceM = at.s,
                  .currentLapTimeMs = times.now,
                  .runId = run_});
    const std::optional<PointToPoint>& climb = track_.data().pointToPoint;
    using WallRule = LimitsFrame::WallRule;
    WallRule walls = WallRule::Lap;
    if (climb)
        walls = at.s > climb->finishS && at.s <= climb->endS ? WallRule::None : WallRule::Run;
    const auto verdict =
        limits_.watch({.seconds = seconds,
                       .judged = !car_.autopilotDrives && !at.pit && (race == nullptr || race->racing),
                       .lap = times.lap,
                       .lapTime = times.now,
                       .s = at.s,
                       .lastCorner = at.s >= lastCorner_ || (times.outLap && at.s >= flyingStart_),
                       .offTrack = at.offTrack,
                       .throttle = input.throttle,
                       .brake = input.brake,
                       .lateral = at.lateral,
                       .curvature = here.curvature,
                       .halfWidth = here.width / 2.0,
                       .behindBest = laps_.delta(at.s, times.now),
                       .position = race != nullptr ? race->position : std::nullopt,
                       .rivals = race != nullptr ? std::optional(std::span(race->rivals)) : std::nullopt,
                       .touched = race != nullptr && race->touched,
                       .speed = at.forwards,
                       .x = at.position.x,
                       .z = at.position.z,
                       .wall = car_.wallContact(),
                       .wallRule = walls});
    if (race != nullptr && race->racing) {
        const int lap = race->lap;
        if (verdict) {
            // By the race's laps: the car counts its own from its first time over the line
            const int its = std::max(1, verdict->lap + lap - times.lap);
            marks_.off.push_back(its);
            if (verdict->costsLap())
                marks_.strikes.push_back(its);
        }
        if (car_.autopilotDrives && (marks_.autopilot.empty() || marks_.autopilot.back() != lap))
            marks_.autopilot.push_back(lap);
    }
    const bool spoils = verdict && verdict->costsLap() && verdict->lap == times.lap;
    if (spoils)
        car_.spoilLap();
    car_.undecided = limits_.undecided();
    return spoils;
}

} // namespace lcd
