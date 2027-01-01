#include "app/room_model.hpp"

#include "content/driver_name.hpp"
#include "hud/hud_format.hpp"
#include "net/car_sign.hpp"
#include "net/lobby_view.hpp"
#include "net/race_grid.hpp"
#include "net/room_code.hpp"

#include <QClipboard>
#include <QGuiApplication>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <system_error>
#include <utility>
#include <variant>

namespace lcd {

namespace {

using State = net::ConnectionStatus::State;
using Mode = net::ConnectionStatus::Mode;
using Words = net::ConnectionStatus::Words;

QString text(std::string_view of) {
    return QString::fromUtf8(of.data(), static_cast<qsizetype>(of.size()));
}

constexpr const char* kEntries = "entries.json";

void write(const std::filesystem::path& file, const std::string& what) {
    const std::filesystem::path next = std::filesystem::path(file) += ".new";
    std::ofstream out(next, std::ios::binary | std::ios::trunc);
    out << what;
    out.close();
    std::error_code error;
    if (out)
        std::filesystem::rename(next, file, error);
    if (!out || error)
        std::fprintf(stderr, "The room's settings couldn't be kept in %s\n", file.string().c_str());
}

/// @returns whether it changed
template <class T> bool renew(T& shown, T next) {
    if (shown == next)
        return false;
    shown = std::move(next);
    return true;
}

} // namespace

RoomModel::RoomModel(Hooks hooks, QObject* parent) : QObject(parent), hooks_(std::move(hooks)) {
    status_ = statusOf(nullptr, {});
}

void RoomModel::useFile(std::filesystem::path file) {
    std::ifstream in(file, std::ios::binary);
    kept_ = std::string(std::istreambuf_iterator<char>(in), {});
    std::ifstream entries(file.parent_path() / kEntries, std::ios::binary);
    entries_ = EntryList::read(std::string(std::istreambuf_iterator<char>(entries), {}));
    file_ = std::move(file);
}

void RoomModel::keep(const net::Room& room) {
    if (!file_ || !room.isHost())
        return;
    std::string now = net::Room::writeKept(room.settings(), room.startChosen());
    if (now == kept_)
        return;
    kept_ = std::move(now);
    write(*file_, kept_);
}

// ---- Race control ----

QString RoomModel::setEntry(const QString& peer, const QString& number, const QString& team) {
    OnlineSession* const session = hooks_.session();
    if (session == nullptr || !session->room().isHost() || !session->room().lobby())
        return QStringLiteral("The room is gone");
    const net::Room& room = session->room();
    const std::vector<net::RoomPlayer>& players = room.lobby()->players;
    const auto driver = std::ranges::find(players, peer.toStdString(), &net::RoomPlayer::peer);
    if (driver == players.end())
        return QStringLiteral("They have left the room");
    EntryList::Entry entry{.number = net::carNumber(number.toStdString()), .team = team.toStdString()};
    if (!entry.number && !number.trimmed().isEmpty())
        return QStringLiteral("A car number is 1 to 3 digits");
    if (entry.number)
        if (const std::optional<std::string> holder = room.numberHolder(driver->peer, *entry.number))
            return QStringLiteral("%1 already has number %2").arg(text(*holder), text(*entry.number));
    entries_.set(driver->name, entry);
    if (file_)
        write(file_->parent_path() / kEntries, entries_.write());
    session->room().setEntries(entriesOf());
    show(session, Clock::now());
    return {};
}

std::function<net::Room::Entry(const std::string&)> RoomModel::entriesOf() const {
    return [this](const std::string& name) {
        EntryList::Entry entry = entries_.of(name);
        return net::Room::Entry{.number = std::move(entry.number), .team = std::move(entry.team)};
    };
}

void RoomModel::setDirector(const QString& peer, bool on) {
    OnlineSession* const session = hooks_.session();
    if (session != nullptr && session->room().setDirector(peer.toStdString(), on))
        show(session, Clock::now());
}

bool RoomModel::direct(const QString& peer, const QString& kind, int number, const QString& words) {
    constexpr std::array<std::pair<std::string_view, net::CallKind>, 8> kKinds{
        {{"time", net::CallKind::TimePenalty},
         {"drive_through", net::CallKind::DriveThrough},
         {"stop_go", net::CallKind::StopGo},
         {"warning", net::CallKind::Warning},
         {"pits", net::CallKind::ToPits},
         {"dq", net::CallKind::Disqualified},
         {"message", net::CallKind::Message},
         {"clear", net::CallKind::Cleared}}};
    OnlineSession* const session = hooks_.session();
    const auto found =
        std::ranges::find(kKinds, kind.toStdString(), &std::pair<std::string_view, net::CallKind>::first);
    if (session == nullptr || found == kKinds.end())
        return false;
    net::DirectorOrder order{
        .kind = found->second, .seconds = number, .number = {}, .text = {}, .toAll = false};
    if (order.kind == net::CallKind::Cleared && number > 0)
        order.number = number;
    if (order.kind == net::CallKind::Message)
        order.text = net::directorWords(words.toStdString());
    const bool done = session->desk().direct(peer.toStdString(), order);
    show(session, Clock::now());
    return done;
}

bool RoomModel::tellAll(const QString& words) {
    OnlineSession* const session = hooks_.session();
    return session != nullptr &&
           session->desk().direct(session->room().peer(), {.kind = net::CallKind::Message,
                                                           .seconds = 0,
                                                           .number = {},
                                                           .text = net::directorWords(words.toStdString()),
                                                           .toAll = true});
}

bool RoomModel::wave(const QString& kind, int limit) {
    using Flag = net::RaceFlagKind;
    constexpr std::array<std::pair<std::string_view, Flag>, 5> kKinds{{{"green", Flag::Green},
                                                                       {"fcy", Flag::FullCourseYellow},
                                                                       {"vsc", Flag::VirtualSafetyCar},
                                                                       {"red", Flag::Red},
                                                                       {"chequered", Flag::Chequered}}};
    OnlineSession* const session = hooks_.session();
    const auto found =
        std::ranges::find(kKinds, kind.toStdString(), &std::pair<std::string_view, Flag>::first);
    if (session == nullptr || found == kKinds.end())
        return false;
    const bool done = session->desk().wave({.kind = found->second, .limitKmh = limit});
    show(session, Clock::now());
    return done;
}

void RoomModel::startAgain(bool inOrder) {
    if (OnlineSession* session = hooks_.session(); session != nullptr && session->desk().race())
        session->room().restart(inOrder ? std::optional(session->desk().race()->runningOrder())
                                        : std::nullopt);
}

// ---- In and out ----

void RoomModel::host(const QString& code, const QString& password) {
    const std::string own = code.toStdString();
    if (!own.empty() && !net::isRoomCode(own))
        return;
    enter({.code = own, .password = password.toStdString(), .hosts = true});
}

void RoomModel::join(const QString& code, const QString& password) {
    enter(
        {.code = net::roomCode(code.toStdString()), .password = password.toStdString(), .watches = watches_});
}

void RoomModel::offerByHand() {
    enter({.hosts = true, .byHand = true});
}

void RoomModel::answerByHand(const QString& offer) {
    enter({.byHand = true, .offer = offer.trimmed().toStdString()});
}

void RoomModel::enter(OnlineSession::Wish wish) {
    if (!possible())
        return;
    if (asksForName(hooks_.settings())) {
        asked_ = std::move(wish);
        emit asksNameChanged();
        return;
    }
    enterNow(std::move(wish));
}

void RoomModel::giveName(const QString& name) {
    if (!asked_)
        return;
    OnlineSession::Wish wish = *std::exchange(asked_, std::nullopt);
    PlayerSettings settings = hooks_.settings();
    nameDriver(settings, name.toStdString());
    settings.driverNameAsked = true;
    hooks_.change(settings);
    emit asksNameChanged();
    enterNow(std::move(wish));
}

void RoomModel::dropName() {
    if (std::exchange(asked_, std::nullopt))
        emit asksNameChanged();
}

void RoomModel::enterNow(OnlineSession::Wish wish) {
    const PlayerSettings& settings = hooks_.settings();
    wish.server = settings.roomServer;
    if (!settings.relay.empty())
        wish.relay = net::IceServer{
            .addresses = {settings.relay}, .user = settings.relayUser, .password = settings.relayPassword};
    wish.kept = net::Room::readKept(kept_);
    leave();
    joined_ = wish.hosts || wish.byHand ? std::string() : wish.code;
    withPassword_ = wish.hosts && !wish.password.empty();
    try {
        hooks_.enter(wish);
    } catch (const std::exception& e) {
        emit failed(QString::fromUtf8(e.what()));
        return;
    }
    if (OnlineSession* session = hooks_.session())
        session->room().setHasTrack([this](const net::RoomSettings& room) { return hasTrack(room); });
    follow(Clock::now());
}

void RoomModel::leave() {
    hooks_.leave();
    last_ = {};
    joined_.clear();
    withPassword_ = false;
    wasIn_ = false;
    over_ = false;
    token_.clear();
    accepted_ = false;
    starting_.reset();
    toldHash_.clear();
    quality_.clear();
    show(nullptr, Clock::now());
}

void RoomModel::takeAnswerByHand(const QString& answer) {
    if (OnlineSession* session = hooks_.session()) {
        session->takeAnswerByHand(answer.trimmed().toStdString());
        accepted_ = session->room().status().words == Words::AnswerTaken;
        follow(Clock::now());
    }
}

void RoomModel::dismissLeft() {
    if (renew(left_, QVariantMap()))
        emit leftChanged();
}

void RoomModel::copyCode() const {
    const OnlineSession* const session = hooks_.session();
    if (QClipboard* clipboard = QGuiApplication::clipboard(); clipboard != nullptr && session != nullptr)
        clipboard->setText(text(session->room().status().code));
}

void RoomModel::copyToken() const {
    if (QClipboard* clipboard = QGuiApplication::clipboard(); clipboard != nullptr)
        clipboard->setText(text(token_));
}

QString RoomModel::codeOf(const QString& typed) const {
    return text(net::roomCode(typed.toStdString()));
}

bool RoomModel::isOwnCode(const QString& code) const {
    return net::isRoomCode(code.toStdString());
}

// ---- In the lobby ----

bool RoomModel::isOpen(const net::Room& room) const {
    return room.isHost() && room.lobby() && !room.race() && !room.qualifying() && !room.starting();
}

void RoomModel::setReady(bool ready) {
    if (OnlineSession* session = hooks_.session())
        session->room().setReady(ready);
}

void RoomModel::setWatching(bool on) {
    OnlineSession* const session = hooks_.session();
    // A host who runs a room's races from outside is no spectator of the next room
    if (session == nullptr || !session->room().isHost())
        watches_ = on;
    if (session != nullptr)
        session->room().setWatching(on);
    show(session, Clock::now());
}

void RoomModel::set(const QString& what, const QString& choice) {
    OnlineSession* const session = hooks_.session();
    if (session == nullptr || !isOpen(session->room()))
        return;
    const std::string name = what.toStdString();
    const std::optional<net::RoomSettings> next =
        net::withChoice(session->room().settings(), name, choice.toStdString());
    if (!next)
        return;
    session->room().settle(*next, name == "start");
    if (name == "weather" || name == "timeOfDay" || name == "timePace")
        hooks_.newDay();
    keep(session->room());
    show(session, Clock::now());
}

void RoomModel::start() {
    OnlineSession* const session = hooks_.session();
    if (session == nullptr || !session->room().isHost() || session->room().race())
        return;
    if (session->room().qualifying())
        session->room().startRace();
    else
        session->room().start();
}

void RoomModel::callOff() {
    if (OnlineSession* session = hooks_.session())
        session->room().callOff();
}

void RoomModel::end() {
    if (OnlineSession* session = hooks_.session())
        session->room().end();
}

void RoomModel::remove(const QString& peer) {
    if (OnlineSession* session = hooks_.session())
        session->room().removePlayer(peer.toStdString());
}

void RoomModel::switchCircuit() {
    if (OnlineSession* session = hooks_.session(); session != nullptr && session->room().lobby())
        hooks_.chooseTrack(text(session->room().lobbySettings().track));
}

void RoomModel::switchCar(const QString& id) {
    if (id.toStdString() != hooks_.car())
        hooks_.chooseCar(id);
}

// ---- As it goes on ----

std::string RoomModel::hashOf(const std::string& track) {
    const GameContent* const content = hooks_.content();
    const ContentTrack* const listed = content != nullptr ? content->track(track) : nullptr;
    return listed != nullptr && listed->mod && !listed->package.empty() ? hashes_.of(listed->package)
                                                                        : std::string();
}

bool RoomModel::hasTrack(const net::RoomSettings& settings) {
    const GameContent* const content = hooks_.content();
    const bool listed = content != nullptr && content->track(settings.track) != nullptr;
    return net::trackCopy(settings, listed, hashOf(settings.track)) == net::TrackCopy::Same;
}

QString RoomModel::nameOfTrack(const std::string& id) const {
    const GameContent* const content = hooks_.content();
    const ContentTrack* const track = content != nullptr ? content->track(id) : nullptr;
    if (track == nullptr)
        return text(id);
    const bool severalOfIt = std::ranges::any_of(content->tracks, [&](const ContentTrack& other) {
        return other.id != id && other.name == track->name;
    });
    return severalOfIt ? text(track->name) + QStringLiteral(" · ") + text(track->layout) : text(track->name);
}

void RoomModel::tellLeft(const QString& title, const QString& body, const QString& todo) {
    left_ = {{"title", title}, {"body", body}, {"todo", todo}};
    emit leftChanged();
}

void RoomModel::hear(OnlineSession& session) {
    for (const net::RoomNews& news : session.news()) {
        if (const auto* token = std::get_if<net::said::Token>(&news)) {
            token_ = token->text;
        } else if (const auto* refused = std::get_if<net::said::CarRefused>(&news)) {
            const QString allowed = refused->rule.vehicle ? text(net::titleOfVehicle(*refused->rule.vehicle))
                                                          : text(net::titleOfClass(refused->rule.carClass));
            emit failed(QStringLiteral("This room is for %1: change your car to race in it").arg(allowed));
        } else if (std::holds_alternative<net::said::Removed>(news)) {
            tellLeft(
                "The host removed you from the room",
                "The room's host took you out of it. You can't rejoin that room while it stays open.",
                "If you think it was a mistake, ask the host to open a new room. You can host your own room "
                "or join another one at any time.");
        }
    }
    const net::ConnectionStatus& now = session.room().status();
    if (now == last_)
        return;
    if (now.state == State::Failed && now.words == Words::OtherVersion)
        tellLeft(
            "Different version of the game",
            "The room runs another version of LibreCorsa than this program, so the two can't race together. "
            "Rooms opened in the browser are such ones for now: its cars drive by other physics.",
            "Join a room that was opened with the same version of this program, or host one.");
    else if (now.state == State::Failed && now.words == Words::LostHost && wasIn_)
        tellLeft(
            "Connection lost",
            "The connection to the room's host or to the room server dropped, and the game could not get it "
            "back.",
            "Check your internet connection, then join again with the room code. If the host closed the "
            "game, "
            "the room is gone: ask them for a new one.");
    last_ = now;
}

void RoomModel::follow(Clock::time_point now) {
    OnlineSession* const session = hooks_.session();
    if (session == nullptr)
        return;
    hear(*session);
    net::Room& room = session->room();
    wasIn_ = wasIn_ || (room.lobby() && !room.isHost());
    // The circuit's package, once it has been read
    if (room.isHost()) {
        const std::string hash = hashOf(hooks_.track());
        if (std::string told = hooks_.track() + hash; !hash.empty() && told != toldHash_) {
            toldHash_ = std::move(told);
            const ContentTrack& track = *hooks_.content()->track(hooks_.track());
            session->setTrackMod(net::ModReference{.package = track.mod->packageId,
                                                   .name = track.mod->packageName,
                                                   .version = track.mod->version,
                                                   .hash = hash});
        }
        keep(room);
    }
    over_ = last_.state == State::Failed && last_.mode != Mode::ByHand && !room.lobby();
    show(session, now);
}

void RoomModel::ended() {
    over_ = false;
    hosted_ = nullptr;
    show(nullptr, Clock::now());
}

std::optional<int> RoomModel::steps(const std::string& peer) const {
    const auto found = std::ranges::find(quality_, peer, &net::Room::Quality::peer);
    return found != quality_.end() ? std::optional(net::connectionSteps(found->trip, found->loss))
                                   : std::nullopt;
}

void RoomModel::show(OnlineSession* session, Clock::time_point now) {
    if (renew(status_, statusOf(session, now)))
        emit statusChanged();
    if (session == nullptr || !session->room().lobby()) {
        if (renew(players_, QVariantList()))
            emit playersChanged();
        if (renew(control_, QVariantMap()))
            emit controlChanged();
        if (renew(warnings_, QVariantMap{{"circuit", ""}, {"canSwitch", false}, {"car", ""}}))
            emit warningsChanged();
        return;
    }
    if (hosted_ != session) {
        hosted_ = session;
        session->room().setEntries(entriesOf());
    }
    const net::Room& room = session->room();
    quality_ = room.quality();
    showControl(*session);
    showPlayers(*session);
    showChoices(room);
    showWarnings(room);
}

QVariantMap RoomModel::statusOf(const OnlineSession* session, Clock::time_point now) {
    const net::Room* const room = session != nullptr ? &session->room() : nullptr;
    const bool hidden = hooks_.settings().hideRoomCode;
    const std::array codes{last_.code, joined_};
    const auto shown = [&](std::string words) {
        return text(hidden ? net::withoutCodes(std::move(words), codes) : words);
    };
    const bool waits = last_.words == Words::Open;
    const char* const state = last_.state == State::Connected   ? "connected"
                              : last_.state == State::Failed    ? "failed"
                              : last_.state == State::Idle      ? "idle"
                              : waits                           ? "waiting"
                              : last_.words == Words::Reopening ? "reconnecting"
                                                                : "connecting";
    const bool inLobby = room != nullptr && room->lobby();
    const bool racing = inLobby && room->race().has_value();
    const bool qualifies = inLobby && room->qualifying().has_value();

    std::optional<double> starting;
    if (inLobby && !racing)
        starting = room->lobby()->startingIn;
    if (starting != starting_) {
        starting_ = starting;
        startingSince_ = now;
    }
    const double passed = std::chrono::duration<double, std::milli>(now - startingSince_).count();
    const int seconds =
        starting_ ? std::max(1, static_cast<int>(std::ceil((*starting_ - passed) / 1000.0))) : 0;

    QString blocked;
    bool missing = false;
    if (inLobby) {
        const net::RoomSettings& settings = room->lobbySettings();
        const net::CarRule rule{.carClass = settings.carClass, .vehicle = settings.vehicle};
        const GameContent* const content = hooks_.content();
        const ContentCar* const car = content != nullptr ? content->car(hooks_.car()) : nullptr;
        if (car != nullptr && !rule.allows(car->physics))
            blocked = QStringLiteral("Switch to an allowed car (%1) before %2")
                          .arg(text(rule.vehicle ? net::titleOfVehicle(*rule.vehicle)
                                                 : net::titleOfClass(rule.carClass)),
                               room->isHost() ? "starting" : "readying up");
        missing = !hasTrack(settings);
    }
    const bool byHand = last_.mode == Mode::ByHand || !token_.empty();
    return {{"state", state},
            {"words", shown(net::wordsOf(last_))},
            {"code", room == nullptr || byHand
                         ? QString()
                         : text(hidden && !last_.code.empty() ? std::string(net::kHiddenCode) : last_.code)},
            {"hidden", hidden},
            {"hosts", room != nullptr && room->isHost()},
            {"protectedByPassword", withPassword_},
            {"links", last_.links},
            {"joined", text(joined_)},
            {"joinFailed", !joined_.empty() && last_.state == State::Failed},
            {"asksPassword", last_.words == Words::PasswordNeeded || last_.words == Words::PasswordWrong},
            {"byHand", !byHand                                        ? ""
                       : accepted_ || last_.words == Words::Connected ? "accepted"
                       : room != nullptr && room->isHost()            ? "offer"
                                                                      : "answer"},
            {"token", text(token_)},
            {"inLobby", inLobby},
            {"starting", seconds},
            {"qualifying", qualifies},
            {"racing", racing},
            {"locked", racing || qualifies || seconds > 0},
            {"blocked", blocked},
            {"missing", missing},
            {"watches", room != nullptr ? room->watching() : watches_}};
}

void RoomModel::showControl(const OnlineSession& session) {
    const net::Room& room = session.room();
    const net::RoomRace* const race = session.desk().race();
    QVariantMap next;
    if (race && room.isDirector() && room.race()) {
        const auto listOf = [](const auto& numbers) {
            QVariantList out;
            for (const int number : numbers)
                out.append(number);
            return out;
        };
        const net::FlagNow now = net::flagNow(race->flag(), race->clock().now);
        const net::FlagWords words = net::wordsOfFlag(now, race->flag());
        next = {{"can", true},
                {"hosts", room.isHost()},
                {"kind", text(words.kind)},
                {"drawn", text(words.drawn)},
                {"words", text(words.words)},
                {"neutral", now.isNeutral()},
                {"ending", now.greenIn.has_value()},
                {"limits", listOf(net::kYellowLimits)},
                {"stopGos", listOf(net::kStopGoSeconds)}};
    }
    if (renew(control_, std::move(next)))
        emit controlChanged();
}

void RoomModel::addCalls(QVariantMap& row, const std::string& peer, const net::RoomRace& race) const {
    if (std::ranges::find(race.start().grid, peer) == race.start().grid.end())
        return;
    const std::vector<net::Call> open = race.calls().open(peer);
    double penalty = 0.0;
    for (const net::Call& call : open)
        if (call.kind == net::CallKind::TimePenalty)
            penalty += call.seconds.value_or(0.0);
    QVariantList calls;
    for (const net::Call& call : race.calls().all())
        if (call.peer == peer && !call.toAll)
            calls.append(QVariantMap{
                {"number", call.number},
                {"at", text(hud::formatLapTime(std::round(std::max(0.0, call.at) * 1000.0)))},
                {"text", text(net::wordsOfCall(call))},
                {"open", std::ranges::find(open, call.number, &net::Call::number) != open.end()}});
    QStringList owes;
    for (const net::RoomRace::Owes& it : race.toServe()) {
        if (it.call.peer != peer)
            continue;
        const QString laps = it.laps ? QString::number(*it.laps) : QStringLiteral("?");
        owes.append((it.call.kind == net::CallKind::DriveThrough
                         ? QStringLiteral("Drive-through")
                         : QStringLiteral("%1 s stop-go").arg(it.call.seconds.value_or(0.0))) +
                    QStringLiteral(" to serve · %1 %2 left").arg(laps, it.laps == 1 ? "lap" : "laps"));
    }
    row["inRace"] = true;
    row["calls"] = calls;
    row["owes"] = owes.join(QStringLiteral(" · "));
    row["penalty"] = penalty;
    row["disqualified"] = race.calls().isDisqualified(peer);
}

void RoomModel::showPlayers(const OnlineSession& session) {
    const net::Room& room = session.room();
    const net::RoomRace* const directed = control_.isEmpty() ? nullptr : session.desk().race();
    const net::RoomSettings& settings = room.lobbySettings();
    const net::CarRule rule{.carClass = settings.carClass, .vehicle = settings.vehicle};
    std::map<std::string, std::optional<double>, std::less<>> laps;
    const bool qualifies = room.qualifying().has_value();
    if (qualifies && room.lobby()->session && room.lobby()->session->times)
        for (const net::QualifyingTime& time : *room.lobby()->session->times)
            laps[time.peer] = time.lap;
    std::vector<net::RoomPlayer> players = room.lobby()->players;
    if (qualifies)
        std::ranges::stable_sort(players, [&](const net::RoomPlayer& a, const net::RoomPlayer& b) {
            return laps[a.peer] && (!laps[b.peer] || *laps[a.peer] < *laps[b.peer]);
        });
    const GameContent* const content = hooks_.content();
    const ContentCar* const own = content != nullptr ? content->car(hooks_.car()) : nullptr;
    QVariantList next;
    for (const net::RoomPlayer& player : players) {
        const bool me = player.peer == room.peer();
        QVariantMap row{{"peer", text(player.peer)},
                        {"name", text(player.name)},
                        {"code", text(player.code)},
                        {"colour", text(player.colour)},
                        {"me", me},
                        {"host", player.peer == room.lobby()->host},
                        {"car", player.spectator ? QStringLiteral("Watching")
                                : me && own != nullptr && player.vehicle == own->physics ? text(own->title)
                                : player.vehicle ? text(net::titleOfVehicle(*player.vehicle))
                                                 : QStringLiteral("No car yet")},
                        {"ready", player.ready},
                        {"watches", player.spectator},
                        {"director", player.director},
                        {"number", text(player.number.value_or(""))},
                        {"team", text(player.team.value_or(""))},
                        {"wrongCar", !rule.allows(player.vehicle, true)},
                        {"lap", qualifies ? laps[player.peer] ? text(hud::formatLapTime(laps[player.peer]))
                                                              : QStringLiteral("No time")
                                          : QString()},
                        {"relayed", false},
                        {"steps", -1},
                        {"trip", -1},
                        {"loss", 0}};
        if (const auto found = std::ranges::find(quality_, player.peer, &net::Room::Quality::peer);
            !me && found != quality_.end()) {
            row["relayed"] = found->relayed;
            row["steps"] = net::connectionSteps(found->trip, found->loss);
            if (found->trip)
                row["trip"] = static_cast<int>(std::lround(*found->trip));
            row["loss"] = static_cast<int>(std::lround(found->loss));
        } else if (const std::optional<double> trip = room.trip(player.peer); !me && trip) {
            // Not on the road, so none of their cars' packets can be missed
            row["steps"] = net::connectionSteps(trip, 0.0);
            row["trip"] = static_cast<int>(std::lround(*trip));
            row["loss"] = -1;
        }
        if (directed != nullptr)
            addCalls(row, player.peer, *directed);
        next.append(row);
    }
    // Run on the host's computer: they are always ready, and nobody sends them away
    // They drive the host's car, a mod's too, which only its livery tells
    const auto carOf = [content](const net::RoomDriver& driver) {
        const std::optional<net::CarSign> sign = net::signIn(driver.livery.value_or(""));
        if (sign && content != nullptr)
            for (const ContentCar& car : content->cars)
                if (net::signOf(car.id) == sign->car)
                    return text(car.title);
        return driver.vehicle ? text(net::titleOfVehicle(*driver.vehicle)) : QStringLiteral("No car yet");
    };
    for (const net::RoomDriver& driver : room.lobby()->computerDrivers) {
        QVariantMap row{{"peer", text(driver.id)},
                        {"name", text(driver.name)},
                        {"code", text(driver.code)},
                        {"colour", text(driver.colour)},
                        {"computer", true},
                        {"me", false},
                        {"host", false},
                        {"car", carOf(driver)},
                        {"ready", true},
                        {"watches", false},
                        {"wrongCar", false},
                        {"lap", qualifies ? laps[driver.id] ? text(hud::formatLapTime(laps[driver.id]))
                                                            : QStringLiteral("No time")
                                          : QString()},
                        {"relayed", false},
                        {"steps", -1},
                        {"trip", -1},
                        {"loss", 0}};
        if (directed != nullptr)
            addCalls(row, driver.id, *directed);
        next.append(row);
    }
    if (renew(players_, std::move(next)))
        emit playersChanged();
}

void RoomModel::showChoices(const net::Room& room) {
    const net::RoomSettings& settings = room.lobbySettings();
    QVariantMap next;
    for (const auto& [name, choice] : net::choicesOf(settings))
        next[text(name)] = text(choice);
    // What the host hasn't chosen is as the host's own drive has it
    if (const std::optional<net::RoomWeather>& weather = room.lobby()->weather) {
        if (!settings.weather)
            next["weather"] = text(weather->weather);
        if (!settings.timeOfDay)
            next["timeOfDay"] = text(weather->timeOfDay);
        if (!settings.timePace)
            next["timePace"] = QString::number(std::lround(weather->timePace));
    } else if (room.isHost()) {
        // Not told yet
        const PlayerSettings& own = hooks_.settings();
        if (!settings.weather)
            next["weather"] = text(own.weather);
        if (!settings.timeOfDay)
            next["timeOfDay"] = text(own.timeOfDay);
        if (!settings.timePace)
            next["timePace"] = QString::number(std::lround(own.timeScale));
    }
    const GameContent* const content = hooks_.content();
    const ContentTrack* const track = content != nullptr ? content->track(settings.track) : nullptr;
    next["circuit"] = nameOfTrack(settings.track);
    next["circuitQuality"] = track != nullptr ? text(track->quality) : QString();
    next["lapMetres"] = track != nullptr ? track->lengthM : 0.0;
    next["vehicle"] = settings.vehicle ? text(net::titleOfVehicle(*settings.vehicle)) : QString();

    const net::CarRule rule{.carClass = settings.carClass, .vehicle = settings.vehicle};
    QVariantList cars;
    QStringList names;
    if (content != nullptr)
        for (const ContentCar& car : content->cars)
            if (!car.notDrivable && rule.allows(car.physics)) {
                cars.append(QVariantMap{{"id", text(car.id)}, {"label", text(car.title)}});
                names.append(text(car.title));
            }
    next["carsHint"] = settings.vehicle             ? QStringLiteral("One car for everyone")
                       : settings.carClass == "any" ? QStringLiteral("All cars, mixed classes")
                                                    : names.join(QStringLiteral(", "));
    if (renew(cars_, std::move(cars)))
        emit carsChanged();
    if (renew(choices_, std::move(next)))
        emit choicesChanged();
}

void RoomModel::showWarnings(const net::Room& room) {
    const net::RoomSettings& settings = room.lobbySettings();
    const GameContent* const content = hooks_.content();
    const bool listed = content != nullptr && content->track(settings.track) != nullptr;
    const net::TrackCopy copy = net::trackCopy(settings, listed, hashOf(settings.track));
    QString mod = nameOfTrack(settings.track);
    if (settings.trackMod)
        mod = (text(settings.trackMod->name) + " " + text(settings.trackMod->version)).trimmed();
    QString circuit;
    if (copy == net::TrackCopy::Missing)
        circuit =
            settings.trackMod
                ? QStringLiteral("The host is using a circuit from the %1 mod. Install it in Mods to join.")
                      .arg(mod)
                : QStringLiteral("The host is on %1, which isn't in this version of the game.").arg(mod);
    else if (copy == net::TrackCopy::Other)
        circuit = QStringLiteral("Your version of the %1 mod differs from the host's. Install the matching "
                                 "version to join.")
                      .arg(mod);
    else if (settings.track != hooks_.track())
        circuit = QStringLiteral("The host is on %1").arg(nameOfTrack(settings.track));
    const net::CarRule rule{.carClass = settings.carClass, .vehicle = settings.vehicle};
    const ContentCar* const car = content != nullptr ? content->car(hooks_.car()) : nullptr;
    QString wrong;
    if (car != nullptr && !rule.allows(car->physics))
        wrong = QStringLiteral("Your car isn't in this room's class (%1).%2")
                    .arg(text(rule.vehicle ? net::titleOfVehicle(*rule.vehicle)
                                           : net::titleOfClass(rule.carClass)),
                         cars_.isEmpty() ? QString() : QStringLiteral(" Switch car:"));
    if (renew(warnings_, QVariantMap{{"circuit", circuit},
                                     {"canSwitch", copy == net::TrackCopy::Same && !circuit.isEmpty()},
                                     {"car", wrong}}))
        emit warningsChanged();
}

} // namespace lcd
