#include "app/watch_model.hpp"

#include "app/online_session.hpp"
#include "hud/hud_format.hpp"
#include "hud/race_tables.hpp"
#include "net/lobby_view.hpp"

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace lcd {

namespace {

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

/// "+5", or nothing
QString added(double seconds) {
    return seconds > 0.0 ? QStringLiteral("+%1").arg(std::lround(seconds)) : QString();
}

QString lapWords(const RaceState& race) {
    const int lap = race.order.empty() ? 1 : race.order.front().lap;
    if (race.laps)
        return QStringLiteral("Lap %1/%2").arg(std::min(lap, *race.laps)).arg(*race.laps);
    return race.timeLeft ? text(hud::formatGap(*race.timeLeft)) + QStringLiteral(" left")
                         : QStringLiteral("Lap %1").arg(lap);
}

} // namespace

void WatchModel::update(const OnlineSession* session, std::chrono::steady_clock::time_point now) {
    if (session == nullptr) {
        if (is_.isEmpty() && car_.isEmpty())
            return;
        is_.clear();
        order_.clear();
        calls_.clear();
        result_.clear();
        car_.clear();
        shownAt_ = {};
        emit changed();
        emit carChanged();
        return;
    }
    showCar(*session);
    // Nobody reads the order faster
    if (now - shownAt_ < std::chrono::milliseconds(100))
        return;
    shownAt_ = now;
    showRace(*session);
}

void WatchModel::showCar(const OnlineSession& session) {
    QVariantMap next;
    if (const std::optional<std::size_t> seat = session.watched()) {
        const net::SharedRoad::Seat& it = session.road()->seats()[*seat];
        const DriveState& car = *it.car;
        next = {{"peer", text(it.peer)},
                {"name", text(it.info.name.value_or(it.info.code))},
                {"code", text(it.info.code)},
                {"colour", text(it.info.colour)},
                {"kmh", static_cast<int>(std::lround(std::abs(car.place.forwards) * 3.6))},
                // Players' cars don't say
                {"gear", car.gear < 0    ? QStringLiteral("R")
                         : car.gear == 0 ? QStringLiteral("–")
                                         : QString::number(car.gear)},
                {"throttle", std::round(car.throttle * 50.0) / 50.0},
                {"brake", std::round(car.brake * 50.0) / 50.0},
                {"pit", car.place.pit.has_value()}};
    }
    const bool chooses = session.focus().isAuto();
    if (next == car_ && chooses == chooses_)
        return;
    car_ = std::move(next);
    chooses_ = chooses;
    emit carChanged();
}

void WatchModel::showRace(const OnlineSession& session) {
    constexpr std::size_t kCalls = 6;
    const net::Room& room = session.room();
    const net::RoomRace* const race = session.desk().race();
    const std::shared_ptr<const RaceState>& state = session.desk().state();
    QVariantMap is{{"late", static_cast<int>(std::lround(room.watchDelay() / 1000.0))},
                   {"racing", race != nullptr},
                   {"director", race != nullptr && room.isDirector()},
                   {"lap", QString()},
                   {"flag", QString()},
                   {"final", false}};
    QVariantList order;
    QVariantList calls;
    QVariantList result;
    std::map<std::string, std::string, std::less<>> codes;
    std::map<std::string, std::string, std::less<>> numbers;
    int watchers = 0;
    if (room.lobby()) {
        for (const net::RoomPlayer& player : room.lobby()->players) {
            codes[player.peer] = player.code;
            if (player.spectator && player.peer != room.lobby()->host)
                watchers++;
            else if (player.number && !player.spectator)
                numbers[player.peer] = *player.number;
        }
        for (const net::RoomDriver& driver : room.lobby()->computerDrivers)
            codes[driver.id] = driver.code;
    }
    is["watchers"] = watchers;
    if (race != nullptr && state != nullptr) {
        const std::vector<net::RoomRace::Driver> drivers = race->drivers();
        for (const net::RoomRace::Driver& driver : drivers)
            codes[driver.peer] = driver.code;
        is["lap"] = lapWords(*state);
        is["final"] = state->closed;
        const net::FlagNow now = net::flagNow(race->flag(), race->clock().now);
        if (now.kind != net::RaceFlagKind::Green || now.greenIn) {
            const net::FlagWords words = net::wordsOfFlag(now, race->flag());
            is["flag"] = QString::fromUtf8(words.drawn.data(), static_cast<qsizetype>(words.drawn.size()));
            is["flagWords"] = text(words.words);
        }
        const std::vector<net::RoomRace::Owes> owed = race->toServe();
        for (const RaceState::Standing& it : state->order) {
            if (it.car >= drivers.size())
                continue;
            const net::RoomRace::Driver& driver = drivers[it.car];
            const auto owes = std::ranges::find(owed, driver.peer,
                                                [](const net::RoomRace::Owes& o) { return o.call.peer; });
            const auto number = numbers.find(driver.peer);
            order.append(QVariantMap{
                {"peer", text(driver.peer)},
                {"place", order.size() + 1},
                {"number", number != numbers.end() ? text(number->second) : QString()},
                {"code", text(driver.code)},
                {"name", text(driver.name)},
                {"colour", text(driver.colour)},
                {"gap", it.disqualified   ? QStringLiteral("DSQ")
                        : it.out          ? QStringLiteral("Out")
                        : it.finished     ? QStringLiteral("Finished")
                        : order.isEmpty() ? QStringLiteral("Leader")
                                          : "+" + text(hud::formatGap(it.gap))},
                {"lost", it.out || it.disqualified},
                {"pit", it.inPits},
                {"owes", owes == owed.end() ? QString()
                         : owes->call.kind == net::CallKind::DriveThrough
                             ? QStringLiteral("DT")
                             : QStringLiteral("SG %1").arg(std::lround(owes->call.seconds.value_or(0.0)))},
                {"penalty", added(it.penalty)}});
        }
        const std::vector<net::Call> all = race->calls().all();
        for (auto call = all.rbegin(); call != all.rend() && calls.size() < qsizetype{kCalls}; ++call) {
            if (call->kind == net::CallKind::Investigation || call->kind == net::CallKind::Ghost)
                continue;
            const auto code = codes.find(call->peer);
            // Without its tenths
            std::string at = hud::formatLapTime(std::round(std::max(0.0, call->at) * 1000.0));
            at.erase(std::min(at.find('.'), at.size()));
            calls.append(QVariantMap{{"at", text(at)},
                                     {"code", call->toAll           ? QStringLiteral("ALL")
                                              : code != codes.end() ? text(code->second)
                                                                    : QStringLiteral("—")},
                                     {"text", text(net::wordsOfCall(*call))}});
        }
        if (state->closed)
            for (const hud::ResultSheet::Row& row :
                 hud::resultSheet(state->results, state->laps, state->closed).rows) {
                if (row.car >= drivers.size())
                    continue;
                const net::RoomRace::Driver& driver = drivers[row.car];
                const bool lost = row.tone == hud::ResultSheet::Row::Tone::Lost;
                result.append(
                    QVariantMap{{"place", lost ? QStringLiteral("—") : QString::number(row.position)},
                                {"name", text(driver.name)},
                                {"colour", text(driver.colour)},
                                {"time", text(row.time)},
                                {"penalty", added(row.penalty)}});
            }
    }
    if (is == is_ && order == order_ && calls == calls_ && result == result_)
        return;
    is_ = std::move(is);
    order_ = std::move(order);
    calls_ = std::move(calls);
    result_ = std::move(result);
    emit changed();
}

} // namespace lcd
