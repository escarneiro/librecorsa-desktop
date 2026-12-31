#include "net/room_race.hpp"

#include "core/jsmath.hpp"
#include "net/driver_code.hpp"
#include "sim/lap_ring.hpp"
#include "sim/online_contact.hpp"
#include "sim/race_start.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd::net {

namespace {

// Lights: five, one after the other (ms)
constexpr double kLightEvery = 1000.0;
constexpr int kLights = 5;
/// Not heard of yet, the cars stand so far apart (m)
constexpr double kApart = 8.0;
/// A rolling start's cars are so far apart (m)
constexpr double kRollingApart = 14.0;
/// A car that is drawn farther from where its last packet has it was found on another part of the road (m)
constexpr double kMostAhead = 50.0;
/// The finish is told again after so long (s), so many times, until the host has it
constexpr double kTellAgain = 5.0;
constexpr int kMostTold = 6;
/// A lap whose time is the last one's to the ms waits so long for another (s)
constexpr double kSameTime = 1.5;
/// No lap is driven faster than this (m/s)
constexpr double kFastest = 100.0;
// How long the player reads what is said (s)
constexpr double kSaid = 8.0;
constexpr double kTruceSaid = 8.0;
constexpr double kTruceOverSaid = 4.0;
constexpr double kGhostSaid = 12.0;
constexpr std::size_t kMostSaid = 4;
constexpr std::size_t kMostShown = 2;
// The calls that change their words keep their number
constexpr std::uint64_t kTruceCall = 1'000'001;
constexpr std::uint64_t kTruceEndCall = 1'000'002;
constexpr std::uint64_t kGhostCall = 1'000'003;
/// A lap longer than this has its truce to there (m)
constexpr double kLongestTruce = 6000.0;

bool hasTruce(Collisions mode) {
    return mode == Collisions::GhostFirstLap || mode == Collisions::Protected;
}

/// Seconds since the last look, never many
double sinceLast(std::optional<double>& last, double now) {
    const double seconds = last ? js::max(0.0, js::min(0.25, now - *last)) : 0.0;
    last = now;
    return seconds;
}

} // namespace

// ---- LapLog, LappedPairs ----

void LapLog::note(int laps, std::optional<double> last, double now) {
    laps = std::max(0, laps);
    if (last)
        last = js::round(*last);
    if (!heard_) {
        heard_ = true;
        done_ = laps;
        last_ = last;
        for (int lap = 1; lap <= laps; lap++)
            book(lap, std::nullopt);
        return;
    }
    if (laps > done_) {
        if (waits_)
            book(waits_->lap, last_);
        for (int lap = done_ + 1; lap < laps; lap++)
            book(lap, std::nullopt);
        waits_ = {.lap = laps, .since = now, .before = last_};
        done_ = laps;
    }
    if (waits_ && (last != waits_->before || now - waits_->since >= kSameTime)) {
        book(waits_->lap, last);
        waits_.reset();
    }
    last_ = last;
}

std::vector<std::optional<double>> LapLog::laps(int done) const {
    std::vector<std::optional<double>> out;
    for (int lap = 1; lap <= done; lap++) {
        const auto found = times_.find(lap);
        out.push_back(found != times_.end() ? found->second : std::nullopt);
    }
    return out;
}

bool LappedPairs::lets(const std::string& first, double a, const std::string& second, double b, double lap) {
    // m: the one that laps so far behind the other, or ahead of it; and once they do, so far
    constexpr double kBehind = 90.0;
    constexpr double kAhead = 15.0;
    constexpr double kStaysBehind = 125.0;
    constexpr double kStaysAhead = 40.0;
    const std::pair<std::string, std::string> pair = std::minmax(first, second);
    const double lead = std::abs(a - b);
    bool now = false;
    if (lap > 0.0 && std::isfinite(lead) && lead >= 0.5 * lap) {
        const double gap = wrap(lead + lap / 2.0, lap) - lap / 2.0;
        now = (gap >= -kBehind && gap <= kAhead) ||
              (on_.contains(pair) && gap >= -kStaysBehind && gap <= kStaysAhead);
    }
    if (now)
        on_.insert(pair);
    else
        on_.erase(pair);
    return now;
}

// ---- The start and its clock ----

RoomRace::RoomRace(RaceStart start, double lap, Driver own, const std::vector<Driver>& roster, bool watches)
    : start_(std::move(start)), lap_(lap), own_(std::move(own)),
      watches_(watches || std::ranges::find(start_.grid, own_.peer) == start_.grid.end()), laps_(lap),
      ghosts_(start_.ghosted.begin(), start_.ghosted.end()) {
    startsAt_ = start_.lightsAt;
    if (start_.start != StartKind::Rolling)
        startsAt_ += kLights * kLightEvery + start_.hold;
    if (start_.raceMinutes)
        limit_ = *start_.raceMinutes * 60.0;
    for (const Driver& driver : roster) {
        present_.insert(driver.peer);
        const auto slot = std::ranges::find(start_.grid, driver.peer);
        if (driver.peer == own_.peer || slot == start_.grid.end())
            continue;
        Rival& rival = rivals_.emplace_back();
        rival.driver = driver;
        rival.racer.car = rivals_.size();
        rival.racer.grid = static_cast<std::size_t>(slot - start_.grid.begin());
        rival.racer.distance = -static_cast<double>(rival.racer.grid) * kApart;
    }
    splits_.start(start_.grid.size() + 1);
    state_.online = true;
}

std::size_t RoomRace::slot() const {
    return static_cast<std::size_t>(std::ranges::find(start_.grid, own_.peer) - start_.grid.begin());
}

RoomRace::Clock RoomRace::clockAt(double now) const {
    const double since = now - start_.lightsAt;
    if (since < 0.0)
        return {.phase = Clock::Phase::Grid, .toLights = -since / 1000.0};
    if (now < startsAt_)
        return {.phase = Clock::Phase::Lights,
                .lights = std::min(kLights, 1 + static_cast<int>(std::floor(since / kLightEvery)))};
    return {.phase = Clock::Phase::Racing, .now = (now - startsAt_) / 1000.0};
}

const RoomRace::Clock& RoomRace::tick(double now) {
    const Clock at = clockAt(now);
    if (!std::exchange(ticked_, true) || at.phase > clock_.phase) {
        clock_ = at;
    } else if (at.phase == clock_.phase) {
        clock_.lights = std::max(at.lights, clock_.lights);
        clock_.toLights = js::min(at.toLights, clock_.toLights);
        clock_.now = js::max(at.now, clock_.now);
    }
    return clock_;
}

void RoomRace::rollUp(double pace, std::optional<double> pitLimit) {
    // Slower or nearer than this it isn't a rolling start (m/s, m)
    constexpr double kMoves = 5.0;
    constexpr double kNear = 5.0;
    constexpr double kNoPits = 120.0 / 3.6;
    // It takes so long at most (s): this, or so long after it should be there
    constexpr double kLeastWait = 12.0;
    constexpr double kLate = 8.0;
    formation_.reset();
    const double limit = pitLimit ? formationLimit(pitLimit) : kNoPits;
    pace = js::min(limit, js::max(0.0, pace));
    if (start_.start != StartKind::Rolling || pace <= kMoves)
        return;
    const double first =
        slot() == 0 ? laps_.distance()
                    : js::min(-kNear, laps_.distance() + static_cast<double>(slot()) * kRollingApart);
    if (first >= -kNear)
        return;
    formation_ = {.stage = formationStage(-first, pace, pace, Formation::Stage::Rolling),
                  .pace = pace,
                  .toLine = -first};
    formsFor_ = js::max(kLeastWait, -first / js::max(kMoves, pace) + kLate);
}

// ---- Laps ----

double RoomRace::lapsToRun() {
    if (!limit_)
        return start_.laps;
    if (clock_.now < *limit_)
        return kMostTimedLaps;
    if (!std::exchange(timeUpSeen_, true))
        for (Rival& rival : rivals_)
            if (rival.heard && !rival.racer.out)
                rival.seenAtTimeUp = std::max(0, static_cast<int>(std::floor(rival.racer.distance / lap_)));
    int most = laps_.lapsBy(*limit_);
    for (const Rival& rival : rivals_)
        if (!rival.racer.out)
            // What it says itself, once it has
            most = std::max(most, rival.lapsAtTimeUp.value_or(rival.seenAtTimeUp.value_or(0)));
    lastLap_ = lastLapAfter(most);
    // Where it was more laps until one of them spoke, this player has finished already
    laps_.finishAfter(*lastLap_);
    return *lastLap_;
}

int RoomRace::mostLaps() const {
    return limit_ ? lastLap_.value_or(kMostTimedLaps) : start_.laps;
}

bool RoomRace::flagIsOut() const {
    return hasFinished() || std::ranges::any_of(rivals_, [](const Rival& rival) {
               return rival.racer.finishedAt && !rival.racer.out;
           });
}

int RoomRace::lapAt(double distance) const {
    return std::max(1, std::min(mostLaps(), static_cast<int>(std::floor(distance / lap_)) + 1));
}

bool RoomRace::retire(OutReason why) {
    if (watches_ || retired_ || hasFinished())
        return false;
    retired_ = why;
    retireRival(own_.peer);
    return true;
}

RaceProgress RoomRace::progress() const {
    RaceProgress out;
    out.race = start_.id;
    out.distance = js::round(laps_.distance() * 10.0) / 10.0;
    out.finish = laps_.finishedAt();
    if (out.finish)
        out.laps = laps_.finishLaps();
    out.best = laps_.best();
    out.last = laps_.last();
    if (const double penalty = me_.penalty + carried_; penalty != 0.0)
        out.penalty = penalty;
    out.compound = kCompoundSlotNames[static_cast<std::size_t>(me_.tyres)];
    if (limit_ && clock_.now >= *limit_)
        out.lapsAtTimeUp = laps_.lapsBy(*limit_);
    out.retired = retired_.has_value();
    return out;
}

// ---- The others ----

RoomRace::Rival* RoomRace::rival(std::string_view peer) {
    const auto found =
        std::ranges::find_if(rivals_, [peer](const Rival& rival) { return rival.driver.peer == peer; });
    return found != rivals_.end() ? &*found : nullptr;
}

const RoomRace::Rival* RoomRace::rival(std::string_view peer) const {
    return const_cast<RoomRace*>(this)->rival(peer);
}

void RoomRace::setPresent(const std::vector<std::string>& peers) {
    present_ = {peers.begin(), peers.end()};
}

void RoomRace::see(std::span<const RemoteCar* const> cars, const Project& project) {
    const double now = clock_.phase == Clock::Phase::Racing ? clock_.now : 0.0;
    for (const RemoteCar* const car : cars) {
        if (!car->info.race || car->info.race->race != start_.id)
            continue;
        const auto slot = std::ranges::find(start_.grid, car->peer);
        // Only those on the grid race
        if (slot == start_.grid.end() || car->peer == own_.peer)
            continue;
        const RaceProgress& said = *car->info.race;
        Rival* it = rival(car->peer);
        if (it == nullptr) {
            it = &rivals_.emplace_back();
            it->driver.peer = car->peer;
            it->racer.car = rivals_.size();
            it->racer.grid = static_cast<std::size_t>(slot - start_.grid.begin());
        }
        it->heard = true;
        // The lap after the flag is none
        const int laps = static_cast<int>(std::floor(said.distance / lap_));
        it->log.note(said.finish && said.laps ? std::min(laps, *said.laps) : laps, said.last, now);
        if (car->info.name)
            it->driver.name = *car->info.name;
        it->driver.code = car->info.code;
        it->driver.colour = car->info.colour;
        // Where it is drawn, not where its last packet had it
        double ahead = wrapHalf(project(car->position, car->along) - car->along, lap_);
        if (!std::isfinite(ahead) || std::abs(ahead) > kMostAhead)
            ahead = 0.0;
        Racer& racer = it->racer;
        racer.distance = said.distance + (said.finish ? 0.0 : ahead);
        racer.speed = car->speedKmh / 3.6;
        racer.finishedAt = said.finish;
        racer.finishLaps = said.finish ? said.laps.value_or(mostLaps()) : 0;
        racer.best = said.best;
        racer.last = said.last;
        racer.penalty = said.penalty.value_or(0.0);
        // For good, whatever still comes of it
        if (said.retired && !said.finish) {
            if (!racer.why)
                racer.why = OutReason::Damage;
            racer.out = true;
            retireRival(car->peer);
        }
        if (said.compound)
            if (const auto name = std::ranges::find(kCompoundSlotNames, *said.compound);
                name != kCompoundSlotNames.end())
                it->tyres = static_cast<CompoundSlot>(name - kCompoundSlotNames.begin());
        if (said.lapsAtTimeUp)
            it->lapsAtTimeUp = said.lapsAtTimeUp;
        it->inPits = car->inPits;
        it->exempt = car->hazard || car->inPits || car->offTrack || car->silent || car->faltering;
    }
}

bool RoomRace::onOpeningLap(double distance) const {
    return inOpeningTruce(distance, lap_);
}

bool RoomRace::opensTo(const std::string& peer) {
    if (clock_.phase != Clock::Phase::Racing || start_.collisions == Collisions::Off ||
        ghosts_.contains(peer) || ghosts_.contains(own_.peer) || hasFinished())
        return false;
    const Rival* const other = rival(peer);
    if (other != nullptr && other->racer.finishedAt)
        return false;
    if (other != nullptr && other->heard &&
        lapped_.lets(own_.peer, laps_.distance(), peer, other->racer.distance, lap_))
        return false;
    if (start_.collisions == Collisions::On)
        return true;
    return other != nullptr && !onOpeningLap(laps_.distance()) && !onOpeningLap(other->racer.distance);
}

// ---- The order ----

std::vector<Racer> RoomRace::field() const {
    std::vector<Racer> out;
    if (!watches_)
        out.push_back({.car = 0,
                       .player = true,
                       .distance = laps_.distance(),
                       .speed = me_.speed,
                       .finishedAt = laps_.finishedAt(),
                       .finishLaps = laps_.finishLaps(),
                       .best = laps_.best(),
                       .last = laps_.last(),
                       .penalty = me_.penalty + carried_,
                       .grid = slot(),
                       .out = retired_.has_value(),
                       .why = retired_});
    for (const Rival& rival : rivals_) {
        Racer& racer = out.emplace_back(rival.racer);
        if (!rival.heard)
            racer.distance =
                laps_.startedAt() + (static_cast<double>(slot()) - static_cast<double>(racer.grid)) * kApart;
        if (!racer.out && !racer.finishedAt && clock_.phase == Clock::Phase::Racing &&
            !present_.contains(rival.driver.peer)) {
            racer.out = true;
            racer.why = OutReason::Disconnected;
        }
    }
    return out;
}

const RaceState& RoomRace::drive(const Own& own) {
    me_ = own;
    const bool racing = clock_.phase == Clock::Phase::Racing;
    if (racing && !watches_ && !retired_ && !isReturning()) {
        const double laps = lapsToRun();
        laps_.update(own.s, clock_.now, {.laps = laps, .flag = flagIsOut()});
    }
    if (racing)
        lapsToRun();

    std::vector<Racer> cars = field();
    if (racing)
        for (const Racer& racer : cars)
            splits_.pass(racer.car, clock_.now, racer.distance);
    std::vector<Racer> ordered = cars;
    putInOrder(ordered, lap_);

    state_ = {};
    state_.online = true;
    state_.phase = !racing                      ? RaceState::Phase::Lights
                   : !watches_ && hasFinished() ? RaceState::Phase::Finished
                                                : RaceState::Phase::Racing;
    state_.lights = clock_.lights;
    if (clock_.phase == Clock::Phase::Grid)
        state_.gridFor = clock_.toLights;
    state_.now = clock_.now;
    if (start_.qualifying)
        for (const QualifyingTime& time : *start_.qualifying)
            if (const Rival* const it = rival(time.peer); it != nullptr || time.peer == own_.peer)
                state_.qualifiers.push_back(
                    {.car = it != nullptr ? it->racer.car : 0, .player = it == nullptr, .lap = time.lap});
    order(ordered);
    if (!watches_ && !retired_)
        judgeBlue(cars);
    if (hasFinished()) {
        if (closed_.empty() && resultClosed(ordered, clock_.now,
                                            limit_ ? timedResultCloses(ordered.front().best) : kResultCloses))
            close(ordered);
        reportFinish();
    }
    if (book_ && racing && book_->due(clock_.now * 1000.0))
        publish();
    if (racing && formation_)
        judgeFormation(ordered);
    state_.formation = racing ? formation_ : std::nullopt;

    if (result_ && (hasFinished() || result_->final || retired_ || watches_)) {
        state_.results = official(cars);
        state_.closed = result_->final;
        state_.official = true;
        const auto me = std::ranges::find_if(state_.results, &RaceResult::player);
        if (me != state_.results.end() && hasFinished())
            state_.position = static_cast<std::size_t>(me - state_.results.begin()) + 1;
    } else if (!closed_.empty()) {
        state_.results = closed_;
        state_.closed = true;
    } else if (hasFinished()) {
        state_.results = classify(ordered, lap_, mostLaps(), false);
    }
    state_.laps = limit_ ? lastLap_ : std::optional(start_.laps);
    if (limit_)
        state_.timeLeft = racing ? js::max(0.0, *limit_ - clock_.now) : *limit_;
    if (racing) {
        state_.calls = callsNow();
        if (!watches_ && !retired_)
            state_.splits = playerSplits_.look(splits_, clock_.now, ordered);
    }
    if (!watches_ && !retired_)
        state_.blue = blue_.shown();
    return state_;
}

void RoomRace::order(const std::vector<Racer>& ordered) {
    const bool racing = clock_.phase == Clock::Phase::Racing;
    double before = 0.0;
    for (std::size_t i = 0; i < ordered.size(); i++) {
        const Racer& racer = ordered[i];
        const Racer& leader = ordered.front();
        double gap = 0.0;
        if (racing && i > 0) {
            // Out of the race it still is where it is
            if (racer.finishedAt && leader.finishedAt) {
                gap = js::max(0.0, *racer.time() - *leader.time());
            } else {
                constexpr double kBeside = 0.5;
                constexpr double kSlowest = 8.0;
                const std::optional<double> timed = splits_.gap(clock_.now, leader.car, racer.distance);
                const double behind = js::max(0.0, leader.distance - racer.distance);
                if (timed && (*timed > 0.0 || behind < kBeside))
                    gap = *timed;
                else if (behind > 0.0)
                    // The leader was nowhere yet that this one has reached
                    gap = behind / js::max(js::max(kSlowest, racer.speed), leader.speed * 0.5);
            }
        }
        gap = js::max(before, gap);
        const Rival* const rival = racer.car > 0 ? &rivals_[racer.car - 1] : nullptr;
        RaceState::Standing& out =
            state_.order.emplace_back(RaceState::Standing{.car = racer.car,
                                                          .player = racer.player,
                                                          .lap = lapAt(racer.distance),
                                                          .gap = gap,
                                                          .finished = racer.finishedAt.has_value(),
                                                          .out = racer.out,
                                                          .why = racer.why,
                                                          .best = racer.best,
                                                          .last = racer.last,
                                                          .penalty = racer.penalty,
                                                          .s = wrap(racer.distance, lap_),
                                                          .distance = racer.distance,
                                                          .grid = racer.grid});
        if (i > 0)
            out.interval = js::max(0.0, gap - before);
        before = gap;
        out.inPits = (rival != nullptr ? rival->inPits : me_.inPits) && !out.finished && !out.out;
        out.tyres = rival != nullptr ? rival->tyres : me_.tyres;
        if (racer.player) {
            out.stops = me_.stops;
            state_.position = i + 1;
        }
    }
    state_.lap = lapAt(!watches_ ? laps_.distance() : !ordered.empty() ? ordered.front().distance : 0.0);
}

void RoomRace::judgeBlue(const std::vector<Racer>& field) {
    const double seconds = sinceLast(blueAt_, clock_.now);
    if (clock_.phase != Clock::Phase::Racing || hasFinished() || me_.inPits || formation_) {
        blue_.clear();
        return;
    }
    std::vector<BlueFlags::Lapper> lappers;
    for (const Racer& racer : field) {
        if (racer.player || racer.finishedAt || racer.out)
            continue;
        const Rival& rival = rivals_[racer.car - 1];
        if (!rival.heard || rival.exempt || racer.distance - laps_.distance() < 0.5 * lap_)
            continue;
        lappers.push_back({.car = racer.car,
                           .behind = wrap(laps_.distance() - racer.distance, lap_),
                           .speed = js::max(0.0, racer.speed)});
    }
    blue_.update(seconds, lappers);
}

void RoomRace::judgeFormation(const std::vector<Racer>& ordered) {
    const std::string& peer = start_.grid.front();
    const Rival* const it = rival(peer);
    const std::size_t first = it != nullptr ? it->racer.car : 0;
    auto pole = std::ranges::find(ordered, first, &Racer::car);
    if (it == nullptr && peer != own_.peer)
        pole = ordered.begin();
    if (pole == ordered.end() || pole->out || pole->distance >= 0.0 || clock_.now >= formsFor_) {
        formation_.reset();
        return;
    }
    formation_->toLine = -pole->distance;
    formation_->stage = formationStage(formation_->toLine, pole->speed, formation_->pace, formation_->stage);
}

// ---- The result ----

void RoomRace::close(const std::vector<Racer>& ordered) {
    // Who is out by now stays out
    for (const Racer& racer : ordered) {
        if (racer.car == 0 || !racer.out)
            continue;
        Racer& kept = rivals_[racer.car - 1].racer;
        kept.out = true;
        if (!kept.why)
            kept.why = racer.why;
    }
    closed_ = classify(ordered, lap_, mostLaps(), true);
}

void RoomRace::keepBook() {
    book_.emplace(start_);
}

void RoomRace::reportFinish() {
    if (!finish_)
        finish_ = Finished{.race = start_.id,
                           .time = *laps_.finishedAt(),
                           .penalty = me_.penalty + carried_,
                           .laps = laps_.finishLaps(),
                           .bestLap = laps_.best(),
                           .disqualified = me_.disqualified,
                           .trackLimits = std::min(99, me_.strikes)};
    if (book_) {
        if (!book_->has(own_.peer) && !book_->isFinal())
            takeFinish(own_.peer, *finish_);
        return;
    }
    const bool heard = result_ && std::ranges::any_of(result_->rows, [this](const ResultRow& row) {
                           return row.peer == own_.peer && row.time;
                       });
    if (heard || finishSends_ >= kMostTold || (finishSent_ && clock_.now - *finishSent_ < kTellAgain))
        return;
    finishSends_++;
    finishSent_ = clock_.now;
    letters_.emplace_back(*finish_);
}

void RoomRace::takeFinish(const std::string& peer, const Finished& finish) {
    if (!book_)
        return;
    if (book_->has(peer) || book_->isFinal()) {
        // It hasn't heard of it
        if (result_)
            letters_.emplace_back(*result_);
        return;
    }
    const Rival* const it = rival(peer);
    const bool seen = peer == own_.peer || (it != nullptr && it->heard);
    if (book_->problem(peer, finish, {.shortestLap = lap_ / kFastest, .now = clock_.now, .seen = seen}) !=
        ResultBook::Refusal::None)
        return;
    book_->add(peer, finish, clock_.now * 1000.0);
    publish();
}

void RoomRace::retireRival(const std::string& peer) {
    if (book_ && !book_->isFinal() && book_->retire(peer) && book_->anyFinished())
        publish();
}

void RoomRace::publish() {
    if (book_->due(clock_.now * 1000.0))
        book_->close();
    result_ = book_->result([this](const std::string& peer) -> std::optional<ResultBook::Progress> {
        const Rival* const it = rival(peer);
        if (it == nullptr && peer != own_.peer)
            return std::nullopt;
        const double distance = it != nullptr ? it->racer.distance : laps_.distance();
        return ResultBook::Progress{.distance = distance,
                                    .laps = std::max(0, static_cast<int>(std::floor(distance / lap_)))};
    });
    letters_.emplace_back(*result_);
}

bool RoomRace::keepBook(double now, std::span<const RemoteCar* const> cars, const Project& project) {
    if (!book_ || book_->isFinal())
        return false;
    if (tick(now).phase != Clock::Phase::Racing)
        return true;
    see(cars, project);
    if (book_->due(clock_.now * 1000.0))
        publish();
    return !book_->isFinal();
}

void RoomRace::take(const Result& result) {
    if (result.race == start_.id && !(result_ && result_->final && !result.final))
        result_ = result;
}

std::vector<RaceResult> RoomRace::official(const std::vector<Racer>& field) const {
    std::vector<Racer> rows;
    for (const ResultRow& row : result_->rows) {
        const Rival* const it = rival(row.peer);
        // Nobody here ever knew it
        if (it == nullptr && row.peer != own_.peer)
            continue;
        const std::size_t car = it != nullptr ? it->racer.car : 0;
        const auto known = std::ranges::find(field, car, &Racer::car);
        Racer& racer = rows.emplace_back();
        racer.car = car;
        racer.player = it == nullptr;
        racer.distance = known != field.end() ? known->distance : row.laps * lap_;
        if (row.time) {
            racer.finishedAt = *row.time - row.penalty;
            racer.finishLaps = row.laps;
        }
        racer.penalty = row.penalty;
        racer.best = row.bestLap || known == field.end() ? row.bestLap : known->best;
        racer.out = row.notFinished;
        racer.disqualified = row.disqualified;
        if (row.notFinished && known != field.end())
            racer.why = known->why;
        racer.grid = static_cast<std::size_t>(std::max(1, row.grid) - 1);
    }
    return classify(rows, lap_, mostLaps(), result_->final);
}

// ---- Back in the race ----

void RoomRace::beginReturn() {
    if (!watches_)
        return_ = Return::Asked;
}

void RoomRace::takeRecord(const RejoinRecord& record) {
    if (return_ != Return::Asked)
        return;
    return_ = Return::Told;
    record_ = record;
}

void RoomRace::goOn(double s) {
    if (return_ != Return::Told)
        return;
    // The box may be on the lap before: never farther than it had come, but for a car's length that would
    // cost it a whole lap otherwise (the web's does)
    constexpr double kNearly = 2.0;
    const double fromLine = s > lap_ / 2.0 ? s - lap_ : s;
    const double back = wrap(record_->distance - s + kNearly, lap_) - kNearly;
    const double distance = record_->distance <= fromLine ? fromLine : record_->distance - back;
    laps_.resume(s, distance, clock_.now, record_->laps, record_->best);
    carried_ = record_->penalty;
    return_ = Return::Done;
    record_.reset();
    say({.kind = RaceCall::Kind::Note,
         .limit = static_cast<double>(laps_.laps() + 1),
         .note = RaceCall::Note::Back});
}

std::optional<RejoinRecord> RoomRace::recordOf(const std::string& peer) {
    const Rival* const it = rival(peer);
    if (!book_ || book_->isFinal() || it == nullptr || it->racer.finishedAt || it->racer.out ||
        book_->has(peer))
        return std::nullopt;
    RejoinRecord out;
    if (it->heard)
        out.distance = js::round(it->racer.distance * 10.0) / 10.0;
    out.laps = it->log.laps(std::max(0, static_cast<int>(std::floor(it->racer.distance / lap_))));
    out.best = it->racer.best;
    out.penalty = it->racer.penalty;
    return out;
}

// ---- What the player is told ----

void RoomRace::say(RaceCall call) {
    call.id = ++calls_;
    call.at = clock_.now;
    said_.insert(said_.begin(), {clock_.now + kSaid, std::move(call)});
    if (said_.size() > kMostSaid)
        said_.resize(kMostSaid);
}

std::optional<RaceCall> RoomRace::truceCall() {
    if (!hasTruce(start_.collisions) || watches_)
        return std::nullopt;
    const bool ghost = ghosts_.contains(own_.peer);
    RaceCall out{.kind = RaceCall::Kind::Note};
    if (clock_.now <= kTruceSaid && !ghost) {
        out.id = kTruceCall;
        out.note = RaceCall::Note::Truce;
        if (lap_ > kLongestTruce)
            out.limit = kLongestTruce / 1000.0;
        return out;
    }
    if (isReturning() || hasFinished())
        return std::nullopt;
    if (onOpeningLap(laps_.distance())) {
        inTruce_ = true;
        truceOver_.reset();
    } else if (std::exchange(inTruce_, false)) {
        truceOver_ = clock_.now;
    }
    if (ghost)
        return std::nullopt;
    out.id = kTruceEndCall;
    if (inTruce_) {
        const std::optional<int> seconds = truceCountdown(laps_.distance(), me_.speed, lap_);
        if (!seconds)
            return std::nullopt;
        out.note = RaceCall::Note::TruceEnds;
        out.limit = *seconds;
        return out;
    }
    if (!truceOver_ || clock_.now - *truceOver_ > kTruceOverSaid)
        return std::nullopt;
    out.note = RaceCall::Note::TruceOver;
    return out;
}

std::vector<RaceCall> RoomRace::callsNow() {
    std::vector<RaceCall> out;
    for (const auto& [until, call] : said_)
        if (clock_.now <= until)
            out.push_back(call);
    if (std::optional<RaceCall> truce = truceCall())
        out.push_back(*truce);
    if (ghosts_.contains(own_.peer) && clock_.now <= kGhostSaid) {
        const bool isNew = std::ranges::find(start_.onProbation, own_.peer) != start_.onProbation.end();
        out.push_back({.id = kGhostCall,
                       .kind = RaceCall::Kind::Note,
                       .note = isNew ? RaceCall::Note::NewDriver : RaceCall::Note::LetThrough});
    }
    if (out.size() > kMostShown)
        out.resize(kMostShown);
    return out;
}

std::vector<RoomRace::Driver> RoomRace::drivers() const {
    std::vector<Driver> out{own_};
    for (const Rival& rival : rivals_)
        out.push_back(rival.driver);
    // In the order of the grid, so that nobody's changes as one passes another
    std::vector<CodeEntry> entries;
    const auto add = [&entries](const Driver& driver) {
        entries.push_back({.id = driver.peer, .code = driver.code, .name = driver.name});
    };
    for (const std::string& peer : start_.grid)
        if (const auto it = std::ranges::find(out, peer, &Driver::peer);
            it != out.end() && !(watches_ && it == out.begin()))
            add(*it);
    for (const auto& [peer, code] : ownCodes(entries))
        std::ranges::find(out, peer, &Driver::peer)->code = code;
    return out;
}

RaceState renumbered(RaceState race, std::span<const std::size_t> numbers) {
    const auto to = [numbers](std::size_t& car) {
        if (car < numbers.size())
            car = numbers[car];
    };
    for (RaceState::Standing& standing : race.order)
        to(standing.car);
    for (RaceState::Qualifier& qualifier : race.qualifiers)
        to(qualifier.car);
    for (RaceResult& result : race.results)
        to(result.car);
    for (RaceCall& call : race.calls) {
        to(call.car);
        if (call.other)
            to(*call.other);
    }
    if (race.splits.ahead)
        to(race.splits.ahead->car);
    if (race.splits.behind)
        to(race.splits.behind->car);
    if (race.blue)
        to(race.blue->car);
    return race;
}

} // namespace lcd::net
