#include "app/race_model.hpp"

#include "content/player_settings.hpp"
#include "core/js_text.hpp"
#include "hud/hud_format.hpp"
#include "hud/qualifying_words.hpp"
#include "sim/drive_state.hpp"

#include <QVariantMap>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <utility>

namespace lcd {

namespace {

/// A card's way out, at the end of its time (ms)
constexpr double kCardLeavesMs = 360.0;

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

QString compoundOf(CompoundSlot tyres) {
    return QString::fromLatin1(kCompoundSlotNames[static_cast<std::size_t>(tyres)]);
}

/// Whole seconds when whole, else one decimal
QString secondsOf(double seconds) {
    return QString::number(std::round(seconds * 10.0) / 10.0);
}

QString forecastText(const hud::BattleForecast& forecast) {
    using Kind = hud::BattleForecast::Kind;
    switch (forecast.kind) {
    case Kind::Attacking:
        return QStringLiteral("Attacking");
    case Kind::PullingAway:
        return QStringLiteral("Pulling away");
    case Kind::Stable:
        return QStringLiteral("Gap stable");
    case Kind::Closing:
        break;
    }
    const QString closing = QStringLiteral("Closing %1 s/lap").arg(text(js::toFixed(forecast.rate, 2)));
    return forecast.laps ? closing + QStringLiteral(" · catch in %1 lap%2")
                                         .arg(*forecast.laps)
                                         .arg(*forecast.laps == 1 ? "" : "s")
                         : closing;
}

} // namespace

std::optional<RaceCue> RaceModel::update(const DriveState& car, const std::array<double, 2>& launchRevs,
                                         const PlayerSettings& settings, const RaceDrivers& drivers,
                                         double nowMs, bool waits) {
    using Phase = RaceState::Phase;
    const hud::SpeedUnit unit = settings.speedUnit == "mph" ? hud::SpeedUnit::Mph : hud::SpeedUnit::Kmh;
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
    blueCalled_ = false;
    if (board && board->count && (!board_ || board_->count != board->count))
        tone = RaceCue::Count;
    else if (board_ && !board && state_ && before && before->formation && state_->phase == Phase::Racing)
        tone = RaceCue::Green;
    if (board != board_ || cue != cue_) {
        board_ = std::move(board);
        cue_ = cue;
        emit startChanged();
    }
    if (!state_) {
        clear();
        return tone;
    }
    if (before && state_ != before && state_->phase == Phase::Lights && before->phase != Phase::Lights)
        forget();
    showOrder(settings, drivers);
    const bool struck = std::exchange(strikes_, car.limits.strikes) != car.limits.strikes;
    if (state_ != before || struck)
        showResults();
    if (state_ != before)
        emit changed();
    showCall(settings);
    const hud::BlueFlagCue::Heard blue = showFlags(settings, std::abs(car.place.forwards) * 3.6, nowMs);
    blueCalled_ = blue == hud::BlueFlagCue::Heard::ChimeAndCall;
    if (blue != hud::BlueFlagCue::Heard::Nothing && !tone)
        tone = RaceCue::Blue;
    if (!waits)
        showFeed(state_ != before, settings.raceCards, !car.autopilot && hud::playerDrives(*state_), nowMs);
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
    forget();
    if (header_ != hud::RaceHeader{} || !window_.rows.empty()) {
        header_ = {};
        window_ = {};
        emit orderChanged();
    }
    if (!results_.isEmpty()) {
        results_.clear();
        emit resultsChanged();
    }
}

void RaceModel::forget() {
    events_ = {};
    cards_ = {};
    battles_ = {};
    lastLap_ = {};
    fight_.reset();
    if (!card_.isEmpty()) {
        card_.clear();
        emit cardChanged();
    }
    if (!battle_.isEmpty()) {
        battle_.clear();
        emit battleChanged();
    }
    if (!call_.isEmpty()) {
        call_.clear();
        emit callChanged();
    }
    blueCue_ = {};
    blueFor_.reset();
    if (!director_.isEmpty() || !toServe_.isEmpty()) {
        director_.clear();
        toServe_.clear();
        emit directorChanged();
    }
    if (!safetyCar_.isEmpty() || !flag_.isEmpty()) {
        safetyCar_.clear();
        flag_.clear();
        emit flagsChanged();
    }
    if (std::exchange(finalLap_, false))
        emit finalLapChanged();
}

void RaceModel::showOrder(const PlayerSettings& settings, const RaceDrivers& drivers) {
    const bool toLeader = settings.towerGaps == "leader";
    hud::RaceHeader header = hud::raceHeader(*state_);
    hud::OrderWindow window = hud::orderWindow(*state_, toLeader ? hud::GapsTo::Leader : hud::GapsTo::Player);
    if (drivers == drivers_ && toLeader == toLeader_ && header == header_ && window == window_)
        return;
    drivers_ = drivers;
    toLeader_ = toLeader;
    header_ = std::move(header);
    window_ = std::move(window);
    emit orderChanged();
}

void RaceModel::showResults() {
    QVariantMap now;
    if (state_->phase == RaceState::Phase::Finished && !state_->results.empty()) {
        const hud::ResultSheet sheet = hud::resultSheet(state_->results, state_->laps, state_->closed);
        constexpr std::array kTones{"plain", "lapped", "running", "lost"};
        QVariantList rows;
        QVariantMap mine;
        for (const hud::ResultSheet::Row& row : sheet.rows) {
            QVariantMap shown = drivers_.driver(row.car);
            shown["place"] = row.position;
            shown["gained"] = row.gained.value_or(0);
            shown["moved"] = row.gained.has_value();
            shown["laps"] = row.laps;
            shown["penalty"] = row.penalty > 0.0 ? "+" + secondsOf(row.penalty) + " s" : QString();
            shown["time"] = text(row.time);
            shown["tone"] = QString::fromLatin1(kTones[static_cast<std::size_t>(row.tone)]);
            shown["why"] = text(row.why);
            shown["best"] = text(row.best);
            shown["fastest"] = row.fastest;
            if (row.player)
                mine = shown;
            rows.append(shown);
        }
        mine["place"] = text(sheet.place);
        now = {{"rows", rows},
               {"out", text(sheet.out)},
               {"badge", text(sheet.badge)},
               {"laps", text(sheet.laps)},
               {"state", text(sheet.state)},
               {"closed", state_->closed},
               {"online", state_->online},
               {"mine", mine},
               {"detail", text(sheet.detail)},
               {"started", text(sheet.started)},
               {"disqualified", sheet.disqualified},
               {"limits", strikes_ > 0 ? QStringLiteral("Track limits %1").arg(strikes_) : QString()}};
    }
    if (now == results_)
        return;
    results_ = std::move(now);
    emit resultsChanged();
}

void RaceModel::showCall(const PlayerSettings& settings) {
    const hud::RaceMessages shows =
        settings.raceMessages == "penalties" ? hud::RaceMessages::Penalties : hud::RaceMessages::All;
    QVariantMap now;
    if (const RaceCall* call =
            state_->phase == RaceState::Phase::Lights ? nullptr : hud::firstCall(state_->calls, shows)) {
        struct Look {
            const char* kind;
            const char* badge;
            const char* tone;
            const char* icon;
        };
        constexpr std::array<Look, static_cast<std::size_t>(RaceCall::Kind::Ghosted) + 1> kLooks{
            {{"investigation", "Investigation", "warn", "search"},
             {"penalty", "Penalty", "bad", "penalty"},
             {"warning", "Warning", "warn", ""},
             {"noAction", "No action", "neutral", "info"},
             {"out", "Out", "bad", "damage"},
             {"flag", "Yellow flag", "warn", ""},
             {"green", "Green flag", "good", ""},
             {"note", "Race", "neutral", "info"},
             {"disqualified", "Disqualified", "bad", "penalty"},
             {"toPits", "To the pits", "warn", "pitLane"},
             {"removed", "Removed", "bad", "penalty"},
             {"driveThrough", "Penalty", "bad", "pitLane"},
             {"stopGo", "Penalty", "bad", "pitLane"},
             {"served", "Race", "neutral", "info"},
             {"rescinded", "Race", "neutral", "info"},
             {"message", "Message", "neutral", "info"},
             {"ghosted", "Race", "neutral", "info"}}};
        static_assert(kLooks.back().kind != nullptr);
        const Look& look = kLooks[static_cast<std::size_t>(call->kind)];
        const hud::RaceCallText words =
            hud::raceCallText(*call, drivers_.isPlayer(call->car),
                              [this](std::size_t car) { return drivers_.code(car).toStdString(); });
        const std::string drawn =
            call->kind == RaceCall::Kind::Flag ? hud::flagNameOf(call->flag) : std::string();
        const char* const badge = drawn == "doubleYellow" ? "Double yellow"
                                  : drawn == "red"        ? "Red flag"
                                  : drawn == "chequered"  ? "Chequered flag"
                                                          : look.badge;
        const char* const flag = call->kind == RaceCall::Kind::Warning ? "blackWhite"
                                 : call->kind == RaceCall::Kind::Green ? "green"
                                                                       : drawn.c_str();
        now = {{"id", static_cast<int>(call->id)},
               {"kind", QString::fromLatin1(look.kind)},
               {"tone", QString::fromLatin1(look.tone)},
               {"icon", QString::fromLatin1(look.icon)},
               {"flag", QString::fromLatin1(flag)},
               {"urgent", QString::fromLatin1(look.tone) == "bad"},
               {"badge", QString::fromLatin1(badge)},
               {"text", text(words.text)},
               {"detail", text(words.detail)}};
    }
    if (now == call_)
        return;
    call_ = std::move(now);
    emit callChanged();
}

hud::BlueFlagCue::Heard RaceModel::showFlags(const PlayerSettings& settings, double speed, double nowMs) {
    // So long a new blue flag is big
    constexpr double kFreshMs = 2000.0;
    const hud::RaceMessages shows =
        settings.raceMessages == "penalties" ? hud::RaceMessages::Penalties : hud::RaceMessages::All;
    QVariantMap safety;
    if (state_->safetyCar) {
        const hud::SafetyCarPlate plate = hud::safetyCarPlate(*state_->safetyCar);
        safety = {{"flag", "doubleYellow"},
                  {"tone", "warn"},
                  {"badge", text(plate.word)},
                  {"spare", text(plate.spare)},
                  {"tooFast", plate.tooFast},
                  {"text", text(plate.cue)},
                  {"ring", plate.danger ? "bad" : "warn"},
                  {"urgent", plate.danger}};
    }
    const auto plateOf = [](const hud::DirectorPlate& plate, const char* tone, const char* icon) {
        return QVariantMap{{"flag", text(plate.flag)},
                           {"icon", QString::fromLatin1(icon)},
                           {"tone", QString::fromLatin1(tone)},
                           {"badge", text(plate.word)},
                           {"spare", text(plate.speed)},
                           {"tooFast", plate.tooFast},
                           {"text", text(plate.text)},
                           {"ring", QString::fromLatin1(tone)},
                           {"urgent", plate.urgent}};
    };
    QVariantMap director;
    if (const auto& out = state_->directorFlag) {
        const hud::DirectorPlate plate = hud::directorPlate(*out, speed);
        director = plateOf(plate,
                           plate.urgent                                                   ? "bad"
                           : out->kind == RaceState::DirectorFlag::Kind::FullCourseYellow ? "warn"
                                                                                          : "neutral",
                           "");
    }
    const QVariantMap serve =
        state_->toServe ? plateOf(hud::directorPlate(*state_->toServe), "warn", "pitLane") : QVariantMap();
    if (director != director_ || serve != toServe_) {
        director_ = std::move(director);
        toServe_ = serve;
        emit directorChanged();
    }
    // That one is a yellow already
    const Yellow yellow = state_->directorFlag ? Yellow::None : state_->yellow;
    const std::optional<BlueFlags::Shown>& blue = state_->blue;
    const auto whose = blue ? std::optional(blue->car) : std::nullopt;
    if (std::exchange(blueFor_, whose) != whose)
        blueSince_ = nowMs;
    const bool fresh =
        blue && nowMs - blueSince_ < kFreshMs && state_->yellow == Yellow::None && !state_->safetyCar;
    QVariantMap flag;
    if (fresh || (call_.isEmpty() && !state_->safetyCar))
        if (const auto chip = hud::flagChip(
                yellow, blue, shows, [this](std::size_t car) { return drivers_.code(car).toStdString(); })) {
            struct Look {
                const char* flag;
                const char* badge;
                const char* tone;
            };
            constexpr std::array<Look, 3> kLooks{{{"yellow", "Yellow flag", "warn"},
                                                  {"doubleYellow", "Double yellow", "warn"},
                                                  {"blue", "Blue flag", "info"}}};
            const Look& look = kLooks[static_cast<std::size_t>(chip->flag)];
            flag = {{"flag", QString::fromLatin1(look.flag)},
                    {"tone", QString::fromLatin1(look.tone)},
                    {"badge", QString::fromLatin1(look.badge)},
                    {"text", text(chip->text)},
                    {"ring", chip->urgent ? "warn" : look.tone},
                    {"urgent", chip->urgent},
                    {"big", fresh}};
        }
    if (safety != safetyCar_ || flag != flag_) {
        safetyCar_ = std::move(safety);
        flag_ = std::move(flag);
        emit flagsChanged();
    }
    return blueCue_.update(nowMs / 1000.0,
                           state_->phase == RaceState::Phase::Racing ? blue : std::nullopt);
}

void RaceModel::showFeed(bool fresh, bool cards, bool own, double nowMs) {
    // What happens is seen with the cards off too, so that turning them on doesn't tell it all at once
    if (fresh) {
        cards_.push(events_.update(*state_, nowMs), nowMs);
        fight_ = battles_.update(*state_, nowMs, own);
    }
    QVariantMap card;
    if (const auto& shown = cards_.current(nowMs, !state_->calls.empty()); shown && cards) {
        using Kind = hud::RaceEvent::Kind;
        const hud::RaceEvent& event = shown->event;
        constexpr std::array kKinds{"pitStop", "fastestLap", "newLeader", "retired", "winner"};
        QString detail;
        if (event.kind == Kind::NewLeader)
            detail = QStringLiteral("Lap %1").arg(event.lap);
        else if (event.kind == Kind::FastestLap)
            detail = text(hud::formatLapTime(event.lapMs));
        else if (event.kind == Kind::PitStop && event.stationary)
            detail = text(js::toFixed(*event.stationary, 1)) + " s";
        card = drivers_.driver(event.car);
        card["id"] = static_cast<int>(shown->id);
        card["kind"] = QString::fromLatin1(kKinds[static_cast<std::size_t>(event.kind)]);
        card["detail"] = detail;
        card["compound"] = event.kind == Kind::PitStop ? compoundOf(event.tyres) : QString();
        card["leaving"] = nowMs - shown->since > hud::RaceCards::kShown - kCardLeavesMs;
    }
    if (card != card_) {
        card_ = std::move(card);
        emit cardChanged();
    }
    QVariantMap battle;
    if (fight_ && cards)
        battle = {{"id", static_cast<int>(fight_->id)},
                  {"title", QStringLiteral("Battle for P%1").arg(fight_->position)},
                  {"ahead", drivers_.driver(fight_->ahead)},
                  {"behind", drivers_.driver(fight_->behind)},
                  {"gap", "+" + text(hud::formatGap(fight_->gap, true))},
                  {"forecast", fight_->forecast ? forecastText(*fight_->forecast) : QString()}};
    if (battle != battle_) {
        battle_ = std::move(battle);
        emit battleChanged();
    }
    if (const bool last = lastLap_.update(state_.get(), nowMs); last != finalLap_) {
        finalLap_ = last;
        emit finalLapChanged();
    }
}

QVariantMap RaceModel::header() const {
    constexpr std::array kFlags{"none", "green", "finalLap", "finish", "disqualified",
                                "retired", "yellow", "doubleYellow", "yellow", "blue"};
    return {{"flag", QString::fromLatin1(kFlags[static_cast<std::size_t>(header_.flag)])},
            {"word", text(header_.word)},
            {"note", text(header_.note)},
            {"counter", text(header_.counter)},
            {"of", text(header_.of)},
            {"lastLap", header_.lastLap}};
}

QVariantList RaceModel::order() const {
    QVariantList out;
    for (const hud::OrderRow& row : window_.rows) {
        QVariantMap shown = drivers_.driver(row.car);
        shown["position"] = row.position;
        shown["out"] = row.out;
        shown["finished"] = row.finished;
        shown["penalty"] = row.penalty > 0.0 ? "+" + secondsOf(row.penalty) + " s" : QString();
        shown["compound"] = compoundOf(row.tyres);
        shown["trend"] = row.trend;
        shown["gap"] = text(row.gap);
        shown["last"] = text(row.last);
        out.append(shown);
    }
    return out;
}

QString RaceModel::lapLine() const {
    if (!state_)
        return {};
    const QString lap = QStringLiteral("Lap %1").arg(state_->lap);
    if (const auto clock = hud::raceClock(*state_))
        return lap + QStringLiteral(" · ") + text(*clock);
    return state_->laps ? lap + QStringLiteral(" of %1").arg(*state_->laps) : lap;
}

QString RaceModel::placeLine() const {
    if (!state_ || state_->position == 0)
        return {};
    return QStringLiteral("P%1 of %2").arg(state_->position).arg(state_->order.size());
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

int RaceModel::startsIn() const {
    return state_ && state_->gridFor ? static_cast<int>(std::ceil(*state_->gridFor)) : 0;
}

QVariantList RaceModel::qualifiers() const {
    QVariantList out;
    if (startsIn() == 0)
        return out;
    std::vector<std::optional<double>> laps;
    for (const RaceState::Qualifier& of : state_->qualifiers)
        laps.push_back(of.lap);
    const std::vector<std::string> words = hud::qualifierLaps(laps);
    for (std::size_t i = 0; i < words.size(); i++) {
        const RaceState::Qualifier& of = state_->qualifiers[i];
        out.append(QVariantMap{{"code", drivers_.code(of.car)},
                               {"player", of.player},
                               {"lap", QString::fromStdString(words[i])}});
    }
    return out;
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
    const RaceDrivers names = RaceDrivers::of(settings, drivers + 1);
    QVariantList out;
    for (const std::size_t car : order)
        out.push_back(names.driver(car));
    const QVariantMap player = names.driver(drivers);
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
