#include "sim/race.hpp"

#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>

namespace lcd {

namespace {

// One red light after another, then all five for a while (s)
constexpr double kLightEvery = 1.0;
constexpr double kLights = 5.0;
constexpr double kLeastHold = 0.2;
constexpr double kMoreHold = 2.8;

/// A lap's luck, as a share of the pace
constexpr double kLuck = 0.012;

double boldness(RaceSetup::Manners manners) {
    switch (manners) {
    case RaceSetup::Manners::Clean:
        return -0.5;
    case RaceSetup::Manners::Normal:
        break;
    case RaceSetup::Manners::Hard:
        return 0.4;
    }
    return 0.0;
}

} // namespace

std::vector<std::string> raceCodes(std::size_t drivers, std::string_view player) {
    // Nobody's in the field
    constexpr std::array kSpare{"ZOL", "VEK", "ORA", "TIB", "MAV", "QEN"};
    std::vector<std::string> out;
    for (std::size_t i = 0; i < drivers; i++) {
        const std::string_view own = driverProfiles()[i % driverProfiles().size()].code;
        out.emplace_back(own != player ? own : kSpare.front());
    }
    return out;
}

void Race::lineUp(std::uint32_t seed) {
    Dice dice(seed ^ 0x9e3779b9u);
    const auto& drivers = field_.drivers();
    std::vector<double> pace;
    for (const auto& driver : drivers)
        pace.push_back(setup_.order == RaceSetup::Order::Qualifying
                           ? driver->usualPace() * (1.0 + dice.around() * kLuck)
                           : driver->usualPace());
    std::vector<std::size_t> order(drivers.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [&pace](std::size_t a, std::size_t b) { return pace[a] > pace[b]; });
    if (setup_.order == RaceSetup::Order::Reversed)
        std::ranges::reverse(order);

    grid_.assign(drivers.size() + (player_ != nullptr ? 1 : 0), 0);
    std::optional<std::size_t> mine;
    if (player_ != nullptr) {
        const std::size_t last = drivers.size();
        switch (setup_.place) {
        case RaceSetup::Place::Back:
            mine = last;
            break;
        case RaceSetup::Place::Middle:
            mine = last / 2;
            break;
        case RaceSetup::Place::Front:
            mine = 0;
            break;
        case RaceSetup::Place::Random:
            mine = static_cast<std::size_t>(std::floor(dice() * static_cast<double>(last + 1)));
            break;
        }
        grid_.back() = *mine;
    }
    std::size_t slot = 0;
    for (const std::size_t driver : order) {
        if (slot == mine)
            slot++;
        grid_[driver] = slot++;
    }
}

void Race::start(const RaceSetup& setup, std::uint32_t seed, Weather* weather, DrivenCar* player) {
    setup_ = setup;
    player_ = player;
    if (seed_ != seed)
        dice_ = Dice(seed);
    seed_ = seed;
    lineUp(seed);
    for (std::size_t i = 0; i < field_.drivers().size(); i++) {
        field_.drivers()[i]->boldness = boldness(setup_.manners);
        field_.drivers()[i]->car().toGrid(grid_[i], true);
    }
    if (player_ != nullptr) {
        player_->autopilotDrives = false;
        player_->toGrid(grid_.back(), true);
    }
    field_.start(seed, true, setup_.damage, weather, player_);
    if (player_ != nullptr)
        player_->vehicle().racing = true;
    playerOut_.reset();
    lastLap_.reset();
    now_ = 0.0;
    gaps_.clear();
    splits_.start(grid_.size());
    playerSplits_.clear();
    phase_ = RaceState::Phase::Lights;
    lightsFor_ = 0.0;
    hold_ = kLeastHold + dice_() * kMoreHold;
}

double Race::lapsToRun(double now) {
    const std::optional<double> limit = setup_.timeLimit();
    if (!limit)
        return setup_.laps;
    if (now < *limit)
        return kMostTimedLaps;
    if (!lastLap_) {
        int most = 0;
        for (const auto& driver : field_.drivers())
            if (!driver->removed() && !(driver->retired() && *driver->retiredAt() < *limit))
                most = std::max(most, driver->clock().lapsBy(*limit));
        if (player_ != nullptr && !playerOut_)
            most = std::max(most, field_.playerClock().lapsBy(*limit));
        lastLap_ = lastLapAfter(most);
    }
    return *lastLap_;
}

int Race::mostLaps() const {
    return setup_.timeLimit() ? lastLap_.value_or(kMostTimedLaps) : setup_.laps;
}

void Race::drive(double seconds, Weather* weather) {
    if (phase_ == RaceState::Phase::Lights) {
        lightsFor_ += seconds;
        field_.hold();
        if (lightsFor_ >= kLights * kLightEvery + hold_)
            phase_ = RaceState::Phase::Racing;
        return;
    }
    now_ += seconds;
    field_.playerRaces = phase_ == RaceState::Phase::Racing;
    field_.drive(seconds, weather, lapsToRun(now_));
    if (player_ != nullptr && field_.playerClock().finishedAt()) {
        phase_ = RaceState::Phase::Finished;
        player_->vehicle().racing = false;
    } else if (player_ == nullptr && std::ranges::all_of(field_.drivers(), [](const auto& driver) {
                   return driver->clock().finishedAt().has_value();
               })) {
        phase_ = RaceState::Phase::Finished;
    }
    for (std::size_t i = 0; i < grid_.size(); i++) {
        const double distance = racer(i).distance;
        splits_.pass(i, now_, distance);
        gaps_.pass(now_, distance);
    }
}

void Race::playerOut(OutReason why) {
    if (player_ == nullptr || playerOut_ || phase_ != RaceState::Phase::Racing)
        return;
    playerOut_ = why;
    field_.retirePlayer();
    player_->vehicle().racing = false;
    phase_ = RaceState::Phase::Finished;
}

Racer Race::racer(std::size_t car) const {
    const bool player = car == field_.drivers().size();
    const LapClock& clock = player ? field_.playerClock() : field_.drivers()[car]->clock();
    Racer out{.car = car,
              .player = player,
              .distance = clock.distance(),
              .finishedAt = clock.finishedAt(),
              .finishLaps = clock.finishLaps(),
              .best = clock.best(),
              .last = clock.last(),
              .grid = grid_[car]};
    if (player) {
        out.speed = player_->place().forwards;
        out.out = playerOut_.has_value();
        out.why = playerOut_;
    } else {
        const ComputerDriver& driver = *field_.drivers()[car];
        out.speed = driver.car().place().forwards;
        out.out = driver.retired();
        if (out.out)
            out.why = driver.damage().why().value_or(OutReason::Damage);
    }
    return out;
}

std::vector<Racer> Race::racers() const {
    std::vector<Racer> out;
    for (std::size_t i = 0; i < grid_.size(); i++)
        out.push_back(racer(i));
    putInOrder(out, track_.length());
    return out;
}

int Race::lights() const {
    return phase_ == RaceState::Phase::Lights
               ? std::min(5, 1 + static_cast<int>(std::floor(lightsFor_ / kLightEvery)))
               : 0;
}

RaceState Race::state() {
    const double length = track_.length();
    const std::vector<Racer> order = racers();
    RaceState out;
    out.phase = phase_;
    out.lights = lights();
    out.now = now_;
    out.laps = setup_.timeLimit() ? lastLap_ : std::optional(setup_.laps);
    if (const std::optional<double> limit = setup_.timeLimit())
        out.timeLeft = js::max(0.0, *limit - now_);
    if (order.empty())
        return out;

    const auto lapOf = [&](const Racer& racer) {
        return std::max(1, std::min(mostLaps(), static_cast<int>(std::floor(racer.distance / length)) + 1));
    };
    const Racer& leader = order.front();
    double before = 0.0;
    for (std::size_t i = 0; i < order.size(); i++) {
        const Racer& racer = order[i];
        RaceState::Standing& standing = out.order.emplace_back(RaceState::Standing{
            .car = racer.car,
            .player = racer.player,
            .lap = lapOf(racer),
            .gap = before,
            .finished = racer.finishedAt.has_value(),
            .out = racer.out,
            .disqualified = racer.disqualified,
            .why = racer.why,
            .best = racer.best,
            .last = racer.last,
            .penalty = racer.penalty,
            .s = wrap(racer.distance, length),
        });
        // Those before it are never farther behind
        if (phase_ != RaceState::Phase::Lights)
            standing.gap = js::max(before, racer.time() && leader.time()
                                               ? *racer.time() - *leader.time()
                                               : gaps_.behindFirst(now_, racer.distance, racer.speed));
        if (i > 0)
            standing.interval = standing.gap - before;
        before = standing.gap;
        const DrivenCar& car = racer.player ? *player_ : field_.drivers()[racer.car]->car();
        standing.inPits = car.place().pit.has_value();
        standing.tyres = car.compound();
        if (racer.player)
            out.position = i + 1;
    }
    const Racer& shown = out.position > 0 ? order[out.position - 1] : leader;
    out.lap = lapOf(shown);
    if (phase_ == RaceState::Phase::Racing)
        out.splits = playerSplits_.look(splits_, now_, order);
    if (shown.finishedAt || shown.out) {
        out.closed =
            resultClosed(order, now_, setup_.timeLimit() ? timedResultCloses(leader.best) : kResultCloses);
        out.results = classify(order, length, mostLaps(), out.closed);
    }
    return out;
}

} // namespace lcd
