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

/// So many of race control's calls are shown at once
constexpr std::size_t kMostCalls = 2;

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

void Race::lineUp(std::uint32_t seed, const std::optional<Qualified>& qualified) {
    Dice dice(seed ^ 0x9e3779b9u);
    const auto& drivers = field_.drivers();
    std::vector<double> pace;
    for (const auto& driver : drivers)
        pace.push_back(qualified || setup_.order == RaceSetup::Order::Qualifying
                           ? driver->usualPace() * (1.0 + dice.around() * kLuck)
                           : driver->usualPace());
    std::vector<std::size_t> order(drivers.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [&pace](std::size_t a, std::size_t b) { return pace[a] > pace[b]; });
    if (setup_.order == RaceSetup::Order::Reversed && !qualified)
        std::ranges::reverse(order);

    grid_.assign(drivers.size() + (player_ != nullptr ? 1 : 0), 0);
    qualifiers_.clear();
    if (qualified && qualified->usual) {
        std::vector<std::optional<double>> laps;
        for (const std::size_t driver : order)
            laps.emplace_back(qualifyingLap(*qualified->usual, pace[driver]));
        if (player_ != nullptr) {
            order.push_back(drivers.size());
            laps.push_back(qualified->best);
        }
        for (const std::size_t i : qualifyingOrder(laps)) {
            grid_[order[i]] = qualifiers_.size();
            qualifiers_.push_back({.car = order[i], .player = order[i] == drivers.size(), .lap = laps[i]});
        }
        return;
    }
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

void Race::start(const RaceSetup& setup, std::uint32_t seed, Weather* weather, DrivenCar* player,
                 const std::optional<Qualified>& qualified) {
    // To read the grid (s)
    constexpr double kGridStands = 8.0;
    setup_ = setup;
    player_ = player;
    // The road's rubber too
    if (weather != nullptr)
        weather->restart();
    if (seed_ != seed)
        dice_ = Dice(seed);
    seed_ = seed;
    qualified_ = qualified;
    lineUp(seed, qualified);
    field_.playerBoldness = boldness(setup_.manners);
    const bool rolling = setup_.start == RaceSetup::Start::Rolling;
    for (std::size_t i = 0; i < field_.drivers().size(); i++) {
        field_.drivers()[i]->boldness = field_.playerBoldness;
        if (rolling)
            field_.drivers()[i]->car().toRollingStart(grid_[i], grid_.size());
        else
            field_.drivers()[i]->car().toGrid(grid_[i], true);
    }
    if (player_ != nullptr) {
        player_->autopilotDrives = false;
        if (rolling)
            player_->toRollingStart(grid_.back(), grid_.size());
        else
            player_->toGrid(grid_.back(), true);
    }
    if (setup_.fuel)
        fillUp();
    askForStops();
    field_.start(seed, !rolling, setup_.damage, weather, player_);
    if (player_ != nullptr)
        player_->vehicle().racing = true;
    playerOut_.reset();
    lastLap_.reset();
    now_ = 0.0;
    gaps_.clear();
    splits_.start(grid_.size());
    playerSplits_.clear();
    phase_ = rolling ? RaceState::Phase::Racing : RaceState::Phase::Lights;
    lightsFor_ = 0.0;
    gridFor_ = !rolling && !qualifiers_.empty() && !setup_.gridShown ? kGridStands : 0.0;
    hold_ = kLeastHold + dice_() * kMoreHold;
    pedals = {};
    jumpWaits_ = false;
    jump_.clear();
    reaction_.clear();
    tooFast_.clear();
    penalty_ = 0.0;
    stewards_.start(grid_.size(), player_ != nullptr ? std::optional(grid_.size() - 1) : std::nullopt);
    limitsPenalty_ = 0.0;
    disqualified_ = false;
    formation_.reset();
    rolled_.reset();
    greenAt_.reset();
    if (rolling)
        formUp(weather);
}

void Race::askForStops() {
    stopsJudged_.assign(grid_.size(), false);
    const PitLane* lane = player_ != nullptr           ? player_->pitLane()
                          : field_.drivers().empty() ? nullptr
                                                     : field_.drivers().front()->car().pitLane();
    if (lane == nullptr) {
        field_.stops.reset();
        return;
    }
    const int minutes = setup_.timeLimit() ? setup_.minutes : 0;
    RaceStops asked{.lane = lane, .twoCompounds = setup_.twoCompounds};
    asked.expected = minutes > 0 ? (field_.drivers().empty() ? 1 : lapsIn(minutes, field_.lapSeconds())) : setup_.laps;
    asked.required = possibleStops(setup_.stops, asked.expected, minutes);
    if (minutes > 0)
        asked.required = std::min(asked.required, std::max(0, asked.expected - 2));
    asked.laps = field_.raceLaps = asked.expected;
    field_.stops = std::move(asked);
}

void Race::judgeStops(std::size_t car, int made, const CompoundsUsed& used) {
    if (!field_.stops || stopsJudged_[car])
        return;
    stopsJudged_[car] = true;
    if (const int missed = field_.stops->required - made; missed > 0)
        stewards_.penalise(now_, car, kMissedStop * missed, RaceFault::MissedStops, missed);
    else if (field_.stops->asksTwoCompounds() && !used.satisfied())
        stewards_.penalise(now_, car, kMissedCompound, RaceFault::MissedCompound);
}

void Race::judgeStops(int made, const CompoundsUsed& used) {
    if (player_ != nullptr && field_.playerClock().finishedAt())
        judgeStops(grid_.size() - 1, made, used);
}

const DrivenCar& Race::carOf(std::size_t car) const {
    return car < field_.drivers().size() ? field_.drivers()[car]->car() : *player_;
}

double Race::distanceOf(std::size_t car) const {
    return (car < field_.drivers().size() ? field_.drivers()[car]->clock() : field_.playerClock()).distance();
}

void Race::fillUp() {
    const std::optional<double> minutes =
        setup_.timeLimit() ? std::optional(static_cast<double>(setup_.minutes)) : std::nullopt;
    std::vector<std::pair<DrivenCar*, double>> loads;
    const auto add = [&](DrivenCar& car) {
        const CarData& data = car.vehicle().car();
        auto known = fuelLaps_.find(data.garageKey);
        if (known == fuelLaps_.end())
            known = fuelLaps_.emplace(data.garageKey, car.fuelLap()).first;
        if (!known->second)
            return false;
        const FuelLap& lap = *known->second;
        const double needed =
            fuelNeeded(lap, fuelLaps(setup_.laps, minutes, lap), shareToLine(car.place().s, track_.length()));
        loads.emplace_back(&car, needed);
        return needed <= data.garage.mostFuel;
    };
    for (const auto& driver : field_.drivers())
        if (!add(driver->car()))
            return;
    if (player_ != nullptr && !add(*player_))
        return;
    for (const auto& [car, needed] : loads)
        car->setRaceFuel({.needed = needed, .ownChange = car == player_});
}

void Race::formUp(const Weather* weather) {
    // Slower cars than this don't set the pace, and a start slower or nearer than this isn't one (m/s, m)
    constexpr double kMoves = 5.0;
    constexpr double kNear = 5.0;
    // The longest that it may take: at least this, or so long after it should be there (s)
    constexpr double kLeastWait = 12.0;
    constexpr double kLate = 8.0;
    constexpr double kSlowestInRain = 0.72;
    if (track_.data().pointToPoint || grid_.empty())
        return;
    const auto first = static_cast<std::size_t>(std::ranges::find(grid_, std::size_t{0}) - grid_.begin());
    const DrivenCar& leader = carOf(first);
    const double inRain =
        weather != nullptr ? clamp(paceIn(*weather, leader, track_), kSlowestInRain, 1.0) : 1.0;
    const std::optional<PitLaneData>& pits = track_.data().pitLane;
    double pace = (pits ? pits->limitKmh.value_or(60.0) : 60.0) / 3.6 * inRain;
    bool anyMoves = false;
    for (std::size_t i = 0; i < grid_.size(); i++) {
        if (const double speed = carOf(i).place().forwards; speed > kMoves) {
            pace = js::min(pace, speed);
            anyMoves = true;
        }
    }
    const double toLine = -distanceOf(first);
    if (!anyMoves || pace <= kMoves || toLine <= kNear)
        return;
    formation_ =
        Formation{.stage = formationStage(toLine, leader.place().forwards, pace, Formation::Stage::Rolling),
                  .pace = pace,
                  .toLine = toLine};
    rolled_ = pace;
    stalled_ = 0.0;
    formsFor_ = js::max(kLeastWait, toLine / js::max(kMoves, pace) + kLate);
    field_.roll(pace, grid_);
}

std::optional<double> Race::formationPace() const {
    return formation_ ? std::optional(formation_->pace) : std::nullopt;
}

void Race::green(bool atOnce) {
    formation_.reset();
    greenAt_ = now_;
    field_.green(now_, atOnce);
}

void Race::goBack(double seconds, std::span<const std::optional<DriverField::Before>> cars) {
    // Nearer to the line it isn't worth it (m)
    constexpr double kNear = 5.0;
    if (phase_ != RaceState::Phase::Racing)
        return;
    now_ = js::max(0.0, now_ - js::max(0.0, seconds));
    if (const std::optional<double> limit = setup_.timeLimit(); limit && now_ < *limit)
        lastLap_.reset();
    gaps_.clear();
    splits_.start(grid_.size());
    field_.goBack(seconds, cars);
    if (!rolled_)
        return;
    const bool rolls = formation_ || (greenAt_ && now_ < *greenAt_);
    const auto first = static_cast<std::size_t>(std::ranges::find(grid_, std::size_t{0}) - grid_.begin());
    const double toLine = -distanceOf(first);
    stalled_ = 0.0;
    formation_.reset();
    if (!rolls || toLine <= kNear) {
        field_.stopRolling();
        return;
    }
    formation_ = Formation{
        .stage = formationStage(toLine, carOf(first).place().forwards, *rolled_, Formation::Stage::Rolling),
        .pace = *rolled_,
        .toLine = toLine};
    field_.roll(*rolled_, grid_);
}

void Race::watchFormation(double seconds) {
    // Put elsewhere (m)
    constexpr double kMoved = 40.0;
    // The first car hardly moves: slower than this (m/s) or this share of the pace, for so long (s)
    constexpr double kHardly = 4.0;
    constexpr double kHardlyShare = 0.35;
    constexpr double kStalls = 6.0;
    if (!formation_)
        return;
    const double length = track_.length();
    const std::size_t drivers = field_.drivers().size();
    const auto since = [&](std::size_t i) {
        const LapClock& clock = i < drivers ? field_.drivers()[i]->clock() : field_.playerClock();
        return wrapHalf(carOf(i).place().s - clock.lastPlace(), length);
    };
    for (std::size_t i = 0; i < grid_.size(); i++) {
        if ((i == drivers || !field_.drivers()[i]->removed()) && std::abs(since(i)) > kMoved) {
            green(true);
            return;
        }
    }
    const auto first = static_cast<std::size_t>(std::ranges::find(grid_, std::size_t{0}) - grid_.begin());
    if (first < drivers ? field_.drivers()[first]->retired() : playerOut_.has_value()) {
        green();
        return;
    }
    const double distance = distanceOf(first) + since(first);
    formation_->toLine = js::max(0.0, -distance);
    if (distance >= 0.0) {
        green();
        return;
    }
    const double speed = carOf(first).place().forwards;
    formation_->stage = formationStage(formation_->toLine, speed, formation_->pace, formation_->stage);
    if (seconds > 0.0)
        stalled_ = speed < js::max(kHardly, kHardlyShare * formation_->pace) ? stalled_ + seconds : 0.0;
    if (stalled_ >= kStalls || now_ >= formsFor_)
        green();
}

void Race::judgeStart(double seconds, bool lit) {
    if (player_ == nullptr || playerOut_)
        return;
    if (lit && byHand()) {
        jumpWaits_ = true;
        jump_.watch(player_->place().s, track_.length(), *playerPosition());
    }
    const auto costs = [this](double penalty, bool big) {
        if (penalty == 0.0)
            return;
        penalty_ += penalty;
        penalise(penalty, big ? RaceFault::BigJumpStart : RaceFault::JumpStart);
    };
    if (!lit && jumpWaits_) {
        costs(jump_.penalty(), jump_.big());
        jumpWaits_ = false;
    }
    if (!player_->autopilotDrives) {
        const double penalty =
            tooFast_.watch(seconds, formationPace(), std::abs(player_->place().forwards) * 3.6);
        costs(penalty, tooFast_.big());
    }
    if (setup_.start == RaceSetup::Start::Standing)
        reaction_.watch(seconds, lit, byHand(), pedals);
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

bool Race::isClosing() const {
    // Of a lap
    constexpr double kNear = 0.4;
    const int laps = setup_.timeLimit() ? lastLap_.value_or(0) : setup_.laps;
    double first = 0.0;
    for (std::size_t i = 0; i < grid_.size(); i++)
        if (i == field_.drivers().size() || !field_.drivers()[i]->removed())
            first = js::max(first, distanceOf(i));
    return laps > 0 && first >= laps * track_.length() - kNear * track_.length();
}

int Race::mostLaps() const {
    return setup_.timeLimit() ? lastLap_.value_or(kMostTimedLaps) : setup_.laps;
}

void Race::drive(double seconds, Weather* weather) {
    if (gridStands()) {
        gridFor_ = js::max(0.0, gridFor_ - seconds);
        field_.hold();
        return;
    }
    if (phase_ == RaceState::Phase::Lights) {
        lightsFor_ += seconds;
        field_.hold();
        if (lightsFor_ >= kLights * kLightEvery + hold_)
            phase_ = RaceState::Phase::Racing;
        judgeStart(seconds, phase_ == RaceState::Phase::Lights);
        return;
    }
    now_ += seconds;
    watchFormation(seconds);
    field_.playerRaces = phase_ == RaceState::Phase::Racing;
    for (std::size_t i = 0; i < field_.drivers().size(); i++)
        field_.drivers()[i]->careful = stewards_.caution(i, now_);
    field_.watch.emplace(dice_, phase_ == RaceState::Phase::Racing, isClosing());
    if (field_.looksAtWeather(seconds)) {
        field_.order.clear();
        for (const Racer& racer : racers())
            field_.order.push_back(racer.car);
    }
    const double laps = lapsToRun(now_);
    if (field_.stops)
        field_.raceLaps = setup_.timeLimit() ? lastLap_.value_or(field_.stops->expected) : setup_.laps;
    field_.drive(seconds, weather, laps);
    for (std::size_t i = 0; i < field_.drivers().size(); i++) {
        const ComputerDriver& driver = *field_.drivers()[i];
        if (driver.clock().finishedAt())
            judgeStops(i, driver.stops().made, driver.stops().used);
    }
    // Again, for a first car that has just got there
    watchFormation(0.0);
    std::vector<Incident> happened = field_.incidents();
    if (const CarDamage* damage = field_.playerDamage;
        damage != nullptr && damage->out() && retire(damage->why().value_or(OutReason::Damage)))
        happened.push_back({.kind = Incident::Kind::Out, .car = grid_.size() - 1});
    stewards_.playerLap = playerLap();
    for (const RaceCall& call : field_.calls())
        stewards_.call(now_, call);
    stewards_.judge(now_, happened);
    const bool racing = playerRaces();
    stewards_.show(now_, racing ? field_.playerYellow() : Yellow::None);
    for (const RaceCall& call : field_.judgePlayer(seconds, racing))
        stewards_.call(now_, call);
    judgeStart(seconds, false);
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

bool Race::playerRaces() const {
    return player_ != nullptr && !playerOut_ && phase_ == RaceState::Phase::Racing &&
           !field_.playerClock().finishedAt();
}

bool Race::retire(OutReason why) {
    if (player_ == nullptr || playerOut_ || phase_ != RaceState::Phase::Racing)
        return false;
    playerOut_ = why;
    field_.retirePlayer(why != OutReason::TrackLimits);
    player_->vehicle().racing = false;
    phase_ = RaceState::Phase::Finished;
    watchFormation(0.0);
    return true;
}

void Race::playerOut(OutReason why) {
    if (retire(why))
        stewards_.judge(now_, std::vector{Incident{.kind = Incident::Kind::Out, .car = grid_.size() - 1}});
}

void Race::judgeLimits(double penalty, bool disqualified) {
    limitsPenalty_ = penalty;
    if (!disqualified || std::exchange(disqualified_, true))
        return;
    if (retire(OutReason::TrackLimits))
        stewards_.disqualify(now_);
}

void Race::penalise(double seconds, RaceFault why, double limit) {
    if (player_ != nullptr)
        stewards_.penalise(now_, grid_.size() - 1, seconds, why, limit);
}

Race::Around Race::around() const {
    // A softer touch pushes nobody off (m/s)
    constexpr double kFelt = 1.5;
    Around out;
    if (player_ == nullptr)
        return out;
    const std::size_t me = grid_.size() - 1;
    const std::vector<Racer> order = racers();
    for (std::size_t i = 0; i < order.size(); i++) {
        const Racer& racer = order[i];
        if (racer.player) {
            out.position = i + 1;
            continue;
        }
        const ComputerDriver& driver = *field_.drivers()[racer.car];
        const CarPlace& at = driver.car().place();
        out.rivals.push_back({.car = racer.car,
                              .position = i + 1,
                              .inPits = driver.inPits() || at.pit.has_value(),
                              .out = racer.out,
                              .offTrack = at.offTrack,
                              .hazard = field_.standsInWay(racer.car),
                              .speed = std::abs(at.forwards)});
    }
    out.touched = std::ranges::any_of(field_.incidents(), [me](const Incident& it) {
        return it.kind == Incident::Kind::Contact && (it.car == me || it.other == me) && it.speed > kFelt;
    });
    return out;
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
    out.penalty = stewards_.penalty(car);
    if (player) {
        out.speed = player_->place().forwards;
        out.penalty += limitsPenalty_;
        out.disqualified = disqualified_;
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
    return phase_ == RaceState::Phase::Lights && lightsFor_ > 0.0
               ? std::min(5, 1 + static_cast<int>(std::floor(lightsFor_ / kLightEvery)))
               : 0;
}

int Race::lapAt(double distance) const {
    return std::max(1, std::min(mostLaps(), static_cast<int>(std::floor(distance / track_.length())) + 1));
}

int Race::playerLap() const {
    return player_ != nullptr ? lapAt(distanceOf(grid_.size() - 1)) : 1;
}

RaceState Race::state() {
    const double length = track_.length();
    const std::vector<Racer> order = racers();
    RaceState out;
    out.phase = phase_;
    out.lights = lights();
    if (gridStands())
        out.gridFor = gridFor_;
    out.qualifiers = qualifiers_;
    out.qualified = qualified_;
    out.now = now_;
    out.formation = formation_;
    // By the formation's own speed, which doesn't flicker
    if (out.formation)
        out.formation->stage =
            formationStage(formation_->toLine, formation_->pace, formation_->pace, formation_->stage);
    out.byHand = byHand();
    out.jumped = jump_.jumped();
    out.startPenalty = penalty_;
    out.bigPenalty = jump_.big() || tooFast_.big();
    if (!out.jumped)
        out.reaction = reaction_.time();
    out.laps = setup_.timeLimit() ? lastLap_ : std::optional(setup_.laps);
    if (const std::optional<double> limit = setup_.timeLimit())
        out.timeLeft = js::max(0.0, *limit - now_);
    if (order.empty())
        return out;

    const auto lapOf = [&](const Racer& racer) { return lapAt(racer.distance); };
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
            .distance = racer.distance,
            .grid = racer.grid,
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
        standing.tyres = car.compound();
        if (racer.player) {
            standing.inPits = car.place().pit.has_value();
            out.position = i + 1;
        } else {
            const ComputerDriver::Stops& stops = field_.drivers()[racer.car]->stops();
            standing.inPits = stops.run.has_value();
            standing.stops = stops.made;
            if (stops.run && stops.run->phase() == PitRun::Phase::Service)
                standing.box = {.done = js::round((stops.run->total() - stops.run->left()) * 100.0) / 100.0,
                                .total = stops.run->total()};
        }
    }
    out.calls = stewards_.calls(now_);
    out.playerCalls = stewards_.playerCalls();
    if (out.calls.size() > kMostCalls)
        out.calls.resize(kMostCalls);
    if (playerRaces()) {
        out.yellow = field_.playerYellow();
        out.blue = field_.playerBlue();
    }
    out.safetyCar = field_.safetyCar().shown();
    out.owed = field_.passes().shown();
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
