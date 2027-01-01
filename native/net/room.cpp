#include "net/room.hpp"

#include "core/jsmath.hpp"
#include "net/checks.hpp"
#include "net/driver_code.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

// Ported from the web version's src/lib/sim/multiplayer-sync.ts (the lobby, race start and clock parts,
// update's sending half, and what its room server says of a room) and src/lib/net/room-config.ts. Left out
// until their step: races at set times (11.14)

namespace lcd::net {

namespace {

using js::Value;

// Of a guest in a second, no more is taken
constexpr int kMostStates = 90;
constexpr int kMostMessages = 20;
/// A guest that was let go hears why first (ms)
constexpr double kRefusedCloses = 1500.0;
/// The host keeps a silent guest so long, and a guest its silent host (ms)
constexpr double kSilent = 8000.0;
/// The lobby anyway, without news (ms)
constexpr double kLobbyEvery = 3000.0;
/// Asking the clock: until it is known, in a small room, in a big one (ms)
constexpr double kPingUnknown = 400.0;
constexpr double kPing = 2000.0;
constexpr double kPingByServer = 5000.0;
/// Counted down in the lobby before a start (ms)
constexpr double kLaunch = 5000.0;
/// From the start's word to the first red light (ms): time to get to the grid; a rolling start has its own
/// lead-in
constexpr double kGrid = 30'000.0;
constexpr double kRolling = 6000.0;
constexpr double kAnyLap = 1e7;
/// What a lap takes about (s), for a race over a time
constexpr double kUsualLap = 100.0;
/// Asked again, and answered no more often (ms)
constexpr double kAskAgain = 3000.0;
constexpr double kAnswerAgain = 2000.0;
/// A guest whose way to the server is broken sends its car by its link for so long at least (ms)
constexpr double kFallback = 1000.0;
/// So long after the last of the computer's cars the host's goes out alone again (ms)
constexpr double kTogether = 100.0;
/// Of what is kept for those who watch later
constexpr std::size_t kMostLate = 6000;
// How often a second a car's state goes out by a server, and if it doesn't move or has finished
constexpr double kServerPace = 20.0;
constexpr double kIdlePace = 2.0;
constexpr double kStillFor = 2000.0;
constexpr int kMostSeats = 24;
constexpr int kUsualSeats = 20;
constexpr std::string_view kHostsCar = "host";
constexpr std::string_view kServersCar = "server";

/// As the browser writes a random number in base 36, without its "0."
std::string letters(double chance, int count) {
    static constexpr std::string_view kDigits = "0123456789abcdefghijklmnopqrstuvwxyz";
    std::string out;
    for (int i = 0; i < count; i++) {
        chance *= 36.0;
        const double digit = std::floor(chance);
        out += kDigits[static_cast<std::size_t>(digit)];
        chance -= digit;
    }
    return out;
}

RoomSettings firstSettings() {
    RoomSettings out;
    out.collisions = Collisions::GhostFirstLap;
    out.start = StartKind::Standing;
    out.manualStart = false;
    out.grid = GridOrder::Qualifying;
    out.rules = RoomRules();
    out.rules->racingLine = LineRule::Player;
    out.qualifyingMinutes = 0;
    return out;
}

RoomSettings clean(const RoomSettings& settings) {
    return readSettings(writeSettings(settings), RoomKind::Private);
}

bool isLap(double lap) {
    return std::isfinite(lap) && lap >= kLeastQualifyingLap && lap <= kAnyLap;
}

/// Between guests only these are passed on: all else is the host's to say, or for it alone
template <class T>
constexpr bool kPassedOn = std::is_same_v<T, Hello> || std::is_same_v<T, Ready> || std::is_same_v<T, Ping> ||
                           std::is_same_v<T, Pong>;
/// What somebody who watches later gets later too
template <class T>
constexpr bool kComesLate =
    std::is_same_v<T, Lobby> || std::is_same_v<T, RaceStart> || std::is_same_v<T, Abort> ||
    std::is_same_v<T, Result> || std::is_same_v<T, Called>;
template <class T> constexpr bool kOfClocks = std::is_same_v<T, Ping> || std::is_same_v<T, Pong>;

CarRule ruleOf(const RoomSettings& s) {
    return {s.carClass, s.vehicle};
}

} // namespace

// ---- What a host's next room begins with ----

std::optional<Room::Kept> Room::readKept(std::string_view json) {
    const std::optional<Value> all = js::parseJson(fromUtf8(json));
    const Value* const given = all ? objectAt(*all, "settings") : nullptr;
    if (given == nullptr || !all->isRecord() || !given->isRecord())
        return std::nullopt;
    const RoomSettings read = settingsFrom(*given);
    Kept out{firstSettings(), trueAt(*all, "startPicked")};
    RoomSettings& s = out.settings;
    // What a room can't do without comes out as something usual if it was wrong: then this room's own usual
    // is better
    if (numberAt(*given, "laps", -1e300, 1e300))
        s.laps = read.laps;
    const auto stands = [&](std::string_view key, std::string_view word) {
        const std::u16string* const text = textAt(*given, key);
        return text != nullptr && js::sameText(*text, word);
    };
    if (stands("collisions", kCollisionWords[static_cast<std::size_t>(read.collisions)]))
        s.collisions = read.collisions;
    if (stands("carClass", read.carClass))
        s.carClass = read.carClass;
    s.raceMinutes = read.raceMinutes;
    const auto keep = [](auto& to, const auto& from) {
        if (from)
            to = from;
    };
    keep(s.start, read.start);
    keep(s.manualStart, read.manualStart);
    keep(s.grid, read.grid);
    keep(s.rules, read.rules);
    if (given->at("qualifyingMinutes") != nullptr)
        keep(s.qualifyingMinutes, read.qualifyingMinutes);
    keep(s.computerDrivers, read.computerDrivers);
    keep(s.computerSkill, read.computerSkill);
    keep(s.watchDelay, read.watchDelay);
    return out;
}

std::string Room::writeKept(const RoomSettings& settings, bool startChosen) {
    RoomSettings kept = settings;
    // Those are where the host is, not what they like
    kept.track.clear();
    kept.trackMod.reset();
    kept.vehicle.reset();
    kept.weather.reset();
    kept.timeOfDay.reset();
    kept.timePace.reset();
    return R"({"v":1,"settings":)" + writeSettings(kept) + R"(,"startPicked":)" +
           (startChosen ? "true}" : "false}");
}

std::string Room::newPeer(const std::function<double()>& chance) {
    return "peer_" + letters(chance(), 7);
}

Room::Room(Wire& wire, RoomConnection& connection, std::string peer, int physics,
           std::function<double()> chance)
    : wire_(wire), connection_(connection), peer_(std::move(peer)), physics_(physics),
      chance_(std::move(chance)), settings_(firstSettings()) {}

// ---- Who drives here ----

void Room::setDriver(const Driver& driver, const std::optional<std::string>& vehicle,
                     const std::optional<std::string>& track, const std::optional<ModReference>& mod) {
    Driver known = driver;
    known.code = driverCode(driver.code, driver.name, peer_);
    const bool otherCar = vehicle != vehicle_;
    const bool changed = known != driver_ || otherCar || track != track_;
    driver_ = std::move(known);
    vehicle_ = vehicle;
    track_ = track;
    mod_ = mod;
    if (!changed)
        return;
    if (otherCar && vehicle)
        tellServer("vehicle", [&](js::Writer& w) { w.text("vehicle", fromUtf8(*vehicle)); });
    if (hosting_) {
        if (track) {
            if (qualifying_ && *track != settings_.track)
                endQualifying();
            settings_.track = *track;
            settings_.trackMod = mod;
        }
        tellLobby();
    } else if (!host_.empty()) {
        send(hello());
    }
}

Hello Room::hello() const {
    Hello out;
    out.name = driver_.name;
    out.code = driver_.code;
    out.colour = driver_.colour;
    out.vehicle = vehicle_;
    out.track = track_;
    out.protocol = kProtocol;
    out.physics = physics_;
    out.knowsComputerDrivers = true;
    out.mostComputerDrivers = kMostRoomDrivers;
    out.knowsTimedRaces = true;
    out.watches = watches_;
    return out;
}

// ---- In and out ----

std::string Room::host(std::string_view code, std::string_view password) {
    const std::string opened = connection_.host(code, password);
    becomeHost();
    return opened;
}

void Room::join(std::string_view code, std::string_view password) {
    connection_.join(code, password, watches_);
    becomeGuest();
}

void Room::offerByHand() {
    connection_.offerByHand();
    becomeHost();
}

void Room::answerByHand(std::string_view offer) {
    connection_.answerByHand(offer);
    becomeGuest();
}

void Room::leave() {
    connection_.leave();
    becomeGuest();
}

void Room::forgetRace() {
    race_.reset();
    qualifying_.reset();
    laps_.clear();
    lapSaid_.reset();
    done_.clear();
    launchAt_.reset();
    racing_.clear();
}

void Room::forgetServer() {
    stillSince_.reset();
    cars_.forgetWaiting();
}

void Room::becomeHost() {
    forgetServer();
    // One more player by hand: the room goes on
    const std::optional<RaceStart> race = hosting_ ? std::nullopt : race_;
    const std::optional<RoomSession> session = hosting_ ? std::nullopt : qualifying_;
    launchAt_.reset();
    if (!hosting_) {
        forgetRace();
        startChosen_ = false;
        links_.clear();
        if (kept_) {
            const RoomSettings before = settings_;
            settings_ = kept_->settings;
            settings_.track = before.track;
            settings_.trackMod = before.trackMod;
            settings_.vehicle = before.vehicle;
            settings_.weather = before.weather;
            settings_.timeOfDay = before.timeOfDay;
            settings_.timePace = before.timePace;
            settings_ = clean(settings_);
            if (settings_.rules && !settings_.rules->racingLine)
                settings_.rules->racingLine = LineRule::Player;
            // Never locked out of the own room
            if (!ruleOf(settings_).allows(vehicle_, true))
                settings_.carClass = "any";
            startChosen_ = kept_->startChosen;
        }
    }
    hosting_ = true;
    host_ = peer_;
    clock_ = 0.0;
    bestTrip_ = 0.0;
    if (track_) {
        settings_.track = *track_;
        settings_.trackMod = mod_;
    }
    tellLobby();
    if (session)
        news_.emplace_back(said::QualifyingEnded{session->id});
    if (race)
        news_.emplace_back(said::RaceEnded{race->id});
}

void Room::becomeGuest() {
    forgetServer();
    const std::optional<RaceStart> race = std::move(race_);
    const std::optional<RoomSession> session = std::move(qualifying_);
    forgetRace();
    links_.clear();
    hosting_ = false;
    host_.clear();
    hostHeardAt_ = 0.0;
    members_.clear();
    lapsed_.clear();
    heardAt_.clear();
    answered_.clear();
    asked_.reset();
    knowTimed_.clear();
    mostComputers_.clear();
    computerSends_.clear();
    clock_ = 0.0;
    bestTrip_ = std::numeric_limits<double>::infinity();
    lobby_.reset();
    news_.emplace_back(said::LobbyChanged{});
    if (session)
        news_.emplace_back(said::QualifyingEnded{session->id});
    if (race)
        news_.emplace_back(said::RaceEnded{race->id});
}

// ---- What comes in ----

void Room::hear(double now) {
    now_ = now;
    timers();
    for (const ConnectionNews& one : connection_.step(now))
        std::visit([this](const auto& e) { take(e); }, one);
}

void Room::timers() {
    if (launchAt_ && now_ >= *launchAt_) {
        launchAt_.reset();
        if (hosting_)
            launch();
    }
    std::vector<std::string> over;
    for (const auto& [id, link] : links_)
        if (link.refused && now_ >= link.closeAt)
            over.push_back(id);
    for (const std::string& id : over)
        connection_.drop(id);
}

void Room::take(const news::StatusChanged&) {
    news_.emplace_back(said::StatusChanged{});
}

void Room::take(const news::Linked& e) {
    links_[e.link].messages = true;
    // The host answers with its lobby
    send(hello());
    tellLobby();
}

void Room::take(const news::Unlinked& e) {
    const auto found = links_.find(e.link);
    if (found == links_.end())
        return;
    const std::string was = found->second.peer;
    links_.erase(found);
    // Remembered: the same driver back finds everything as it was
    if (hosting_ && !was.empty())
        lapse(was);
}

void Room::take(const news::Message& e) {
    if (e.link.empty()) {
        // By way of the server only the clocks are asked: the rest stays between host and guest
        if (const std::optional<Envelope> envelope = readEnvelope(e.text);
            envelope && (std::holds_alternative<Ping>(envelope->message) ||
                         std::holds_alternative<Pong>(envelope->message)))
            take(*envelope, nullptr, {});
        return;
    }
    Link& link = links_[e.link];
    if (hosting_ && link.refused)
        return;
    const std::optional<Envelope> envelope = readEnvelope(e.text);
    if (!envelope || (hosting_ && (!binds(link, envelope->from) || !withinRate(link, false))))
        return;
    take(*envelope, &link, e.link);
}

void Room::take(const news::States& e) {
    // A guest sends its own car, one at a time
    if (hosting_ && isBundle(e.bytes))
        return;
    for (const std::span<const std::uint8_t> bytes : packetsIn(e.bytes)) {
        DecodedPacket got = decodePacket(bytes, infos_);
        CarPacket& packet = got.packet;
        if (got.result != DecodedPacket::Result::Good || packet.peer == peer_ || !isListedComputer(packet))
            continue;
        Link* from = nullptr;
        if (hosting_) {
            from = &links_[e.link];
            if (from->refused || !binds(*from, packet.peer) || !withinRate(*from, true))
                continue;
        }
        if (!letsIn(packet)) {
            cars_.forget(packet.peer);
            continue;
        }
        if (got.brought)
            infos_.keep(packet.peer, *got.brought);
        heardCar(packet, now_);
        cars_.take(packet, now_);
        if (from != nullptr) {
            from->statesAt = now_;
            relay_.put(e.link, packet, got.brought.has_value());
        }
    }
}

void Room::take(const news::ServerStates& e) {
    const bool passedOn = hosting_ && anyOnFallback();
    for (const std::span<const std::uint8_t> bytes : packetsIn(e.bytes)) {
        DecodedPacket got = decodePacket(bytes, infos_);
        CarPacket& packet = got.packet;
        if (got.result != DecodedPacket::Result::Good || packet.peer == peer_ || !isListedComputer(packet))
            continue;
        if (!letsIn(packet)) {
            cars_.forget(packet.peer);
            continue;
        }
        if (got.brought)
            infos_.keep(packet.peer, *got.brought);
        cars_.takeFromServer(packet, now_);
        if (passedOn)
            relay_.put(kServersCar, packet, got.brought.has_value());
    }
}

void Room::heardCar(const CarPacket& packet, double at) {
    heardOf(packet.peer, at);
    if (listener_)
        listener_(packet, hostTime(at));
    if (hosting_ && qualifying_ && packet.info.race && packet.info.race->race == qualifying_->id &&
        packet.info.race->best && recordLap(packet.peer, *packet.info.race->best)) {
        classifyLaps();
        tellLobby();
    }
}

void Room::take(const news::ServerSaid& e) {
    const std::string kind = cutTextAt(e.message, "t", 40).value_or("");
    if (kind == "error" && cutTextAt(e.message, "code", 40) == "car_class_mismatch") {
        const RoomSettings s = settingsFrom(e.message);
        news_.emplace_back(
            said::CarRefused{ruleOf(s), lobby_ ? std::optional(lobby_->settings.track) : std::nullopt});
    } else if (kind == "qualifying_update" && hosting_ && qualifying_ &&
               listAt(e.message, "times") != nullptr && textAt(e.message, "sessionId") != nullptr &&
               js::sameText(*textAt(e.message, "sessionId"), qualifying_->id)) {
        mergeLaps(listAt(e.message, "times"));
        classifyLaps();
        tellLobby();
    } else if (kind == "phase" && hosting_ && qualifying_ && cutTextAt(e.message, "phase", 40) == "racing") {
        // The time was up by the server's clock first
        mergeLaps(listAt(e.message, "qualifying"));
        startRace(std::nullopt, false);
    }
}

void Room::take(const news::ByServer&) {
    // Another way: other delays
    cars_.forgetRoundTrips();
    sendTimes_.reset();
    relayTimes_.reset();
    computerTimes_.reset();
}

void Room::take(const news::Welcomed& e) {
    if (e.settings && ruleOf(*e.settings).restricts())
        news_.emplace_back(said::CarRefused{ruleOf(*e.settings), e.settings->track});
    connection_.introduce(peer_, vehicle_);
    if (hosting_)
        connection_.tellServer(R"({"t":"settings","settings":)" + writeSettings(settings_) + "}");
}

void Room::take(const news::Kicked&) {
    becomeGuest();
    news_.emplace_back(said::Removed{});
}

void Room::take(const news::Token& e) {
    news_.emplace_back(said::Token{e.text});
}

bool Room::binds(Link& link, const std::string& peer) {
    if (!link.peer.empty())
        return link.peer == peer;
    // The computer's drivers are the host's alone
    if (!isPeerId(peer) || peer == peer_ || isComputerId(peer) || linkOf(peer) != nullptr)
        return false;
    link.peer = peer;
    return true;
}

bool Room::withinRate(Link& link, bool states) {
    if (now_ - link.secondFrom >= 1000.0) {
        link.secondFrom = now_;
        link.statesInSecond = 0;
        link.messagesInSecond = 0;
    }
    return states ? ++link.statesInSecond <= kMostStates : ++link.messagesInSecond <= kMostMessages;
}

Room::Link* Room::linkOf(std::string_view peer) {
    for (auto& [id, link] : links_)
        if (link.peer == peer)
            return &link;
    return nullptr;
}

/// A computer's driver only in a race this guest follows, and only one the host's lobby lists
bool Room::isListedComputer(const CarPacket& packet) const {
    if (!isComputerId(packet.peer))
        return true;
    return !hosting_ && race_ && lobby_ && holds(lobby_->computerDrivers, packet.peer, &RoomDriver::id);
}

CarRule Room::rule() const {
    if (race_)
        return {race_->carClass, race_->vehicle};
    if (hosting_)
        return ruleOf(settings_);
    return lobby_ ? ruleOf(lobby_->settings) : CarRule();
}

bool Room::letsIn(CarPacket& packet) const {
    const CarRule now = rule();
    if (!now.restricts())
        return true;
    std::optional<std::string> car = packet.info.vehicle;
    if (!car)
        if (const RoomPlayer* const known = member(packet.peer))
            car = known->vehicle;
    if (!car && lobby_) {
        for (const RoomPlayer& one : lobby_->players)
            if (!car && one.peer == packet.peer)
                car = one.vehicle;
        for (const RoomDriver& one : lobby_->computerDrivers)
            if (!car && one.id == packet.peer)
                car = one.vehicle;
    }
    if (!car) {
        // Everybody drives the same here: then that one it is
        packet.info.vehicle = now.vehicle;
        return now.vehicle.has_value();
    }
    return now.allows(car);
}

void Room::take(const Envelope& envelope, Link* via, const std::string& link) {
    const std::string& from = envelope.from;
    if (from == peer_ || isComputerId(from))
        return;
    const bool passedOn =
        std::visit([](const auto& m) { return kPassedOn<std::decay_t<decltype(m)>>; }, envelope.message);
    if (hosting_ && via != nullptr && passedOn) {
        const std::string text = writeEnvelope(envelope);
        for (const auto& [id, other] : links_)
            if (id != link && other.messages && !other.refused &&
                (!envelope.to || other.peer == *envelope.to))
                wire_.sendMessage(id, text);
    }
    if (!std::holds_alternative<Hello>(envelope.message))
        heardOf(from, now_);
    if (envelope.to && *envelope.to != peer_)
        return;

    const bool byHost = !hosting_ && from == host_;
    const bool ofRace = race_.has_value();
    const RoomPlayer* const known = member(from);
    const auto each = [&](const auto& m) {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Hello>) {
            if (hosting_)
                takeHello(m, from, via);
        } else if constexpr (std::is_same_v<T, Ready>) {
            if (hosting_)
                takeReady(m.ready, from);
        } else if constexpr (std::is_same_v<T, Ping>) {
            send(Pong{m.sent, now_ + clock_}, from);
        } else if constexpr (std::is_same_v<T, Pong>) {
            takePong(m, from);
        } else if constexpr (std::is_same_v<T, Refused>) {
            if (!hosting_)
                takeRefusal(m);
        } else if constexpr (std::is_same_v<T, Lobby>) {
            if (!hosting_ && via != nullptr)
                takeLobby(m, from, *via);
        } else if constexpr (std::is_same_v<T, RaceStart>) {
            if (byHost)
                takeStart(m);
        } else if constexpr (std::is_same_v<T, Abort>) {
            if (from == host_)
                takeAbort(m.race);
        } else if constexpr (std::is_same_v<T, Finished>) {
            if (hosting_)
                news_.emplace_back(said::CarFinished{from, m});
        } else if constexpr (std::is_same_v<T, Result>) {
            if (byHost)
                news_.emplace_back(said::ResultCame{m});
        } else if constexpr (std::is_same_v<T, Called>) {
            if (byHost)
                news_.emplace_back(said::CallCame{m});
        } else if constexpr (std::is_same_v<T, Touched>) {
            if (hosting_)
                news_.emplace_back(said::TouchReported{from, m});
        } else if constexpr (std::is_same_v<T, Directed>) {
            if (hosting_ && known != nullptr && known->director && ofRace && race_->id == m.race)
                news_.emplace_back(said::CallAsked{from, m});
        } else if constexpr (std::is_same_v<T, FlagAsked>) {
            if (hosting_ && known != nullptr && known->director && ofRace && race_->id == m.race)
                news_.emplace_back(said::FlagWanted{from, m});
        } else if constexpr (std::is_same_v<T, FlagBroken>) {
            if (hosting_ && known != nullptr && ofRace && race_->id == m.race)
                news_.emplace_back(said::FlagIgnored{from, m});
        } else if constexpr (std::is_same_v<T, Rejoin>) {
            if (!hosting_ || known == nullptr || !ofRace || race_->id != m.race)
                return;
            // (The answer is long: every call of the race so far)
            const auto last = answered_.find(from);
            if (last != answered_.end() && now_ - last->second < kAnswerAgain)
                return;
            answered_[from] = now_;
            news_.emplace_back(said::BackAgain{from, m.race});
        } else if constexpr (std::is_same_v<T, Resume>) {
            if (!byHost || !asked_ || asked_->race != m.race || !ofRace || race_->id != m.race)
                return;
            asked_.reset();
            news_.emplace_back(said::RecordCame{m});
        } else if constexpr (std::is_same_v<T, QualifyingLap>) {
            if (hosting_ && qualifying_ && m.session == qualifying_->id && recordLap(from, m.lap)) {
                classifyLaps();
                tellLobby();
            }
        }
    };
    std::visit(each, envelope.message);
}

// ---- The host and its guests ----

RoomPlayer* Room::member(std::string_view peer) {
    const auto found = std::ranges::find(members_, peer, &RoomPlayer::peer);
    return found != members_.end() ? &*found : nullptr;
}

const RoomPlayer* Room::member(std::string_view peer) const {
    const auto found = std::ranges::find(members_, peer, &RoomPlayer::peer);
    return found != members_.end() ? &*found : nullptr;
}

void Room::takeHello(const Hello& hello, const std::string& from, Link* via) {
    if (hello.protocol != kProtocol || hello.physics != physics_) {
        refuseVersion(from, via);
        return;
    }
    mostComputers_[from] = mostComputersOf(hello);
    if (computersHere() > mostComputers_[from]) {
        refuseVersion(from, via);
        return;
    }
    if (hello.knowsTimedRaces)
        knowTimed_.insert(from);
    else
        knowTimed_.erase(from);
    if (!hello.knowsTimedRaces && settings_.raceMinutes) {
        refuseVersion(from, via);
        return;
    }
    // The car of somebody who only watches is nobody's business
    const bool allowed = hello.watches || ruleOf(settings_).allows(hello.vehicle, true);
    RoomPlayer* known = member(from);
    const auto lapsed = std::ranges::find(lapsed_, from, &RoomPlayer::peer);
    const RoomPlayer was = known != nullptr ? *known : lapsed != lapsed_.end() ? *lapsed : RoomPlayer();
    if (lapsed != lapsed_.end())
        lapsed_.erase(lapsed);
    if (known == nullptr)
        known = &members_.emplace_back();
    *known = RoomPlayer();
    known->peer = from;
    known->name = hello.name;
    known->code = hello.code;
    known->colour = hello.colour;
    known->vehicle = hello.vehicle;
    known->track = hello.track;
    known->ready = allowed && !hello.watches && was.ready;
    known->spectator = hello.watches;
    known->director = was.director;
    heardAt_[from] = now_;
    if (!allowed) {
        cars_.forget(from);
        refuseCar(from);
    }
    tellLobby();
}

void Room::takeReady(bool ready, const std::string& from) {
    RoomPlayer* const known = member(from);
    if (known == nullptr)
        return;
    const bool allowed = ruleOf(settings_).allows(known->vehicle, true);
    known->ready = ready && !known->spectator && allowed;
    if (ready && !known->spectator && !allowed)
        refuseCar(from);
    tellLobby();
}

void Room::refuseCar(const std::string& peer) {
    send(Refused{Refused::Why::CarClass, settings_.carClass, settings_.vehicle}, peer);
}

void Room::refuse(Link& link, Refused::Why why) {
    if (link.refused)
        return;
    link.refused = true;
    link.closeAt = now_ + kRefusedCloses;
    const std::string text = writeEnvelope({Refused{why, {}, {}}, peer_, link.peer});
    for (const auto& [id, one] : links_)
        if (&one == &link && one.messages)
            wire_.sendMessage(id, text);
}

void Room::refuseVersion(const std::string& peer, Link* via) {
    dropMember(peer);
    if (via != nullptr)
        refuse(*via, Refused::Why::Version);
}

bool Room::removePlayer(std::string_view who) {
    const std::string peer(who);
    if (!hosting_ || member(peer) == nullptr)
        return false;
    if (Link* const link = linkOf(peer))
        refuse(*link, Refused::Why::Kicked);
    cars_.forget(peer);
    relay_.drop(peer);
    dropMember(peer);
    // It lets them in no more while the room is open
    tellServer("kick", [&](js::Writer& w) { w.text("peerId", fromUtf8(peer)); });
    return true;
}

void Room::dropMember(const std::string& peer) {
    std::erase_if(lapsed_, [&](const RoomPlayer& one) { return one.peer == peer; });
    heardAt_.erase(peer);
    if (std::erase_if(members_, [&](const RoomPlayer& one) { return one.peer == peer; }) > 0)
        tellLobby();
}

void Room::lapse(const std::string& peer) {
    const RoomPlayer* const known = member(peer);
    const std::optional<RoomPlayer> kept = known != nullptr ? std::optional(*known) : std::nullopt;
    dropMember(peer);
    if (kept)
        lapsed_.push_back(*kept);
}

void Room::heardOf(const std::string& peer, double at) {
    if (!hosting_)
        return;
    if (member(peer) != nullptr) {
        heardAt_[peer] = at;
        return;
    }
    const auto lapsed = std::ranges::find(lapsed_, peer, &RoomPlayer::peer);
    if (lapsed == lapsed_.end())
        return;
    members_.push_back(*lapsed);
    lapsed_.erase(lapsed);
    heardAt_[peer] = at;
    tellLobby();
}

void Room::setEntries(std::function<Entry(const std::string& name)> entries) {
    entries_ = std::move(entries);
    if (hosting_)
        tellLobby();
}

std::optional<std::string> Room::numberHolder(std::string_view peer, std::string_view number) const {
    if (lobby_)
        for (const RoomPlayer& one : lobby_->players)
            if (one.peer != peer && !one.spectator && one.number == number)
                return one.name;
    return std::nullopt;
}

bool Room::setDirector(std::string_view peer, bool on) {
    RoomPlayer* const known = hosting_ ? member(peer) : nullptr;
    if (known == nullptr || known->director == on)
        return false;
    known->director = on;
    tellLobby();
    return true;
}

bool Room::isDirector() const {
    if (hosting_)
        return true;
    return lobby_ && std::ranges::any_of(lobby_->players, [&](const RoomPlayer& one) {
               return one.peer == peer_ && one.director;
           });
}

std::vector<RoomPlayer> Room::players() const {
    RoomPlayer me;
    me.peer = peer_;
    me.name = driver_.name;
    me.code = driverCode(driver_.code, driver_.name, peer_);
    me.colour = driver_.colour;
    me.vehicle = vehicle_;
    me.track = track_;
    me.ready = true;
    me.host = true;
    me.spectator = hostWatches_;
    me.director = true;
    std::vector<RoomPlayer> out{me};
    out.insert(out.end(), members_.begin(), members_.end());
    std::vector<CodeEntry> given;
    for (const RoomPlayer& one : out)
        given.push_back({one.peer, one.code, one.name});
    const auto codes = ownCodes(given);
    for (std::size_t i = 0; i < out.size() && i < codes.size(); i++)
        out[i].code = codes[i].second;
    if (entries_)
        for (RoomPlayer& one : out) {
            Entry entry = entries_(one.name);
            one.number = std::move(entry.number);
            one.team = std::move(entry.team);
        }
    return out;
}

std::vector<std::string> Room::racers() const {
    std::vector<std::string> out;
    for (const RoomPlayer& one : players())
        if (!one.spectator && ruleOf(settings_).allows(one.vehicle, true))
            out.push_back(one.peer);
    return out;
}

int Room::seats() const {
    return std::clamp(seats_ ? seats_(settings_.track) : kUsualSeats, 1, kMostSeats);
}

int Room::computersWanted() const {
    // The players come first
    const int free = seats() - 1 - static_cast<int>(members_.size());
    return std::max(0, std::min({settings_.computerDrivers.value_or(0), kMostRoomDrivers, free}));
}

int Room::computersHere() const {
    return std::max(computersWanted(), race_ ? static_cast<int>(racing_.size()) : 0);
}

std::vector<RoomDriver> Room::computers() const {
    if (race_ && !racing_.empty())
        return racing_;
    return computerRoster(computersWanted(), players(), settings_.vehicle ? settings_.vehicle : vehicle_,
                          livery_);
}

void Room::setComputerOut(std::string_view id) {
    const auto found = std::ranges::find(racing_, id, &RoomDriver::id);
    if (!hosting_ || found == racing_.end() || found->out)
        return;
    found->out = true;
    tellLobby();
}

void Room::setComputerLaps(std::string_view session, const std::map<std::string, double>& laps) {
    if (!hosting_ || !qualifying_ || qualifying_->id != session)
        return;
    const std::vector<RoomDriver> all = computers();
    bool any = false;
    for (const auto& [id, lap] : laps) {
        if (!holds(all, id, &RoomDriver::id) || !isLap(lap))
            continue;
        laps_[id] = js::round(lap);
        any = true;
    }
    if (!any)
        return;
    classifyLaps();
    tellLobby();
}

void Room::tellLobby() {
    if (!hosting_)
        return;
    lastLobby_ = now_;
    Lobby lobby;
    lobby.host = peer_;
    lobby.settings = settings_;
    lobby.players = players();
    lobby.computerDrivers = computers();
    lobby.race = race_;
    lobby.weather = weather_;
    lobby.protocol = kProtocol;
    lobby.physics = physics_;
    lobby.kind = RoomKind::Private;
    lobby.session = qualifying_;
    if (flag_ && race_ && flag_->race == race_->id)
        lobby.flag = flag_;
    if (launchAt_)
        lobby.startingIn = js::max(0.0, js::round(*launchAt_ - now_));
    lobby_ = lobby;
    news_.emplace_back(said::LobbyChanged{});
    send(lobby);
}

void Room::settle(const RoomSettings& settings, bool startChosen) {
    if (!hosting_)
        return;
    if (qualifying_ && settings.track != settings_.track)
        endQualifying();
    const std::string classBefore = settings_.carClass;
    settings_ = clean(settings);
    if (startChosen)
        startChosen_ = true;
    else if (!startChosen_ && settings_.carClass != classBefore && settings_.carClass != "any")
        settings_.start = startOfClass(settings_.carClass);
    // One that doesn't know a race over a time would drive another, and one that doesn't know so many of the
    // computer's drivers another with others. (Who goes leaves a place for one more of those: too late to
    // ask)
    const int computers = computersHere();
    const std::vector<RoomPlayer> all = members_;
    for (const RoomPlayer& one : all) {
        const auto most = mostComputers_.find(one.peer);
        if ((settings_.raceMinutes && !knowTimed_.contains(one.peer)) ||
            (most == mostComputers_.end() ? 0 : most->second) < computers)
            refuseVersion(one.peer, linkOf(one.peer));
    }
    const CarRule now = ruleOf(settings_);
    for (RoomPlayer& one : members_)
        if (!now.allows(one.vehicle, true)) {
            one.ready = false;
            cars_.forget(one.peer);
            refuseCar(one.peer);
        }
    connection_.tellServer(R"({"t":"settings","settings":)" + writeSettings(settings_) + "}");
    tellLobby();
}

void Room::setReady(bool ready) {
    ready_ = ready;
    if (hosting_)
        tellLobby();
    else
        send(Ready{ready});
}

void Room::setWatching(bool on) {
    if (watching() == on)
        return;
    if (hosting_) {
        hostWatches_ = on;
        tellLobby();
        return;
    }
    watches_ = on;
    if (on)
        ready_ = false;
    if (!host_.empty())
        send(hello());
}

// ---- What a guest hears of its host ----

void Room::failVersion() {
    connection_.fail(ConnectionStatus::Words::OtherVersion);
    becomeGuest();
}

void Room::takeRefusal(const Refused& refusal) {
    switch (refusal.why) {
    case Refused::Why::Version:
        failVersion();
        break;
    case Refused::Why::Kicked:
        connection_.fail(ConnectionStatus::Words::Kicked);
        becomeGuest();
        news_.emplace_back(said::Removed{});
        break;
    case Refused::Why::CarClass: {
        const CarRule known = lobby_ ? ruleOf(lobby_->settings) : CarRule();
        news_.emplace_back(said::CarRefused{
            {refusal.carClass.value_or(known.carClass), refusal.vehicle ? refusal.vehicle : known.vehicle},
            lobby_ ? std::optional(lobby_->settings.track) : std::nullopt});
        break;
    }
    }
}

void Room::takeLobby(const Lobby& lobby, const std::string& from, Link& via) {
    if (from != lobby.host)
        return;
    if (!host_.empty() && from != host_ && now_ - hostHeardAt_ < kSilent)
        return;
    if (lobby.protocol != kProtocol || (lobby.physics && lobby.physics != physics_)) {
        failVersion();
        return;
    }
    hostHeardAt_ = now_;
    via.peer = from;
    std::optional<RaceStart> dropped;
    if (host_ != lobby.host) {
        host_ = lobby.host;
        // Another computer, another clock: a race by the last one's is over
        clock_ = 0.0;
        bestTrip_ = std::numeric_limits<double>::infinity();
        dropped = std::exchange(race_, std::nullopt);
        done_.clear();
        send(hello());
        if (ready_)
            send(Ready{true});
    }
    lobby_ = lobby;
    news_.emplace_back(said::LobbyChanged{});
    // Not ready for a circuit that isn't here
    if (ready_ && hasTrack_ && !hasTrack_(lobby.settings))
        setReady(false);
    if (dropped)
        news_.emplace_back(said::RaceEnded{dropped->id});
    follow(true);
}

void Room::takeStart(const RaceStart& start) {
    if ((race_ && race_->id == start.id) || done_ == start.id)
        return;
    if (qualifying_) {
        news_.emplace_back(said::QualifyingEnded{qualifying_->id});
        qualifying_.reset();
        lapSaid_.reset();
    }
    race_ = start;
    news_.emplace_back(said::RaceStarted{start});
}

void Room::takeAbort(const std::string& race) {
    done_ = race;
    if (!race_ || race_->id != race)
        return;
    race_.reset();
    news_.emplace_back(said::RaceEnded{race});
}

/// The lobby says what is on, too: to those who came later or missed the start. Only one that has just come
/// ends a race, and none begins before the host's clock is known, or its lights would come at another time
void Room::follow(bool lobbyCame) {
    if (hosting_ || !lobby_)
        return;
    if (lobby_->session && lobby_->session->phase == RoomPhase::Qualifying) {
        const bool fresh = !qualifying_ || qualifying_->id != lobby_->session->id;
        qualifying_ = lobby_->session;
        if (fresh) {
            lapSaid_.reset();
            news_.emplace_back(said::QualifyingStarted{*qualifying_});
        }
    } else if (qualifying_ && lobbyCame) {
        news_.emplace_back(said::QualifyingEnded{qualifying_->id});
        qualifying_.reset();
        lapSaid_.reset();
    }
    if (race_) {
        if (!lobbyCame || (lobby_->race && lobby_->race->id == race_->id))
            return;
        done_ = race_->id;
        race_.reset();
        news_.emplace_back(said::RaceEnded{done_});
    }
    if (lobby_->race && lobby_->race->id != done_ && knowsClock()) {
        race_ = lobby_->race;
        news_.emplace_back(said::RaceStarted{*race_});
    }
}

void Room::takePong(const Pong& pong, const std::string& from) {
    const double trip = js::max(0.0, now_ - pong.sent);
    const auto [known, first] = trips_.try_emplace(from, trip);
    if (!first)
        known->second += (trip - known->second) * 0.25;
    cars_.measured(from, trip, now_);
    if (hosting_ || from != host_)
        return;
    // The quickest answer says best what its clock shows; that is slowly forgotten, should the way have
    // become longer
    bestTrip_ = bestTrip_ * 1.02 + 0.5;
    if (trip <= bestTrip_) {
        bestTrip_ = trip;
        clock_ = pong.now + trip / 2.0 - now_;
    }
    follow(false);
}

// ---- Qualifying and the race ----

void Room::start() {
    if (!hosting_ || launchAt_)
        return;
    // Alone there is nobody to be told first
    if (members_.empty()) {
        launch();
        return;
    }
    launchAt_ = now_ + kLaunch;
    tellLobby();
}

bool Room::callOff() {
    if (!launchAt_)
        return false;
    launchAt_.reset();
    tellLobby();
    return true;
}

void Room::launch() {
    if (!qualifying_ && settings_.qualifyingMinutes.value_or(0) > 0)
        startQualifying();
    else
        startRace();
}

void Room::startQualifying() {
    const int minutes = settings_.qualifyingMinutes.value_or(0);
    if (!hosting_ || minutes <= 0)
        return;
    RoomSession session;
    session.phase = RoomPhase::Qualifying;
    session.id = letters(chance_(), 8);
    session.minutes = minutes;
    session.endsAt = hostTime(now_) + minutes * 60'000.0;
    race_.reset();
    laps_.clear();
    lapSaid_.reset();
    const std::vector<std::string> all = racers();
    std::vector<std::string> field = all;
    for (const RoomDriver& one : computers())
        field.push_back(one.id);
    session.times = classified(field, laps_);
    qualifying_ = session;
    tellServer("start_session", [&](js::Writer& w) {
        w.text("sessionId", fromUtf8(session.id));
        w.list("peers");
        for (const std::string& one : all)
            w.item(fromUtf8(one));
        w.endList();
    });
    tellLobby();
    news_.emplace_back(said::QualifyingStarted{session});
}

void Room::endQualifying() {
    const std::string id = qualifying_->id;
    qualifying_.reset();
    laps_.clear();
    lapSaid_.reset();
    tellServer("abort", {});
    tellLobby();
    news_.emplace_back(said::QualifyingEnded{id});
}

bool Room::recordLap(const std::string& peer, double lap) {
    if (!qualifying_ || !isLap(lap))
        return false;
    // By a car and on a circuit that count
    const RoomPlayer* const known = member(peer);
    const bool here = peer == peer_ ? !track_ || track_ == settings_.track
                                    : known != nullptr && known->track == settings_.track;
    if (!here || !ruleOf(settings_).allows(peer == peer_ ? vehicle_ : known->vehicle, true))
        return false;
    const double whole = js::round(lap);
    const auto last = laps_.find(peer);
    if (last != laps_.end() && last->second && whole >= *last->second)
        return false;
    laps_[peer] = whole;
    return true;
}

void Room::classifyLaps() {
    std::vector<std::string> all;
    for (const RoomPlayer& one : players())
        all.push_back(one.peer);
    for (const RoomDriver& one : computers())
        all.push_back(one.id);
    qualifying_->times = classified(all, laps_);
}

void Room::mergeLaps(const Value* times) {
    if (times == nullptr)
        return;
    for (const Value& one : times->items) {
        const std::optional<std::string> peer = cutTextAt(one, "peer", 64);
        const std::optional<double> lap = numberAt(one, "ms", -1e300, 1e300);
        if (peer && lap)
            recordLap(*peer, *lap);
    }
}

void Room::reportLap(double lap) {
    if (!qualifying_ || !isLap(lap))
        return;
    const std::optional<std::string> wanted = hosting_ ? std::optional(settings_.track)
                                              : lobby_ ? std::optional(lobby_->settings.track)
                                                       : std::nullopt;
    if (wanted && track_ && track_ != wanted)
        return;
    const double whole = js::round(lap);
    if (lapSaid_ && whole >= *lapSaid_)
        return;
    lapSaid_ = whole;
    tellServer("progress", [&](js::Writer& w) {
        w.inside("race");
        w.text("id", fromUtf8(qualifying_->id));
        w.number("dist", 0.0);
        w.null("fin");
        w.number("best", whole);
        w.close();
    });
    if (!hosting_) {
        sendToHost(QualifyingLap{qualifying_->id, whole});
    } else if (recordLap(peer_, whole)) {
        classifyLaps();
        tellLobby();
    }
}

void Room::startRace() {
    startRace(std::nullopt, true);
}

void Room::startRace(const std::optional<std::vector<std::string>>& wanted, bool tellTheServer) {
    if (!hosting_)
        return;
    launchAt_.reset();
    const std::vector<std::string> all = racers();
    racing_.clear();
    std::vector<RoomDriver> drivers = computers();
    std::vector<std::string> field = all;
    for (const RoomDriver& one : drivers)
        field.push_back(one.id);
    const std::optional<RoomSession> session = qualifying_;
    std::optional<BestLaps> laps;
    std::optional<std::vector<QualifyingTime>> times;
    if (session) {
        times = classified(field, laps_);
        laps.emplace();
        for (const QualifyingTime& one : *times)
            (*laps)[one.peer] = one.lap;
    }
    std::vector<std::string> grid = wanted ? *wanted
                                           : raceGrid(field, settings_.grid.value_or(GridOrder::Qualifying),
                                                      laps, session.has_value(), chance_);
    // Where the grid hasn't a place for everybody the computer's drivers go first
    const auto seats = static_cast<std::size_t>(this->seats());
    while (grid.size() > seats && !drivers.empty()) {
        std::erase(grid, drivers.back().id);
        drivers.pop_back();
    }
    if (grid.size() > seats)
        grid.resize(seats);
    std::erase_if(drivers, [&](const RoomDriver& one) { return !holds(grid, one.id); });
    qualifying_.reset();
    laps_.clear();
    lapSaid_.reset();
    if (tellTheServer)
        tellServer("start_race", [&](js::Writer& w) {
            w.list("peers");
            for (const std::string& one : all)
                w.item(fromUtf8(one));
            w.endList();
        });
    const bool rolling = settings_.start == StartKind::Rolling;
    RaceStart start;
    start.id = letters(chance_(), 8);
    start.lightsAt = hostTime(now_) + (rolling ? kRolling : kGrid);
    start.hold = rolling ? 0.0 : 200.0 + chance_() * 2800.0;
    start.laps =
        settings_.raceMinutes
            ? static_cast<int>(js::max(
                  1.0, js::min(kMostLaps, std::floor(*settings_.raceMinutes * 60.0 / kUsualLap) + 1.0)))
            : settings_.laps;
    start.raceMinutes = settings_.raceMinutes;
    start.collisions = settings_.collisions;
    start.carClass = settings_.carClass;
    start.track = settings_.track;
    start.grid = std::move(grid);
    start.vehicle = settings_.vehicle;
    start.weather = settings_.weather;
    start.timeOfDay = settings_.timeOfDay;
    start.timePace = settings_.timePace;
    start.start = settings_.start;
    start.manualStart = rolling ? std::optional(false) : settings_.manualStart;
    start.gridOrder = settings_.grid;
    start.rules = settings_.rules;
    start.qualifying = std::move(times);
    race_ = start;
    racing_ = std::move(drivers);
    flag_.reset();
    send(start);
    tellLobby();
    if (session)
        news_.emplace_back(said::QualifyingEnded{session->id});
    news_.emplace_back(said::RaceStarted{start});
}

void Room::end() {
    if (!hosting_ || callOff())
        return;
    if (qualifying_) {
        endQualifying();
        return;
    }
    if (!race_)
        return;
    const std::string id = race_->id;
    race_.reset();
    racing_.clear();
    tellServer("abort", {});
    send(Abort{id});
    tellLobby();
    news_.emplace_back(said::RaceEnded{id});
}

void Room::restart(const std::optional<std::vector<std::string>>& wanted) {
    if (!hosting_ || !race_)
        return;
    end();
    std::optional<std::vector<std::string>> grid;
    if (wanted) {
        std::vector<std::string> here = racers();
        for (const RoomDriver& one : computers())
            here.push_back(one.id);
        grid.emplace();
        for (const std::string& one : *wanted)
            if (holds(here, one))
                grid->push_back(one);
        // Whoever came since starts at the back
        for (const std::string& one : here)
            if (!holds(*grid, one))
                grid->push_back(one);
    }
    startRace(grid, true);
}

void Room::leaveRace() {
    if (hosting_) {
        end();
        return;
    }
    // Neither the lobby nor a repeated start puts this driver back in it
    if (race_)
        done_ = race_->id;
    race_.reset();
    asked_.reset();
}

void Room::setFlag(std::optional<RaceFlagShown> flag) {
    if (!hosting_)
        return;
    flag_ = std::move(flag);
    tellLobby();
}

void Room::sendResult(const Result& result) {
    if (hosting_)
        send(result);
}

void Room::sendCall(const Called& call, const std::optional<std::string>& to) {
    if (hosting_)
        send(call, to);
}

void Room::sendRecord(const std::string& to, const std::string& race,
                      const std::optional<RejoinRecord>& car) {
    if (hosting_)
        send(Resume{race, car}, to);
}

void Room::reportFinish(const Finished& finish) {
    if (hosting_)
        news_.emplace_back(said::CarFinished{peer_, finish});
    else
        sendToHost(finish);
}

void Room::reportTouch(const Touched& touch) {
    if (hosting_)
        news_.emplace_back(said::TouchReported{peer_, touch});
    else
        sendToHost(touch);
}

void Room::askForRecord(const std::string& race, bool withCar) {
    if (hosting_ || host_.empty() || !race_ || race_->id != race)
        return;
    asked_ = withCar ? std::optional(Asked{race, now_}) : std::nullopt;
    send(Rejoin{race}, host_);
}

bool Room::sendOrder(const std::string& peer, const DirectorOrder& order) {
    if (hosting_ || !race_ || !isDirector())
        return false;
    sendToHost(Directed{race_->id, peer, order});
    return true;
}

bool Room::askForFlag(const FlagOrder& flag) {
    if (hosting_ || !race_ || !isDirector())
        return false;
    sendToHost(FlagAsked{race_->id, flag});
    return true;
}

bool Room::reportBreach(int flag, std::string_view why) {
    if (hosting_ || !race_)
        return false;
    sendToHost(FlagBroken{race_->id, flag, std::string(why)});
    return true;
}

// ---- What goes out ----

bool Room::byServer() const {
    const ConnectionStatus::Mode mode = connection_.status().mode;
    return connection_.byServer() && connection_.serverIsOpen() &&
           (mode == ConnectionStatus::Mode::Host || mode == ConnectionStatus::Mode::Guest);
}

/// To the host: whether a guest's cars come and go by its link although the room's go by the server
bool Room::onFallback(const Link& link) const {
    if (!connection_.byServer())
        return false;
    // The server sends no cars to those who only watch
    if (const RoomPlayer* const known = member(link.peer); known != nullptr && known->spectator)
        return true;
    return now_ - link.statesAt < kFallback;
}

bool Room::anyOnFallback() const {
    return std::ranges::any_of(
        links_, [&](const auto& one) { return !one.second.refused && onFallback(one.second); });
}

double Room::delayOf(const Link& link) const {
    const RoomPlayer* const known = member(link.peer);
    return known != nullptr && known->spectator && !known->director
               ? settings_.watchDelay.value_or(0) * 1000.0
               : 0.0;
}

double Room::watchDelay() const {
    if (hosting_ || !watches_ || !lobby_)
        return 0.0;
    for (const RoomPlayer& one : lobby_->players)
        if (one.peer == peer_ && one.spectator && !one.director)
            return lobby_->settings.watchDelay.value_or(0) * 1000.0;
    return 0.0;
}

void Room::send(const Message& message, const std::optional<std::string>& to) {
    const std::string text = writeEnvelope({message, peer_, to});
    const auto [late, clocks] = std::visit(
        [](const auto& m) {
            using T = std::decay_t<decltype(m)>;
            return std::pair(kComesLate<T>, kOfClocks<T>);
        },
        message);
    // The clocks are asked the way the cars go: then it is their delay that is measured
    const bool toServer = clocks && byServer();
    if (toServer)
        connection_.tellServer(text);
    for (auto& [id, link] : links_) {
        if (link.refused || (toServer && !(hosting_ && onFallback(link))))
            continue;
        if (hosting_ && late && delayOf(link) > 0.0) {
            link.late.push_back({now_, text, {}});
            if (link.late.size() > kMostLate)
                link.late.pop_front();
        } else if (link.messages) {
            wire_.sendMessage(id, text);
        }
    }
}

void Room::sendToHost(const Message& message) {
    send(message, host_.empty() ? std::nullopt : std::optional(host_));
}

void Room::tellServer(std::string_view kind, const std::function<void(js::Writer&)>& rest) {
    js::Writer w(0);
    w.open();
    w.text("t", fromUtf8(kind));
    if (rest)
        rest(w);
    w.close();
    connection_.tellServer(toUtf8(w.done()));
}

/// What is old enough by now for somebody who watches later; all of it once they don't
void Room::sendLate(Link& link, const std::string& id) {
    const double delay = delayOf(link);
    while (!link.late.empty() && now_ - link.late.front().at >= delay) {
        const Late& one = link.late.front();
        if (!one.cars.empty())
            wire_.sendState(id, one.cars);
        else if (link.messages)
            wire_.sendMessage(id, one.text);
        link.late.pop_front();
    }
}

double Room::paceNow(const CarPacket* own) const {
    const double slow = js::min(pace_, kServerPace);
    if (!byServer()) {
        // What goes by a relay is paid for by somebody
        bool any = false;
        bool all = true;
        for (const auto& [id, link] : links_)
            if (!link.refused && wire_.isOpen(id)) {
                any = true;
                all = all && wire_.isRelayed(id);
            }
        return !hosting_ && any && all ? slow : pace_;
    }
    if (own == nullptr)
        return slow;
    const bool finished = own->info.race && own->info.race->finish;
    if (finished || (stillSince_ && now_ - *stillSince_ >= kStillFor))
        return js::min(slow, kIdlePace);
    return slow;
}

void Room::sendCars(double now, const CarPacket& own, double interval) {
    const CarRule limits = rule();
    if (limits.restricts() && !limits.allows(own.info.vehicle ? own.info.vehicle : vehicle_))
        return;
    if (!sendTimes_.due(now, interval))
        return;
    CarPacket packet = own;
    packet.peer = peer_;
    packet.at = now;
    packet.delay = 0.0;
    packet.number = number_++;
    const bool withInfo = infoTimes_.with(packet.info, now);
    const std::vector<std::uint8_t> bytes = encodePacket(packet, withInfo);
    const bool server = byServer();
    if (server)
        wire_.sendSocket(std::span<const std::uint8_t>(bytes));
    if (hosting_) {
        if (!server || anyOnFallback())
            relay_.put(kHostsCar, packet, withInfo);
    } else if (!server) {
        for (const auto& [id, link] : links_)
            if (!link.refused && wire_.isOpen(id))
                wire_.sendState(id, bytes);
    }
}

void Room::sendComputers(double now, std::span<const CarPacket> cars, double interval) {
    if (!computerTimes_.due(now, interval))
        return;
    const std::vector<RoomDriver> known = computers();
    const bool server = byServer();
    const bool byLink = !server || anyOnFallback();
    for (const CarPacket& car : cars) {
        if (!holds(known, car.peer, &RoomDriver::id))
            continue;
        ComputerSends& sends = computerSends_[car.peer];
        CarPacket packet = car;
        packet.at = now;
        packet.delay = 0.0;
        packet.number = sends.number++;
        const bool withInfo = sends.info.with(packet.info, now);
        if (server) {
            const std::vector<std::uint8_t> bytes = encodePacket(packet, withInfo);
            wire_.sendSocket(std::span<const std::uint8_t>(bytes));
        }
        if (byLink)
            relay_.put(kHostsCar, packet, withInfo);
    }
}

void Room::passOn(double interval) {
    if (!hosting_ || relay_.size() == 0 || !relayTimes_.due(now_, interval))
        return;
    const bool server = connection_.byServer();
    const double relayed = 1000.0 / js::max(1.0, js::min(pace_, kServerPace));
    std::vector<std::string> to;
    for (const auto& [id, link] : links_)
        if (!link.refused && wire_.isOpen(id) &&
            !(wire_.isRelayed(id) && now_ - link.relayedAt < relayed - 4.0))
            to.push_back(id);
    relay_.flush(
        to,
        [&](const std::string& id, const std::vector<std::uint8_t>& bundle) {
            Link& link = links_[id];
            if (wire_.isRelayed(id))
                link.relayedAt = now_;
            if (delayOf(link) > 0.0) {
                link.late.push_back({now_, {}, bundle});
                if (link.late.size() > kMostLate)
                    link.late.pop_front();
            } else {
                wire_.sendState(id, bundle);
            }
        },
        // The server has all but what came by a link
        [&](const std::string& id, const std::string& from) {
            return id != from &&
                   (!server || onFallback(links_[id]) || (from != kHostsCar && from != kServersCar));
        });
}

// ---- Once a picture ----

void Room::tick() {
    const double every = !knowsClock() ? kPingUnknown : byServer() ? kPingByServer : kPing;
    if (now_ - lastPing_ > every) {
        lastPing_ = now_;
        if (byServer() && !hosting_ && !host_.empty())
            send(Ping{now_}, host_);
        else if (!host_.empty() || !cars_.empty())
            send(Ping{now_});
    }
    if (asked_ && now_ - asked_->at > kAskAgain) {
        if (!race_ || race_->id != asked_->race)
            asked_.reset();
        else
            askForRecord(asked_->race, true);
    }
    if (!hosting_)
        return;
    std::vector<std::string> silent;
    for (const auto& [peer, at] : heardAt_)
        if (now_ - at > kSilent)
            silent.push_back(peer);
    for (const std::string& peer : silent)
        lapse(peer);
    if (qualifying_ && qualifying_->endsAt && hostTime(now_) >= *qualifying_->endsAt)
        startRace();
    if (now_ - lastLobby_ > kLobbyEvery)
        tellLobby();
}

const std::vector<const RemoteCar*>& Room::frame(double now, const CarPacket* own,
                                                 std::span<const CarPacket> computers) {
    hear(now);
    const bool still = own != nullptr && own->speedKmh < 0.5 && own->throttle < 0.05 && own->brake < 0.05 &&
                       std::abs(own->steering) < 0.02;
    if (!still)
        stillSince_.reset();
    else if (!stillSince_)
        stillSince_ = now;
    const double interval = 1000.0 / paceNow(own);
    if (own != nullptr)
        sendCars(now, *own, interval);
    // While the computer's drivers race all goes out together, after them
    if (now - computersAt_ > kTogether)
        passOn(interval);
    for (auto& [id, link] : links_)
        if (!link.late.empty() && !link.refused)
            sendLate(link, id);
    cars_.timeBy(hosting_ ? std::string() : host_, byServer());
    cars_.admit(now, [this](const CarPacket& packet, double at) { heardCar(packet, at); });
    tick();
    if (hosting_ && !computers.empty()) {
        computersAt_ = now;
        // Even while the host's own stands about
        const double full = 1000.0 / paceNow(nullptr);
        sendComputers(now, computers, full);
        passOn(full);
    }
    if (!race_)
        cars_.forgetComputers();
    return cars_.frame(now);
}

std::vector<Room::Quality> Room::quality() const {
    std::vector<Quality> out;
    for (const RemoteCar* const car : cars_.all()) {
        if (car->computer)
            continue;
        Quality one;
        one.peer = car->peer;
        one.name = car->info.name.value_or(car->info.code);
        one.code = car->info.code;
        auto trip = trips_.find(car->peer);
        if (trip == trips_.end() && byServer() && !hosting_)
            trip = trips_.find(host_);
        if (trip != trips_.end())
            one.trip = trip->second;
        if (const auto known = cars_.quality(car->peer)) {
            one.loss = known->loss;
            one.jitter = known->jitter;
        }
        one.relayed = !hosting_ && !links_.empty() && std::ranges::none_of(links_, [&](const auto& link) {
            return link.second.peer == car->peer;
        });
        out.push_back(std::move(one));
    }
    return out;
}

std::optional<double> Room::trip(const std::string& peer) const {
    const auto found = trips_.find(peer);
    return found != trips_.end() ? std::optional(found->second) : std::nullopt;
}

} // namespace lcd::net
