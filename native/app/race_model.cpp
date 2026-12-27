#include "app/race_model.hpp"

#include "content/player_settings.hpp"
#include "hud/hud_format.hpp"
#include "sim/drive_state.hpp"

#include <QVariantMap>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <utility>

namespace lcd {

namespace {

/// Until the settings have the player's own (8.12)
constexpr std::string_view kPlayerCode = "YOU";
constexpr std::uint32_t kPlayerColour = 0xe10600;

QVariantMap driver(const std::vector<std::string>& codes, std::size_t car, bool player) {
    const std::uint32_t colour =
        player ? kPlayerColour : driverProfiles()[car % driverProfiles().size()].colour;
    const std::string code = player ? std::string(kPlayerCode) : codes.at(car);
    return {{"code", QString::fromStdString(code)},
            {"colour", QStringLiteral("#%1").arg(colour, 6, 16, QLatin1Char('0'))},
            {"player", player}};
}

QString outWord(const RaceResult& result) {
    if (result.disqualified)
        return QStringLiteral("Disqualified");
    return QStringLiteral("Retired");
}

/// The winner's time, the others' gaps to it
QString timeOf(const RaceResult& result) {
    if (result.out || result.disqualified)
        return outWord(result);
    if (result.lapsDown > 0)
        return QStringLiteral("+%1 lap%2").arg(result.lapsDown).arg(result.lapsDown == 1 ? "" : "s");
    if (result.gap)
        return QStringLiteral("+%1").arg(*result.gap, 0, 'f', 3);
    if (result.time)
        return QString::fromStdString(hud::formatLapTime(*result.time * 1000.0));
    return QStringLiteral("On track");
}

} // namespace

std::optional<RaceCue> RaceModel::update(const DriveState& car, const std::array<double, 2>& launchRevs,
                                         hud::SpeedUnit unit) {
    using Phase = RaceState::Phase;
    const std::shared_ptr<const RaceState> before = state_;
    state_ = car.race;
    auto board = state_ && state_->phase == Phase::Racing && state_->formation
                     ? std::optional(hud::rollingBoard(*state_->formation, std::abs(car.place.forwards) * 3.6,
                                                       state_->limited, unit))
                     : std::nullopt;
    const auto cue = state_ && state_->phase == Phase::Lights && state_->byHand && !car.autopilot
                         ? std::optional(hud::launchCue(car.clutch, car.engineRpm, launchRevs))
                         : std::nullopt;
    std::optional<RaceCue> tone;
    if (board && board->count && (!board_ || board_->count != board->count))
        tone = RaceCue::Count;
    else if (board_ && !board && state_ && before && before->formation && state_->phase == Phase::Racing)
        tone = RaceCue::Green;
    if (board != board_ || cue != cue_) {
        board_ = std::move(board);
        cue_ = cue;
        emit startChanged();
    }
    if (state_ != before)
        emit changed();
    return tone;
}

void RaceModel::clear() {
    if (board_ || cue_) {
        board_.reset();
        cue_.reset();
        emit startChanged();
    }
    if (std::exchange(state_, nullptr))
        emit changed();
}

QVariantMap RaceModel::rolling() const {
    if (!board_)
        return {};
    constexpr std::array kZones{"slow", "hold", "fast"};
    return {{"limit", board_->limit},
            {"unit", QString::fromStdString(board_->unit)},
            {"headline", QString::fromStdString(board_->headline)},
            {"line", QString::fromStdString(board_->line)},
            {"speed", QString::fromStdString(board_->speed)},
            {"zone", QString::fromLatin1(kZones[static_cast<std::size_t>(board_->gauge.zone)])},
            {"filled", board_->gauge.filled},
            {"mark", FormationGauge::kMark},
            {"count", board_->count.value_or(0)},
            {"limited", board_->limited}};
}

QVariantMap RaceModel::launch() const {
    if (!cue_)
        return {};
    return {{"clutch", cue_->clutch},
            {"clutchIn", cue_->clutchIn},
            {"revs", cue_->revs},
            {"revsUp", cue_->revsUp}};
}

int RaceModel::jumpPenalty() const {
    if (!state_ || !state_->jumped)
        return 0;
    return static_cast<int>(state_->bigPenalty ? kBigJumpPenalty : kJumpPenalty);
}

QVariantMap RaceModel::out() const {
    if (!state_ || state_->phase != RaceState::Phase::Finished)
        return {};
    for (const RaceState::Standing& it : state_->order)
        if (it.player && (it.out || it.disqualified))
            return {{"title",
                     it.disqualified ? QStringLiteral("Disqualified") : QStringLiteral("Retired \u00b7 DNF")},
                    {"why", it.why ? QString::fromStdString(hud::outWords(*it.why)) : QString()}};
    return {};
}

QString RaceModel::phase() const {
    if (!state_)
        return {};
    switch (state_->phase) {
    case RaceState::Phase::Lights:
        return QStringLiteral("lights");
    case RaceState::Phase::Racing:
        return QStringLiteral("racing");
    case RaceState::Phase::Finished:
        return QStringLiteral("finished");
    }
    return {};
}

QVariantList RaceModel::results() const {
    if (!state_)
        return {};
    const std::vector<std::string> codes = raceCodes(state_->results.size(), kPlayerCode);
    QVariantList out;
    for (const RaceResult& result : state_->results) {
        QVariantMap row = driver(codes, result.car, result.player);
        row["place"] =
            result.out || result.disqualified ? QStringLiteral("—") : QString::number(out.size() + 1);
        row["time"] = timeOf(result);
        row["best"] = result.best ? QString::fromStdString(hud::formatLapTime(result.best)) : QString();
        row["out"] = result.out || result.disqualified;
        out.push_back(row);
    }
    return out;
}

QVariantList RaceModel::grid(const PlayerSettings& settings) {
    const RaceSetup setup = raceSetup(settings);
    const auto drivers = static_cast<std::size_t>(setup.opponents);
    std::vector<std::size_t> order(drivers);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [](std::size_t a, std::size_t b) {
        return driverProfiles()[a].pace > driverProfiles()[b].pace;
    });
    if (setup.order == RaceSetup::Order::Reversed)
        std::ranges::reverse(order);
    const std::vector<std::string> codes = raceCodes(drivers, kPlayerCode);
    QVariantList out;
    for (const std::size_t car : order)
        out.push_back(driver(codes, car, false));
    const QVariantMap player = driver(codes, 0, true);
    switch (setup.place) {
    case RaceSetup::Place::Front:
        out.push_front(player);
        break;
    case RaceSetup::Place::Middle:
        out.insert(static_cast<qsizetype>(drivers / 2), player);
        break;
    case RaceSetup::Place::Back:
        out.push_back(player);
        break;
    case RaceSetup::Place::Random:
        break;
    }
    return out;
}

} // namespace lcd
