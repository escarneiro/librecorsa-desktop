#include "net/race_desk.hpp"

#include "core/jsmath.hpp"
#include "net/room_drivers.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd::net {

namespace {

/// What is shown is looked at so often (ms)
constexpr double kLook = 50.0;
/// The same two cars are reported again only after so long (ms)
constexpr double kTouchAgain = 1500.0;
/// A quicker lap in qualifying is none (ms)
constexpr double kShortestLap = 10'000.0;

double tenths(double metres) {
    return js::round(metres * 10.0) / 10.0;
}

template <class... F> struct Cases : F... {
    using F::operator()...;
};
template <class... F> Cases(F...) -> Cases<F...>;

} // namespace

RaceDesk::RaceDesk(Room& room) : room_(room) {
    room_.setListener([this](const CarPacket& packet, double at) {
        if (packet.info.race)
            if (RoomRace* const race = raceOf(packet.info.race->race))
                race->hear(packet.peer, packet, at);
    });
}

void RaceDesk::setRoad(const Track* track, std::string trackId, bool pitLane) {
    // The race is on the last one
    if (race_)
        leave();
    session_.reset();
    reading_.reset();
    track_ = track;
    trackId_ = std::move(trackId);
    pitLane_ = pitLane;
}

// ---- What the room says ----

void RaceDesk::take(const RoomNews& news) {
    std::visit(Cases{[this](const said::RaceStarted& it) { begin(it.start); },
                     [this](const said::RaceEnded& it) {
                         if (kept_ && kept_->start().id == it.race)
                             kept_.reset();
                         if (race_ && race_->start().id == it.race)
                             drop();
                     },
                     [this](const said::QualifyingStarted& it) {
                         // The race before it is over for everybody
                         kept_.reset();
                         drop();
                         if (track_ == nullptr)
                             return;
                         session_ = {
                             .room = it.session, .lap = 0, .best = std::nullopt, .computersTimed = false};
                         // Instead of a way back to practice
                         orders_.clear();
                         orders_.emplace_back(Qualifies{});
                     },
                     [this](const said::QualifyingEnded&) {
                         session_.reset();
                         reading_.reset();
                     },
                     [this](const said::LobbyChanged&) {
                         if (!room_.lobby())
                             return;
                         for (std::optional<RoomRace>* race : {&race_, &kept_})
                             if (*race) {
                                 tellPresent(**race);
                                 // The host's own is set as it is shown
                                 if (!room_.isHost())
                                     (*race)->setFlag(room_.lobby()->flag);
                             }
                     },
                     [this](const said::CarFinished& it) {
                         for (std::optional<RoomRace>* race : {&race_, &kept_})
                             if (*race)
                                 (*race)->takeFinish(it.peer, it.finish);
                     },
                     [this](const said::ResultCame& it) {
                         if (race_)
                             race_->take(it.result);
                     },
                     [this](const said::BackAgain& it) {
                         RoomRace* const race = raceOf(it.race);
                         if (race == nullptr)
                             return;
                         room_.sendRecord(it.peer, it.race, race->recordOf(it.peer));
                         for (const Call& call : race->calls().all())
                             room_.sendCall({.race = it.race, .call = call, .replay = true}, it.peer);
                     },
                     [this](const said::CallCame& it) {
                         if (RoomRace* const race = raceOf(it.call.race))
                             race->takeCall(it.call.call, it.call.replay);
                     },
                     [this](const said::TouchReported& it) {
                         if (RoomRace* const race = raceOf(it.touch.race))
                             race->touched(it.peer, it.touch.other, it.touch.at, it.touch.closing,
                                           room_.hostTime(now_));
                     },
                     [this](const said::CallAsked& it) {
                         if (RoomRace* const race = raceOf(it.order.race)) {
                             race->direct(it.order.peer, it.order.order);
                             send(*race);
                         }
                     },
                     [this](const said::FlagWanted& it) {
                         if (RoomRace* const race = raceOf(it.flag.race))
                             if (const auto flag = race->wave(it.flag.flag))
                                 room_.setFlag(flag);
                     },
                     [this](const said::FlagIgnored& it) {
                         if (RoomRace* const race = raceOf(it.breach.race)) {
                             race->takeBreach(it.peer, it.breach);
                             send(*race);
                         }
                     },
                     [this](const said::RecordCame& it) {
                         if (!race_ || !race_->isReturning() || it.record.race != race_->start().id)
                             return;
                         if (it.record.car) {
                             race_->takeRecord(*it.record.car);
                             order(it.record.car->distance);
                         } else {
                             // Finished, or out: there is only to watch
                             drop();
                         }
                     },
                     [](const auto&) {}},
               news);
}

void RaceDesk::begin(const RaceStart& start) {
    kept_.reset();
    session_.reset();
    reading_.reset();
    if (track_ == nullptr || start.track != trackId_ ||
        std::ranges::find(start.grid, room_.peer()) == start.grid.end())
        drop();
    race_.reset();
    computers_.clear();
    shown_.reset();
    if (track_ == nullptr || start.track != trackId_)
        return;
    RoomRace::Driver own{.peer = room_.peer(), .name = {}, .code = {}, .colour = {}};
    std::vector<RoomRace::Driver> roster;
    if (room_.lobby()) {
        for (const RoomPlayer& player : room_.lobby()->players) {
            roster.push_back(
                {.peer = player.peer, .name = player.name, .code = player.code, .colour = player.colour});
            if (player.peer == own.peer)
                own = roster.back();
        }
        for (const RoomDriver& driver : room_.lobby()->computerDrivers)
            roster.push_back(
                {.peer = driver.id, .name = driver.name, .code = driver.code, .colour = driver.colour});
    }
    race_.emplace(start, track_->length(), std::move(own), roster);
    touches_.clear();
    if (room_.isHost()) {
        RoomRace::Keeps keeps{.pitLane = pitLane_, .exempt = {}};
        if (room_.lobby())
            for (const RoomDriver& driver : room_.lobby()->computerDrivers)
                keeps.exempt.push_back(driver.id);
        race_->keepBook(keeps);
    } else if (room_.lobby()) {
        race_->setFlag(room_.lobby()->flag);
    }
    const double now = room_.raceTime(now_);
    const bool late = !room_.isHost() && room_.knowsClock() && race_->isUnderWay(now);
    if (late)
        room_.askForRecord(start.id, !race_->watches());
    if (race_->watches()) {
        // The computer's drivers need somebody to drive them
        if (room_.isHost() && room_.lobby() && !room_.lobby()->computerDrivers.empty())
            order(std::nullopt);
        return;
    }
    if (late)
        race_->beginReturn();
    else
        order(std::nullopt);
}

void RaceDesk::order(std::optional<double> backAt) {
    const RaceStart& start = race_->start();
    placed_ = false;
    calls_ = 0;
    spoilt_ = 0;
    goesFrom_.reset();
    const RoomRules rules = start.rules.value_or(RoomRules{});
    const int stops = requiredStops(rules.pitStops, start.laps, pitLane_);
    std::optional<Begins::Computers> computers;
    if (room_.isHost() && !backAt && room_.lobby()) {
        computers = {.places = {},
                     .skill = roomSkill(room_.lobbySettings()),
                     .collisions = start.collisions,
                     .laps = start.laps,
                     .minutes = start.raceMinutes.value_or(0),
                     .stops = stops};
        for (const RoomDriver& driver : room_.lobby()->computerDrivers)
            if (const auto slot = std::ranges::find(start.grid, driver.id); slot != start.grid.end()) {
                computers_.push_back(driver);
                computers->places.push_back(static_cast<std::size_t>(slot - start.grid.begin()));
            }
        if (computers_.empty())
            computers.reset();
    }
    reported_.assign(computers_.size(), false);
    // Instead of a way back to practice
    orders_.clear();
    orders_.emplace_back(
        Begins{.run = ++run_,
               .slot = race_->slot(),
               .cars = start.grid.size(),
               .rolling = start.start == StartKind::Rolling,
               .manualStart = start.manualStart,
               .rules = start.rules.value_or(RoomRules{}),
               .carClass = start.carClass,
               .backAt = backAt ? std::optional(wrap(*backAt, track_->length())) : std::nullopt,
               .stops = stops,
               .computers = std::move(computers),
               .outside = race_->watches()});
}

void RaceDesk::drop() {
    if (race_ && (!race_->watches() || !computers_.empty()))
        orders_.emplace_back(Leaves{});
    race_.reset();
    computers_.clear();
    shown_.reset();
}

void RaceDesk::leave() {
    if (!race_)
        return;
    const RoomRace& race = *race_;
    const RaceState& state = race.state();
    const bool othersRace = std::ranges::any_of(
        state.order, [](const RaceState::Standing& it) { return !it.player && !it.finished && !it.out; });
    if (room_.isHost() && race.hasFinished() && othersRace)
        kept_.emplace(std::move(*race_));
    else
        room_.leaveRace();
    drop();
}

// ---- Once a picture ----

void RaceDesk::follow(double now, const Own* own) {
    now_ = now;
    time(own);
    if (!race_ || !room_.knowsClock())
        return;
    race_->tick(room_.raceTime(now));
    ownUsual_ = own != nullptr ? own->usual : std::nullopt;
    if (own != nullptr && !race_->watches())
        follow(own->car);
    else if (race_->watches())
        race_->drive({});
    send(*race_);

    const RaceState& state = race_->state();
    const bool ready = race_->watches() || placed_;
    if (!ready)
        return;
    if (shown_ == nullptr || now >= shownAt_ + kLook || shown_->phase != state.phase ||
        shown_->lights != state.lights || shown_->formation.has_value() != state.formation.has_value() ||
        shown_->closed != state.closed) {
        shown_ = std::make_shared<const RaceState>(state);
        shownAt_ = now;
    }
}

void RaceDesk::follow(const DriveState& car) {
    placements_ = car.placements;
    // The order may still be on its way
    if (!car.ownRace || car.ownRace->run != run_)
        return;
    const OwnRace::Reading& reading = *car.ownRace;
    if (!std::exchange(placed_, true)) {
        if (race_->isReturning()) {
            race_->goOn(car.place.s);
        } else {
            race_->lineUp(car.place.s);
            race_->rollUp(std::abs(car.place.forwards),
                          car.pit ? std::optional(car.pit->limitKmh) : std::nullopt);
        }
    }
    for (; calls_ < reading.calls.size(); calls_++) {
        RaceCall call = reading.calls[calls_];
        call.car = 0;
        race_->say(call);
    }
    if (std::exchange(spoilt_, reading.spoilt) != reading.spoilt)
        race_->spoilLap();
    if (car.damage && car.damage->out)
        race_->retire(OutReason::Damage);
    if (goesFrom_ && car.placements != *goesFrom_) {
        goesFrom_.reset();
        race_->putBack(car.place.s);
    }
    race_->drive({.s = car.place.s,
                  .speed = std::abs(car.place.forwards),
                  .inPits = car.place.pit.has_value(),
                  .tyres = car.compound,
                  .penalty = reading.penalty,
                  .disqualified = reading.disqualified,
                  .strikes = reading.strikes,
                  .stops = car.pit ? car.pit->stops : 0});
    if (race_->goesToPits()) {
        goesFrom_ = car.placements;
        orders_.emplace_back(ToPits{});
    }
}

RoomRace* RaceDesk::raceOf(std::string_view id) {
    for (std::optional<RoomRace>* race : {&race_, &kept_})
        if (*race && (*race)->start().id == id)
            return &**race;
    return nullptr;
}

bool RaceDesk::isJudged() const {
    return race_ && race_->start().rules.value_or(RoomRules{}).stewards &&
           race_->clock().phase == RoomRace::Clock::Phase::Racing;
}

void RaceDesk::heard(const CarPacket& packet) {
    if (!race_ || !race_->hasSteward())
        return;
    CarPacket theirs = packet;
    theirs.at = room_.hostTime(now_);
    race_->hear(theirs.peer, theirs, theirs.at);
}

void RaceDesk::touched(const std::string& own, const std::string& other, double closing) {
    if (!isJudged())
        return;
    const double now = room_.hostTime(now_);
    const auto [last, fresh] = touches_.try_emplace({own, other}, now);
    if (!fresh && now - last->second <= kTouchAgain)
        return;
    last->second = now;
    if (room_.isHost())
        race_->touched(own, other, now, closing, now);
    else
        room_.reportTouch({.race = race_->start().id,
                           .other = other,
                           .at = now,
                           .closing = js::round(closing * 100.0) / 100.0});
}

bool RaceDesk::direct(const std::string& peer, const DirectorOrder& order) {
    if (!race_)
        return false;
    if (!room_.isHost())
        return room_.sendOrder(peer, order);
    const bool done = race_->direct(peer, order);
    send(*race_);
    return done;
}

bool RaceDesk::wave(const FlagOrder& order) {
    if (!race_)
        return false;
    if (!room_.isHost())
        return room_.askForFlag(order);
    const std::optional<RaceFlagShown> flag = race_->wave(order);
    if (flag)
        room_.setFlag(flag);
    return flag.has_value();
}

std::vector<RoadYellow::Car> RaceDesk::onRoad(std::span<const RemoteCar* const> cars) const {
    // Slower than this its own speed there matters (m/s)
    constexpr double kSlow = 9.0;
    std::vector<RoadYellow::Car> out;
    for (const RemoteCar* const car : cars) {
        if (!car->info.race || car->info.race->race != race_->start().id || !car->solid || car->silent ||
            car->faltering)
            continue;
        const Track::Projection at = track_->project(car->position.x, car->position.z, car->along);
        const TrackSample road = track_->sampleAt(at.s);
        const double size = js::hypot(road.tangent.x, road.tangent.z);
        const double speed = car->speedKmh / 3.6;
        out.push_back(
            {.peer = car->peer,
             .s = at.s,
             .lateral = at.lateral,
             .halfWidth = road.width / 2.0,
             .speed = speed,
             .along = (car->velocity.x * road.tangent.x + car->velocity.z * road.tangent.z) /
                      (size > 0.0 ? size : 1.0),
             .hazard = car->hazard,
             .racing = !car->info.race->finish,
             .distance = car->info.race->distance,
             .own = speed < kSlow && usual_ ? usual_(car->info.vehicle.value_or(""), at.s) : std::nullopt});
    }
    return out;
}

void RaceDesk::see(std::span<const RemoteCar* const> cars, const CarPacket* packet) {
    const RoomRace::Project project = [this](const Vector3& place, double near) {
        return track_->project(place.x, place.z, near).s;
    };
    if (race_ && track_ != nullptr) {
        race_->see(cars, project);
        const double now = room_.hostTime(now_);
        if (race_->hasSteward()) {
            if (packet != nullptr && placed_ && !race_->watches() && !race_->hasRetired()) {
                CarPacket own = *packet;
                own.at = now;
                race_->hear(room_.peer(), own, now);
            }
        }
        race_->judge(now);
        if (placed_) {
            // Where nobody knows better
            constexpr double kSlowest = 30.0;
            const std::vector<GridSlot>& grid = track_->data().grid;
            const double first =
                grid.empty() || grid.front().s >= 0.5 * track_->length() ? 0.0 : grid.front().s;
            race_->watchFlags(ownUsual_.value_or(js::max(kSlowest, race_->speed())) * 3.6,
                              js::max(0.0, first), onRoad(cars));
        }
        send(*race_);
    }
    if (!kept_ || track_ == nullptr)
        return;
    const bool goesOn = kept_->keepBook(room_.raceTime(now_), cars, project);
    send(*kept_);
    if (!goesOn)
        kept_.reset();
}

void RaceDesk::tellPresent(RoomRace& race) const {
    std::vector<std::string> present;
    std::vector<std::string> out;
    for (const RoomPlayer& player : room_.lobby()->players)
        present.push_back(player.peer);
    for (const RoomDriver& driver : room_.lobby()->computerDrivers)
        (driver.out ? out : present).push_back(driver.id);
    race.setPresent(present, out);
}

void RaceDesk::report(std::span<const RoomComputers::Reading> readings) {
    for (std::size_t i = 0; race_ && i < std::min(readings.size(), computers_.size()); i++) {
        const RoomComputers::Reading& is = readings[i];
        if (reported_[i] || (!is.finishedAt && !is.out))
            continue;
        reported_[i] = true;
        const std::string& id = computers_[i].id;
        if (is.finishedAt) {
            race_->takeFinish(id, {.race = race_->start().id,
                                   .time = *is.finishedAt,
                                   .laps = is.finishLaps,
                                   .bestLap = is.best});
        } else {
            race_->retireRival(id);
            room_.setComputerOut(id);
        }
    }
    if (race_)
        send(*race_);
}

bool RaceDesk::wantsUsualLap() const {
    return session_ && !session_->computersTimed && room_.isHost() && room_.lobby() &&
           !room_.lobby()->computerDrivers.empty();
}

void RaceDesk::takeUsualLap(double lap) {
    if (!wantsUsualLap())
        return;
    session_->computersTimed = true;
    const double skill = roomSkill(room_.lobbySettings());
    room_.setComputerLaps(session_->room.id,
                          computerLaps(
                              room_.lobby()->computerDrivers, js::round(lap),
                              [&](std::size_t place) { return paceAtSkill(driverProfiles()[place], skill); },
                              session_->room.id));
}

void RaceDesk::send(RoomRace& race) {
    for (const RoomRace::Letter& letter : race.letters())
        std::visit(Cases{[this](const Finished& finish) { room_.reportFinish(finish); },
                         [this](const Result& result) { room_.sendResult(result); },
                         [this](const Called& call) { room_.sendCall(call, std::nullopt); },
                         [this](const FlagBroken& breach) { room_.reportBreach(breach.flag, breach.why); }},
                   letter);
}

void RaceDesk::time(const Own* own) {
    reading_.reset();
    if (!session_ || !session_->room.endsAt || !room_.knowsClock())
        return;
    const double left = js::max(0.0, *session_->room.endsAt - room_.hostTime(now_)) / 1000.0;
    if (own != nullptr) {
        const LapTimes& times = own->car.times;
        const bool done = session_->lap != 0 && times.lap == session_->lap + 1;
        session_->lap = times.lap;
        if (done && times.last && times.lastCounts && *times.last >= kShortestLap && !own->autopilot &&
            left > 0.0 && (!session_->best || *times.last < *session_->best)) {
            session_->best = times.last;
            room_.reportLap(*times.last);
        }
    }
    reading_ = {.left = left,
                .lastLap = false,
                .counts = own != nullptr && own->car.times.counts,
                .best = session_->best};
}

// ---- What the others hear and may do ----

std::optional<RaceProgress> RaceDesk::progress(const DriveState& car) const {
    if (race_ && placed_)
        return race_->progress();
    if (!session_)
        return std::nullopt;
    RaceProgress out;
    out.race = session_->room.id;
    out.distance = tenths(car.place.s);
    out.best = session_->best;
    out.compound = kCompoundSlotNames[static_cast<std::size_t>(car.compound)];
    return out;
}

std::optional<SharedRoad::Rules::Race> RaceDesk::rules() {
    if (!race_ || !placed_)
        return std::nullopt;
    return SharedRoad::Rules::Race{
        .id = race_->start().id,
        .racing = race_->clock().phase == RoomRace::Clock::Phase::Racing,
        .finished = race_->hasFinished(),
        .open = [this](const RemoteCar& car) { return race_ && race_->opensTo(car.peer); },
        .slot = [this](const std::string& peer) -> std::size_t {
            if (!race_)
                return 0;
            const std::vector<std::string>& grid = race_->start().grid;
            return static_cast<std::size_t>(std::ranges::find(grid, peer) - grid.begin());
        }};
}

bool RaceDesk::heldOnGrid() const {
    return race_ && placed_ && race_->clock().phase != RoomRace::Clock::Phase::Racing;
}

std::optional<double> RaceDesk::lightsAt() const {
    if (!race_ || !room_.knowsClock())
        return std::nullopt;
    return race_->start().lightsAt - room_.raceTime(0.0);
}

std::optional<double> RaceDesk::startsAt() const {
    if (!race_ || !room_.knowsClock())
        return std::nullopt;
    return race_->startsAt() - room_.raceTime(0.0);
}

} // namespace lcd::net
