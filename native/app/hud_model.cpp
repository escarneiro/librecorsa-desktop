#include "app/hud_model.hpp"

#include "app/race_drivers.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/damage_words.hpp"
#include "hud/pit_sheets.hpp"
#include "hud/qualifying_words.hpp"
#include "hud/race_feed.hpp"
#include "hud/race_tables.hpp"
#include "sim/drive_state.hpp"
#include "sim/race.hpp"
#include "sim/track.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace lcd {

namespace {

bool same(const hud::BladeReadings& a, const hud::BladeReadings& b) {
    return a.speed == b.speed && a.speedUnit == b.speedUnit && a.gear == b.gear && a.shift == b.shift &&
           a.ledOn == b.ledOn && a.ledTone == b.ledTone && a.delta == b.delta && a.deltaTone == b.deltaTone &&
           a.deltaBar == b.deltaBar && a.deltaGaining == b.deltaGaining && a.rpm == b.rpm && a.rpmBar == b.rpmBar &&
           a.rpmTone == b.rpmTone && a.lapClock == b.lapClock && a.lapInvalid == b.lapInvalid && a.tag == b.tag &&
           a.last == b.last && a.lastInvalid == b.lastInvalid && a.lastMark == b.lastMark && a.best == b.best && a.bestTone == b.bestTone &&
           a.optimal == b.optimal && a.optimalKnown == b.optimalKnown && a.predicted == b.predicted &&
           a.predictedTone == b.predictedTone && a.predictedTrend == b.predictedTrend;
}

} // namespace

static bool sameView(const hud::BladeMapView& a, const hud::BladeMapView& b) {
    return a.local == b.local && a.viewBox == b.viewBox && a.width == b.width && a.height == b.height &&
           a.unitsPerPx == b.unitsPerPx && a.rotation == b.rotation && a.car == b.car && a.radius == b.radius &&
           a.startLine == b.startLine;
}

HudModel::HudModel(const Track& track, std::array<double, 2> revRange, QObject* parent)
    : QObject(parent), revRange_(revRange), tracker_(track.length()) {
    setContent(track, revRange);
}

void HudModel::setContent(const Track& track, std::array<double, 2> revRange) {
    revRange_ = revRange;
    tracker_ = LapDeltaTracker(track.length());
    trackLength_ = track.length();
    pointToPoint_ = track.data().pointToPoint.has_value();
    map_ = hud::buildHudMap(track);
    mapPath_ = QString::fromStdString(map_.path);
    progress_ = 0.0;
    view_ = map_.points.empty() ? hud::BladeMapView{} : hud::bladeMap(map_, progress_, mapLocal_);
    lapRun_.reset();
    lapBase_ = 0;
    wrongWayWatch_ = {};
    fuelUse_ = {};
    lowFuelWatch_ = {};
    wrongWay_ = false;
    lowFuel_.reset();
    emit noticesChanged();
    damageAlerts_ = {};
    alertEnds_ = 0.0;
    limits_.reset();
    emit limitsChanged();
    hide();
    emit mapChanged();
    emit mapMoved();
}

void HudModel::setMapLocal(bool local) {
    if (local == mapLocal_)
        return;
    mapLocal_ = local;
    if (!map_.points.empty())
        view_ = hud::bladeMap(map_, progress_, local);
    emit mapChanged();
    emit mapMoved();
}

void HudModel::setNoticesCompact(bool compact) {
    if (compact == noticesCompact_)
        return;
    noticesCompact_ = compact;
    emit noticesCompactChanged();
}

double HudModel::mapRotation() const {
    return view_.rotation.empty() ? 0.0 : std::stod(view_.rotation);
}

QVariantList HudModel::mapStart() const {
    return {view_.startLine[0], view_.startLine[1], view_.startLine[2], view_.startLine[3]};
}

void HudModel::updatePit(const DriveState& car) {
    static constexpr std::array kTones{"neutral", "info", "good", "warn", "bad"};
    const auto tone = [](hud::PitPill::Tone t) {
        return QString::fromLatin1(kTones[static_cast<std::size_t>(t)]);
    };
    QVariantMap pit;
    if (const auto pill = car.pit
                              ? hud::pitPill(*car.pit, car.place.forwards * 3.6, unit_, limiterKey_,
                                             car.race && car.race->laps && *car.race->laps - car.race->lap <= 1)
                              : std::nullopt) {
        const std::string_view compound = kCompoundSlotNames[static_cast<std::size_t>(pill->compound)];
        pit = {{"tone", tone(pill->tone)},
               {"ring", tone(pill->ring)},
               {"badge", text(pill->badge)},
               {"done", pill->done},
               {"line", text(pill->line)},
               {"side", text(pill->side)},
               {"key", text(pill->key)},
               {"fault", pill->fault},
               {"urgent", pill->urgent},
               {"work", pill->work.value_or(-1.0)},
               {"compound", pill->work ? text(std::string(compound)) : QString()}};
    }
    if (pit != pit_) {
        pit_ = std::move(pit);
        emit pitChanged();
    }
    QVariantMap qualifying;
    if (car.qualifying) {
        const hud::QualifyingLine line = hud::qualifyingLine(*car.qualifying);
        qualifying = {{"lastLap", car.qualifying->lastLap},
                      {"line", text(line.line)},
                      {"best", text(line.best)},
                      {"hasBest", car.qualifying->best.has_value()}};
    }
    if (qualifying != qualifying_) {
        qualifying_ = std::move(qualifying);
        emit qualifyingChanged();
    }
    QVariantMap recovery;
    if (const auto words = car.recovery ? hud::recoveryWords(*car.recovery) : std::nullopt)
        recovery = {{"title", text(words->title)},
                    {"detail", text(words->detail)},
                    {"tow", text(words->tow)},
                    {"alarm", words->alarm},
                    {"towed", words->towed},
                    {"stalled", words->stalled},
                    {"hold", car.recovery->hold}};
    if (recovery != recovery_) {
        recovery_ = std::move(recovery);
        emit recoveryChanged();
    }
}

void HudModel::updateLimits(const DriveState& car, const RaceDrivers& drivers) {
    const bool waits = car.race != nullptr && car.race->phase == RaceState::Phase::Lights;
    std::optional<hud::PassOwed> owed;
    if (car.race != nullptr && car.race->owed)
        owed = {*car.race->owed, drivers.code(car.race->owed->car).toStdString()};
    auto notice = waits ? std::nullopt
                        : hud::limitsNotice(car.limits, car.place.offTrack, car.race != nullptr, messages_,
                                            owed);
    hud::LimitsFoot foot = hud::limitsFoot(car.limits);
    if (notice == limits_ && foot == limitsFoot_)
        return;
    limits_ = std::move(notice);
    limitsFoot_ = std::move(foot);
    emit limitsChanged();
}

QVariantMap HudModel::limits() const {
    using Kind = hud::LimitsNotice::Kind;
    using Call = LimitsCall::Kind;
    if (!limits_)
        return {};
    const hud::LimitsNotice& n = *limits_;
    // Of the badge: its tone, and an icon or a flag
    struct Look {
        const char* tone;
        const char* icon;
        const char* flag;
    };
    const Look look = [&]() -> Look {
        if (n.kind == Kind::GiveBack)
            return {"warn", n.passed != Yellow::None ? "" : n.place ? "overtake" : "trackLimits",
                    n.passed == Yellow::Double   ? "doubleYellow"
                    : n.passed == Yellow::Single ? "yellow"
                                                 : ""};
        if (n.kind == Kind::OffTrack)
            return {"warn", "trackLimits", ""};
        switch (n.call) {
        case Call::Warning:
        case Call::FinalWarning:
            return {"warn", "", "blackWhite"};
        case Call::Penalty:
            return {"bad", "penalty", ""};
        case Call::Disqualified:
            return {"bad", "", "black"};
        case Call::LapDeleted:
            return {"bad", "trackLimits", ""};
        case Call::Cleared:
            return {"good", "success", ""};
        case Call::NoAdvantage:
            break;
        }
        return {"neutral", "info", ""};
    }();
    const hud::LimitsMeter meter = n.meter.value_or(hud::LimitsMeter{});
    constexpr std::array kKinds{"giveBack", "call", "offTrack"};
    return {{"kind", QString::fromLatin1(kKinds[static_cast<std::size_t>(n.kind)])},
            {"tone", QString::fromLatin1(look.tone)},
            {"icon", QString::fromLatin1(look.icon)},
            {"flag", QString::fromLatin1(look.flag)},
            {"urgent", QString::fromLatin1(look.tone) == "bad"},
            {"badge", text(n.badge)},
            {"text", text(n.text)},
            {"detail", text(n.detail)},
            {"points", text(meter.points)},
            {"pips", meter.of},
            {"filled", meter.filled},
            {"left", text(n.left)},
            {"progress", n.progress}};
}

QVariantMap HudModel::limitsFoot() const {
    return {{"penalty", text(limitsFoot_.penalty)},
            {"count", text(limitsFoot_.count)},
            {"any", limitsFoot_.any},
            {"squares", limitsFoot_.squares},
            {"filled", limitsFoot_.filled}};
}

void HudModel::updateDamage(const DriveState& car, std::uint64_t runId, double nowMs) {
    // No car without a roof can be driven yet
    constexpr bool kOpen = false;
    constexpr double kAlertMs = 4000.0;
    if (car.damage != shownDamage_) {
        shownDamage_ = car.damage;
        damage_.clear();
        if (const auto& d = car.damage) {
            QVariantList corners;
            QVariantList flats;
            for (std::size_t i = 0; i < kWheels; i++) {
                corners.append(d->suspension[i]);
                flats.append(d->punctured[i]);
            }
            damage_ = {{"front", d->front},
                       {"rear", d->rear},
                       {"left", d->left},
                       {"right", d->right},
                       {"corners", corners},
                       {"flats", flats},
                       {"puncture", d->anyPunctured()},
                       {"overall", d->out ? QStringLiteral("Out") : text(js::text(js::round(d->overall * 100.0)) + "%")},
                       {"tone", d->out || d->overall >= 0.7 ? "loss"
                                : d->overall >= 0.35        ? "caution"
                                                            : "fog"},
                       {"worst", text(hud::worstPart(*d, kOpen))}};
        }
        emit damageChanged();
    }

    QVariantMap alert = damageAlert_;
    if (std::exchange(alertRun_, runId) != runId || !car.damage || nowMs >= alertEnds_)
        alert.clear();
    if (const auto news = damageAlerts_.update(car.damage, nowMs)) {
        const hud::DamageAlertWords words = hud::damageAlertWords(*news, kOpen);
        alert = {{"badge", text(words.badge)},
                 {"title", text(words.title)},
                 {"detail", text(words.detail)},
                 {"icon", words.puncture ? "puncture" : "damage"},
                 {"critical", news->critical}};
        alertEnds_ = nowMs + kAlertMs;
    }
    if (alert != damageAlert_) {
        damageAlert_ = std::move(alert);
        emit damageAlertChanged();
    }
}

void HudModel::updateNotices(const DriveState& car, std::uint64_t runId, double nowMs) {
    hud::WrongWayWatch::Frame f;
    f.nowMs = nowMs;
    f.s = car.place.s;
    f.lapLength = trackLength_;
    f.speed = car.place.forwards;
    f.onRoad = !car.place.offTrack;
    // Nobody to warn on the autopilot, in the pit lane, and a hill climb is driven back down
    f.active = !car.autopilot && !pointToPoint_ && !car.place.pit;
    f.runId = runId;
    const bool wrongWay = wrongWayWatch_.update(f);

    // To 2 places, as the web's telemetry has it
    const double fuel = js::round(car.fuel * 100.0) / 100.0;
    fuelUse_.update(runId, car.times.lap, fuel);
    const RaceState* race = car.race.get();
    const auto lowFuel = lowFuelWatch_.update(nowMs, fuel, fuelUse_.perLap(), runId,
                                              hud::raceLapsToGo(race, car.place.s / trackLength_),
                                              race == nullptr || race->phase == RaceState::Phase::Racing);

    const bool sameFuel =
        lowFuel.has_value() == lowFuel_.has_value() &&
        (!lowFuel || (lowFuel->level == lowFuel_->level && lowFuel->lapsLeft == lowFuel_->lapsLeft));
    if (wrongWay == wrongWay_ && sameFuel)
        return;
    wrongWay_ = wrongWay;
    lowFuel_ = lowFuel;
    emit noticesChanged();
}

QString HudModel::lowFuel() const {
    if (!lowFuel_)
        return {};
    return lowFuel_->level == hud::LowFuel::Critical ? QStringLiteral("critical") : QStringLiteral("low");
}

QString HudModel::fuelLeft() const {
    return lowFuel_ ? text(js::toFixed(lowFuel_->lapsLeft, 1)) + QStringLiteral(" laps left") : QString();
}

void HudModel::update(const DriveState& car, std::uint64_t runId, double nowMs, const RaceDrivers& drivers) {
    updateNotices(car, runId, nowMs);
    updatePit(car);
    updateLimits(car, drivers);
    updateDamage(car, runId, nowMs);
    const LapTimes& times = car.times;
    // The delta as the web's HUD keeps it: no trace on the out-lap, where no lap is timed
    std::optional<double> deltaS;
    if (!times.outLap) {
        LapSample sample;
        sample.lapCount = times.lap;
        sample.lastLapTimeMs = times.last;
        sample.bestLapTimeMs = times.best;
        sample.trackDistanceM = car.place.s;
        sample.currentLapTimeMs = times.now;
        sample.runId = runId;
        tracker_.update(sample);
        deltaS = tracker_.delta(sample.trackDistanceM, sample.currentLapTimeMs);
    }

    hud::BladeInputs in;
    in.speedKmh = js::max(0.0, car.place.forwards * 3.6);
    in.gear = car.gear;
    in.rpm = js::round(car.engineRpm);
    in.revRange = revRange_;
    in.deltaS = deltaS;
    deltaS_ = deltaS;
    in.currentLapTimeMs = times.now;
    in.outLap = times.outLap;
    in.lastLapTimeMs = times.last;
    in.bestLapTimeMs = times.best;
    in.lastLapValid = times.lastCounts;
    in.lapInvalid = !times.counts;
    in.bestSectorTimesMs = times.bestSectors;
    in.unit = unit_;
    const hud::BladeReadings readings = hud::bladeReadings(in);

    // The car on the map, by its lap fraction (the web's `trackProgress`)
    if (!map_.points.empty()) {
        progress_ = car.place.s / trackLength_;
        const hud::BladeMapView view = hud::bladeMap(map_, progress_, mapLocal_);
        const bool turned = !sameView(view, view_);
        if (turned)
            view_ = view;
        if (updateMapCars(car.race.get(), drivers) || turned)
            emit mapMoved();
    }
    // The lap counted from the run's first (`displayLapNumber` over `useSessionLapBase`)
    if (lapRun_ != runId) {
        lapRun_ = runId;
        lapBase_ = std::max(0, times.lap - 1);
    } else if (times.lap - 1 < lapBase_) {
        lapBase_ = std::max(0, times.lap - 1);
    }
    // Tenths of a metre: the odometer changes only when the text does
    const QString odometer =
        QStringLiteral("%1 m of %2 · %3 m %4 · x %5 z %6")
            .arg(car.place.s, 0, 'f', 1)
            .arg(trackLength_, 0, 'f', 0)
            .arg(std::abs(car.place.lateral), 0, 'f', 1)
            .arg(car.place.lateral >= 0 ? QStringLiteral("right") : QStringLiteral("left"))
            .arg(car.pose.position.x, 0, 'f', 1)
            .arg(car.pose.position.z, 0, 'f', 1);
    if (odometer != odometer_) {
        odometer_ = odometer;
        emit odometerChanged();
    }
    const QString lapWord = times.outLap ? QStringLiteral("Out lap")
                                         : (pointToPoint_ ? QStringLiteral("Run %1") : QStringLiteral("Lap %1"))
                                               .arg(std::max(1, times.lap - lapBase_));
    if (shown_ && same(readings, r_) && lapWord == lapWord_)
        return;
    r_ = readings;
    lapWord_ = lapWord;
    shown_ = true;
    emit changed();
}

bool HudModel::updateMapCars(const RaceState* race, const RaceDrivers& drivers) {
    QVariantList now;
    if (race != nullptr) {
        const std::vector<hud::MapCar> cars = hud::mapCars(*race, trackLength_);
        std::vector<double> progress;
        for (const hud::MapCar& car : cars)
            progress.push_back(car.progress);
        const std::vector<hud::BladeDot> dots = hud::bladeDots(map_, progress_, mapLocal_, progress);
        for (std::size_t i = 0; i < cars.size(); i++) {
            const QString colour = drivers.colour(cars[i].car);
            now.append(QVariantMap{{"x", dots[i].at[0]},
                                   {"y", dots[i].at[1]},
                                   {"shown", dots[i].shown},
                                   {"position", cars[i].position},
                                   {"colour", colour},
                                   {"dark", hud::darkInkOn(colour.mid(1).toUInt(nullptr, 16))},
                                   {"out", cars[i].out},
                                   {"size", hud::dotNumberSize(cars[i].position, false)}});
        }
    }
    const int place = race != nullptr ? static_cast<int>(race->position) : 0;
    if (place == mapPlace_ && now == mapCars_)
        return false;
    mapPlace_ = place;
    mapCars_ = std::move(now);
    return true;
}

void HudModel::hide() {
    if (!shown_)
        return;
    shown_ = false;
    emit changed();
}

QColor HudModel::colour(hud::Tone tone) {
    switch (tone) {
    case hud::Tone::Chalk:
        return QColor(0xf5, 0xf7, 0xfa);
    case hud::Tone::Slate:
        return QColor(0x8e, 0x96, 0xaa);
    case hud::Tone::Gain:
    case hud::Tone::Green:
        return QColor(0x00, 0xe6, 0x76);
    case hud::Tone::Loss:
    case hud::Tone::Red:
        return QColor(0xff, 0x2a, 0x3c);
    case hud::Tone::Best:
        return QColor(0xb8, 0x45, 0xff);
    case hud::Tone::Caution:
    case hud::Tone::Yellow:
        return QColor(0xff, 0xb3, 0x00);
    case hud::Tone::Shift:
        break;
    }
    return QColor(0x00, 0xe5, 0xff);
}

QVariantList HudModel::leds() const {
    QVariantList list;
    for (std::size_t i = 0; i < r_.ledOn.size(); i++)
        list.append(r_.ledOn[i] ? colour(r_.ledTone[i]) : QColor(Qt::transparent));
    return list;
}

QString HudModel::tag() const {
    switch (r_.tag) {
    case hud::BladeReadings::Tag::Invalid:
        return "INVALID";
    case hud::BladeReadings::Tag::OutLap:
        return "OUT LAP";
    case hud::BladeReadings::Tag::OnPb:
        return "ON A PB";
    case hud::BladeReadings::Tag::None:
        break;
    }
    return {};
}

QColor HudModel::tagColor() const {
    switch (r_.tag) {
    case hud::BladeReadings::Tag::Invalid:
        return colour(hud::Tone::Loss);
    case hud::BladeReadings::Tag::OnPb:
        return colour(hud::Tone::Gain);
    case hud::BladeReadings::Tag::OutLap:
    case hud::BladeReadings::Tag::None:
        break;
    }
    return colour(hud::Tone::Slate);
}

} // namespace lcd
