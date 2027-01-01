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
#include "sim/pit_lane.hpp"
#include "sim/race.hpp"
#include "sim/track.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>

namespace lcd {

namespace {

bool sameCells(const hud::BladeReadings& a, const hud::BladeReadings& b) {
    return a.compound == b.compound && a.tyreLife == b.tyreLife && a.tyreLifeTone == b.tyreLifeTone &&
           a.tyres == b.tyres && a.fuel == b.fuel && a.fuelShort == b.fuelShort && a.fuelLaps == b.fuelLaps &&
           a.fuelLapsKnown == b.fuelLapsKnown && a.fuelMargin == b.fuelMargin &&
           a.fuelMarginShort == b.fuelMarginShort && a.traction == b.traction && a.abs == b.abs &&
           a.bias == b.bias && a.engineMap == b.engineMap;
}

QColor colourOf(const hud::Rgb& c) {
    const auto channel = [](double v) {
        return std::isfinite(v) ? static_cast<int>(js::max(0.0, js::min(255.0, v))) : 0;
    };
    return {channel(c.r), channel(c.g), channel(c.b)};
}

} // namespace

static bool sameView(const hud::BladeMapView& a, const hud::BladeMapView& b) {
    return a.local == b.local && a.viewBox == b.viewBox && a.width == b.width && a.height == b.height &&
           a.unitsPerPx == b.unitsPerPx && a.rotation == b.rotation && a.car == b.car && a.radius == b.radius &&
           a.startLine == b.startLine;
}

HudModel::HudModel(const Track& track, std::array<double, 2> revRange, QObject* parent)
    : QObject(parent), revRange_(revRange), recorder_(track.length(), track.data().turns),
      tracker_(track.length()) {
    setContent(track, revRange);
}

void HudModel::setContent(const Track& track, std::array<double, 2> revRange) {
    revRange_ = revRange;
    tracker_ = LapDeltaTracker(track.length());
    recorder_ = LapRecorder(track.length(), track.data().turns);
    closeLap();
    trackLength_ = track.length();
    track_ = &track;
    pointToPoint_ = track.data().pointToPoint.has_value();
    map_ = hud::buildHudMap(track);
    mapPath_ = QString::fromStdString(map_.path);
    mapPits_.clear();
    if (const auto& stored = track.data().pitLane)
        if (const auto lane = PitLane::build(*stored, track, track.data().pitBoxes))
            mapPits_ = QString::fromStdString(hud::mapLine(map_, lane->px, lane->pz));
    progress_ = 0.0;
    view_ = map_.points.empty() ? hud::BladeMapView{} : hud::bladeMap(map_, progress_, mapLocal_);
    tables_.clear();
    lapRun_.reset();
    lapBase_ = 0;
    wrongWayWatch_ = {};
    fuelUse_ = {};
    lowFuelWatch_ = {};
    wrongWay_ = false;
    lowFuel_.reset();
    inputOff_.clear();
    tyreAdvice_ = {};
    tyreCall_.clear();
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

double HudModel::mapHeading() const {
    return map_.points.empty() ? 0.0 : hud::mapHeading(map_, progress_) * 180.0 / std::numbers::pi;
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
    // A single-seater
    const bool isOpen = car.boost.has_value();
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
                       {"overall",
                        d->out ? QStringLiteral("Out") : text(js::text(js::round(d->overall * 100.0)) + "%")},
                       {"tone", d->out || d->overall >= 0.7 ? "loss"
                                : d->overall >= 0.35        ? "caution"
                                                            : "fog"},
                       {"worst", text(hud::worstPart(*d, isOpen))}};
        }
        emit damageChanged();
    }

    QVariantMap alert = damageAlert_;
    if (std::exchange(alertRun_, runId) != runId || !car.damage || nowMs >= alertEnds_)
        alert.clear();
    if (const auto news = damageAlerts_.update(car.damage, nowMs)) {
        const hud::DamageAlertWords words = hud::damageAlertWords(*news, isOpen);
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
    QVariantMap inputOff = inputOffOf(car);
    QVariantMap tyreCall = tyreCallOf(car, nowMs);
    if (wrongWay == wrongWay_ && sameFuel && inputOff == inputOff_ && tyreCall == tyreCall_)
        return;
    inputOff_ = std::move(inputOff);
    tyreCall_ = std::move(tyreCall);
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

void HudModel::updateInputs(const DriveState& car, std::uint64_t runId) {
    // Some 60 times a second at most: the trace holds so many changes, whatever the screen shows
    constexpr double kApartMs = 16.0;
    const double now = static_cast<double>(car.steps) * kVehicleStep * 1000.0;
    if (std::exchange(traceRun_, runId) != runId || now < traceNow_) {
        trace_.clear();
        sampledAt_ = now - kApartMs;
    } else if (now == traceNow_) {
        return;
    }
    traceNow_ = now;
    if (now - sampledAt_ >= kApartMs) {
        sampledAt_ = now;
        // The cuts to 3 places, as the web's telemetry has them
        const auto through = [](double left) {
            return 1.0 - js::round(js::max(0.0, 1.0 - left) * 1000.0) / 1000.0;
        };
        inputs_ = {.throttle = car.throttle,
                   .brake = car.brake,
                   .steering = car.pose.steering,
                   .steerInput = car.steerInput,
                   .throttleOut = car.throttle * through(car.traction),
                   .brakeOut = car.brake * through(car.brakes)};
        trace_.add(inputs_, now);
        clutch_ = std::clamp(car.clutch, 0.0, 1.0);
        steeringLock_ = car.steeringLock;
        tractionWorks_ = car.traction < 0.98;
        absWorks_ = car.brakes < 0.98;
    }
    emit inputsChanged();
}

QVariantMap HudModel::pedals() const {
    return {
        {"clutch", clutch_},
        {"throttle", inputs_.throttle},
        {"throttleOut", inputs_.throttleOut},
        {"tc", tractionWorks_},
        {"brake", inputs_.brake},
        {"brakeOut", inputs_.brakeOut},
        {"abs", absWorks_},
        {"steer", std::clamp(inputs_.steering, -1.0, 1.0)},
        {"angle", text(js::toFixed(std::abs(inputs_.steering * steeringLock_), 1)) + QStringLiteral("°")}};
}

void HudModel::updateForce(double nowMs) {
    constexpr double kApartMs = 100.0;
    if (!reading_) {
        if (!force_.isEmpty()) {
            force_.clear();
            emit forceChanged();
        }
        return;
    }
    if (!force_.isEmpty() && nowMs - forceShownAt_ < kApartMs)
        return;
    forceShownAt_ = nowMs;
    const ForceReading& r = *reading_;
    const double force = std::clamp(r.force, -1.0, 1.0);
    const auto percent = [](double share) {
        return QString::number(static_cast<int>(js::round(share * 100.0))) + QStringLiteral("%");
    };
    QVariantMap now{
        {"force", force},
        {"clips", r.clips},
        {"peak", std::min(1.0, r.peak)},
        {"amount", (force >= 0.0 ? QStringLiteral("+") : QStringLiteral("-")) + percent(std::abs(force))},
        {"peakText", percent(r.peak)},
        {"suggested", r.suggested.value_or(0.0)},
        {"suggestion", r.suggested ? QStringLiteral("Set this car to ") + percent(*r.suggested) : QString()}};
    if (now == force_)
        return;
    force_ = std::move(now);
    emit forceChanged();
}

void HudModel::countFrame(double nowMs) {
    if (frameRate_.add(nowMs))
        emit frameRateChanged();
}

void HudModel::forgetFrames() {
    if (!frameRate_.rate())
        return;
    frameRate_.reset();
    emit frameRateChanged();
}

QString HudModel::frameRate() const {
    return frameRate_.rate() ? text(js::text(*frameRate_.rate())) + QStringLiteral(" FPS")
                             : QStringLiteral("--");
}

void HudModel::update(const DriveState& car, std::uint64_t runId, double nowMs, const RaceDrivers& drivers) {
    updateNotices(car, runId, nowMs);
    updatePit(car);
    updateLimits(car, drivers);
    updateDamage(car, runId, nowMs);
    updateInputs(car, runId);
    updateForce(nowMs);
    updateSplits(car.race.get(), drivers);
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
    in.deltaLapTimeMs = tracker_.referenceLap();
    deltaS_ = deltaS;
    in.currentLapTimeMs = times.now;
    in.outLap = times.outLap;
    in.lastLapTimeMs = times.last;
    in.bestLapTimeMs = times.best;
    in.lastLapValid = times.lastCounts;
    in.lapInvalid = !times.counts;
    in.bestSectorTimesMs = times.bestSectors;
    in.sectorTimesMs = times.sectors;
    in.currentSector = track_->sampleAt(car.place.s).sector;
    in.unit = unit_;
    in.temperature = temperature_;
    for (std::size_t i = 0; i < kWheels; i++) {
        in.tyreTemps[i] = car.tyres[i].temp;
        in.tyreWear[i] = car.tyres[i].wearPct;
        in.punctured[i] = car.damage && car.damage->punctured[i];
    }
    in.tyreWindow = car.tyreWindow;
    in.compound = car.compound;
    // To 2 places, as the web's telemetry has it
    in.fuel = js::round(car.fuel * 100.0) / 100.0;
    in.fuelPerLap = in.fuel > 0.0 ? fuelUse_.perLap() : std::nullopt;
    const auto dialAt = [&](TunerDial dial) { return tuner_[static_cast<std::size_t>(dial)]; };
    in.tractionLevel = dialAt(TunerDial::TractionLevel).value_or(0.0);
    in.absLevel = dialAt(TunerDial::AbsLevel).value_or(0.0);
    in.brakeBias = dialAt(TunerDial::BrakeBiasPct).value_or(0.0);
    in.engineMap = dialAt(TunerDial::EngineMap).value_or(1.0);
    in.tractionCuts = car.traction < 0.98;
    in.absCuts = car.brakes < 0.98;
    if (energyRun_ != runId) {
        energyRun_ = runId;
        energy_.reset();
    }
    if (car.motor)
        in.energy = {car.motor->charge,
                     energy_.update(hud::energyStateOf(car.motor->power, car.throttle, car.brake, in.speedKmh,
                                                       car.boost ? &*car.boost : nullptr),
                                    nowMs),
                     car.boost, car.energyMode};
    updatePower(car, in.energy ? in.energy->state : hud::EnergyState::Neutral, nowMs);
    if (const RaceState* race = car.race.get()) {
        hud::BladeInputs::Race& r = in.race.emplace();
        for (const RaceState::Standing& entry : race->order)
            if (entry.best && *entry.best > 0.0 && (!r.best || *entry.best < *r.best))
                r.best = entry.best;
        r.running = race->phase == RaceState::Phase::Racing;
        if (race->laps)
            r.laps = static_cast<int>(*race->laps);
        r.lap = static_cast<int>(race->lap);
        r.progress = car.place.s / trackLength_;
    }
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
    updateLap(car, runId);
    updateSuspension(car);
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
    const double rpm = std::exchange(rpm_, in.rpm);
    const bool same = lapWord == lapWord_ && (!parts_ || rpm == rpm_);
    lapWord_ = lapWord;
    updateParts(car, runId, nowMs, drivers);
    tables_.update(car, in,
                   {.runId = runId,
                    .fuelPerLap = fuelUse_.perLap(),
                    .temperature = temperature_,
                    .pressure = pressure_,
                    .tuner = tuner_,
                    .lapLength = trackLength_,
                    .shown = parts_,
                    .drivers = drivers});
    games_.update(car, in,
                  {.runId = runId,
                   .nowMs = nowMs,
                   .lap = std::max(1, times.lap - lapBase_),
                   .seconds = driven_,
                   .lapLength = trackLength_,
                   .fuelPerLap = in.fuelPerLap,
                   .drivers = drivers,
                   .radar = radar_});
    others_.update(car, in,
                   {.runId = runId,
                    .nowMs = nowMs,
                    .lap = std::max(1, times.lap - lapBase_),
                    .seconds = driven_,
                    .lapLength = trackLength_,
                    .drivers = drivers,
                    .radar = radar_,
                    .book = tables_.book(),
                    .track = *track_,
                    .force = reading_,
                    .pressure = pressure_});
    if (shown_ && readings == r_ && same && car.compound == compound_)
        return;
    const bool cells = !sameCells(readings, r_) || car.compound != compound_;
    r_ = readings;
    compound_ = car.compound;
    shown_ = true;
    if (cells)
        emit cellsChanged();
    emit changed();
}

void HudModel::setLayout(const std::string& layout) {
    parts_ = layout != "blade";
    games_.setLayout(layout);
    others_.setLayout(layout);
}

QVariantList HudModel::revLights(int lights) const {
    QVariantList list;
    if (parts_)
        for (const std::optional<hud::Tone>& light : hud::revStrip(rpm_, revRange_, lights))
            list.append(light ? colour(*light) : QColor(Qt::transparent));
    return list;
}

QString HudModel::revs() const {
    return text(hud::spacedRevs(rpm_));
}

double HudModel::revDial() const {
    return hud::revDial(rpm_, revRange_[1]);
}

QString HudModel::pressureUnit() const {
    return pressure_ == hud::PressureUnit::Psi ? QStringLiteral("psi") : QStringLiteral("bar");
}

void HudModel::updateParts(const DriveState& car, std::uint64_t runId, double nowMs,
                           const RaceDrivers& drivers) {
    // The clock runs whatever is shown. A longer wait than this between two frames was a pause (ms)
    constexpr double kPause = 1000.0;
    if (drivenRun_ != runId) {
        drivenRun_ = runId;
        driven_ = 0.0;
    } else if (drivenAt_ && nowMs - *drivenAt_ < kPause) {
        driven_ += js::max(0.0, nowMs - *drivenAt_) / 1000.0;
    }
    drivenAt_ = nowMs;
    if (!parts_)
        return;

    const hud::SessionStrip strip = hud::sessionStrip(
        car.race.get(), car.qualifying ? car.qualifying->left : driven_, lapWord_.toStdString());
    QVariantMap line{{"clock", text(strip.clock)},   {"flag", text(strip.flag)},
                     {"colour", colour(strip.tone)}, {"chequered", strip.chequered},
                     {"lap", text(strip.lap)},       {"lastLap", strip.lastLap}};
    QVariantList road;
    if (car.race)
        for (const hud::RoadRow& row :
             hud::roadRows(*car.race, trackLength_, car.times.best ? car.times.best : car.times.last))
            road.append(QVariantMap{{"position", row.position},
                                    {"code", drivers.code(row.car)},
                                    {"colour", drivers.colour(row.car)},
                                    {"player", row.player},
                                    {"gap", text(row.gap)},
                                    {"laps", text(row.laps)},
                                    {"change", text(row.change)},
                                    {"trend", row.trend}});
    std::array<bool, kWheels> flat{};
    if (car.damage)
        flat = car.damage->punctured;
    QVariantList tyres;
    for (const hud::TyreBlock& block :
         hud::tyreBlocks(car.tyres, car.tyreWindow, flat, temperature_, pressure_))
        tyres.append(QVariantMap{{"temp", text(block.temperature)},
                                 {"fill", block.flat ? colour(hud::Tone::Loss) : colourOf(block.fill)},
                                 {"light", block.lightInk},
                                 {"flat", block.flat},
                                 {"pressure", text(block.pressure)},
                                 {"brake", colourOf(block.brake)},
                                 {"brakeTemp", text(block.brakeTemperature)}});
    if (line == sessionLine_ && road == road_ && tyres == tyreBlocks_)
        return;
    sessionLine_ = std::move(line);
    road_ = std::move(road);
    tyreBlocks_ = std::move(tyres);
    emit partsChanged();
}

void HudModel::setUnit(hud::SpeedUnit unit) {
    if (std::exchange(unit_, unit) != unit && !lap_.isEmpty())
        tellLap();
}

void HudModel::setDriving(LapConditions conditions, std::string_view device, double clock) {
    lapConditions_ = std::move(conditions);
    lapDevice_ = device;
    lapClock_ = clock;
}

void HudModel::setBest(const LapRecording* lap) {
    // Without a kept one the session's stays the delta's, as in the web version
    if (lap != nullptr || tracker_.referenceLap())
        tracker_.setReference(lap);
    recorder_.setBest(lap != nullptr ? std::optional(lap->time) : std::nullopt);
}

void HudModel::forgetBest(LapRecorder::Owner owner) {
    tracker_.reset();
    recorder_ = LapRecorder(trackLength_, track_->data().turns, std::move(owner));
    lapDone_.reset();
    closeLap();
}

void HudModel::setLapsTold(bool told) {
    lapsTold_ = told;
    if (!told)
        closeLap();
}

void HudModel::setLapOpen(bool open) {
    if (open == lapOpen_ || (open && lap_.isEmpty()))
        return;
    lapOpen_ = open;
    emit lapOpenChanged();
}

void HudModel::closeLap() {
    setLapOpen(false);
    if (lap_.isEmpty())
        return;
    lap_.clear();
    emit lapChanged();
}

void HudModel::updateLap(const DriveState& car, std::uint64_t runId) {
    // In practice only: a race tells of its laps itself
    if (car.race || car.qualifying) {
        closeLap();
        return;
    }
    if (std::exchange(heard_, car.limits.call) != car.limits.call && car.limits.call &&
        car.limits.call->wall && car.limits.call->kind == LimitsCall::Kind::LapDeleted)
        recorder_.touchedWall(car.times.lap);
    lapDone_ = recorder_.update({.runId = runId,
                                 .times = car.times,
                                 .s = car.place.s,
                                 .speed = car.place.forwards * 3.6,
                                 .throttle = car.throttle,
                                 .brake = car.brake,
                                 .autopilot = car.autopilot,
                                 .position = car.pose.position,
                                 .orientation = car.pose.orientation,
                                 .steering = car.pose.steering,
                                 .gear = static_cast<double>(car.gear),
                                 .conditions = lapConditions_,
                                 .input = lapDevice_,
                                 .hardHits = car.hardHits,
                                 .clock = lapClock_});
    if (lapDone_ && lapsTold_)
        tellOf(lapDone_->summary);
}

void HudModel::tellOf(LapSummary lap) {
    told_ = std::move(lap);
    toldNumber_ = lapNumber(told_->lap);
    tellings_++;
    setLapOpen(false);
    tellLap();
}

void HudModel::tellLap() {
    const hud::LapCard card = hud::lapCard(*told_, toldNumber_, unit_, pointToPoint_);
    const auto status = [](const hud::LapCard::Status& s) {
        QVariantMap out{{"words", text(s.words)}, {"tone", "neutral"}, {"icon", ""}};
        if (s.trend) {
            out["trend"] = *s.trend;
            out["tone"] = *s.trend > 0 ? "good" : *s.trend < 0 ? "bad" : "neutral";
        } else if (s.tone == hud::Tone::Loss) {
            out["tone"] = "bad";
            out["icon"] = "trackLimits";
        } else if (s.tone == hud::Tone::Caution) {
            out["tone"] = "warn";
            out["icon"] = "warning";
        } else if (s.tone == hud::Tone::Best) {
            out["tone"] = "best";
            out["icon"] = "success";
        }
        return out;
    };
    QVariantList sectors;
    for (const hud::LapCard::Sector& sector : card.sectors)
        sectors.append(QVariantMap{{"time", text(sector.time)},
                                   {"words", text(sector.words)},
                                   {"colour", colour(sector.tone)},
                                   {"slower", sector.tone == hud::Tone::Caution}});
    QVariantList figures;
    for (const hud::LapCard::Figure& figure : card.figures)
        figures.append(QVariantMap{{"value", text(figure.value)}, {"words", text(figure.words)}});
    QVariantList corners;
    for (const hud::LapCard::Corner& corner : card.corners)
        corners.append(QVariantMap{{"number", corner.number},
                                   {"name", text(corner.name)},
                                   {"speed", text(corner.speed)},
                                   {"change", text(corner.change)},
                                   {"colour", colour(corner.tone)},
                                   {"changed", corner.tone != hud::Tone::Slate},
                                   {"height", corner.height}});
    lap_ = {{"number", tellings_},       {"title", text(card.title)},
            {"time", text(card.time)},   {"line", status(card.line)},
            {"card", status(card.card)}, {"sectors", sectors},
            {"figures", figures},        {"theoretical", text(card.theoretical)},
            {"corners", corners},        {"picked", static_cast<int>(card.picked)}};
    emit lapChanged();
}

void HudModel::updateSuspension(const DriveState& car) {
    std::optional<hud::SuspensionCard> card;
    if (suspensionShown_)
        card = hud::suspensionCard(car);
    if (card == suspensionCard_)
        return;
    suspensionCard_ = std::move(card);
    suspension_.clear();
    if (suspensionCard_) {
        QVariantList wheels;
        for (const hud::SuspensionCard::Wheel& wheel : suspensionCard_->wheels)
            wheels.append(
                QVariantMap{{"slip", text(wheel.slip)},
                            {"gap", text(wheel.gap)},
                            {"gapColour", colour(wheel.gapTone)},
                            {"grip", text(wheel.grip)},
                            // The web's fog where there is some to spare
                            {"gripColour", wheel.gripTone == hud::Tone::Chalk ? QColor(0xc5, 0xcb, 0xd8)
                                                                              : colour(wheel.gripTone)},
                            {"fill", wheel.fill}});
        suspension_ = {{"wheels", wheels},
                       {"height", text(suspensionCard_->height)},
                       {"balance", text(suspensionCard_->balance)},
                       {"locking", text(suspensionCard_->locking)},
                       {"traction", suspensionCard_->traction},
                       {"abs", suspensionCard_->abs},
                       {"wall", suspensionCard_->wall}};
    }
    emit suspensionChanged();
}

QVariantMap HudModel::inputOffOf(const DriveState& car) const {
    if (freeCamera_) {
        const QString how = freeCamera_->isEmpty() ? QStringLiteral("Leave it from the pause menu")
                                                   : freeCamera_->value("control", "{button}").toString() +
                                                         QStringLiteral(" to return");
        return {{"title", QStringLiteral("Free camera")},
                {"detail", QStringLiteral("Steering and pedals are off · ") + how},
                {"how", how},
                {"button", freeCamera_->value("button", -1)}};
    }
    // The lap after a race's flag is the game's to drive
    if (!car.autopilot || car.coolsDown || (car.race && car.race->phase == RaceState::Phase::Finished))
        return {};
    const QString how = takeOverKey_.isEmpty() ? QStringLiteral("Press a pedal to take over")
                                               : takeOverKey_ + QStringLiteral(" to take over");
    return {{"title", QStringLiteral("Autopilot")},
            {"detail", QStringLiteral("The car drives itself · ") + how},
            {"how", how}};
}

QVariantMap HudModel::tyreCallOf(const DriveState& car, double nowMs) {
    if (!car.weather || oneTyre_)
        return {};
    const std::optional<TyreKind> call = tyreAdvice_.update(car.weather->lineWater, car.compound, nowMs);
    if (!call || (car.pit && car.pit->phase != PitPhase::Track) ||
        (car.race &&
         (car.race->phase == RaceState::Phase::Finished || car.race->phase == RaceState::Phase::Lights)))
        return {};
    // Faster than this it is on its way (km/h)
    constexpr double kDriving = 15.0;
    const bool in = car.pit && std::abs(car.place.forwards) * 3.6 > kDriving;
    const auto [compound, name, inside] = *call == TyreKind::Wet ? std::array{"wet", "Full wets", "full wets"}
                                          : *call == TyreKind::Intermediate
                                              ? std::array{"intermediate", "Intermediates", "intermediates"}
                                              : std::array{"soft", "Slicks", "slicks"};
    return {{"compound", compound},
            {"words",
             in ? QStringLiteral("Box for %1").arg(inside) : QStringLiteral("%1 recommended").arg(name)}};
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
                                   {"inPits", cars[i].inPits},
                                   {"leads", cars[i].leads},
                                   {"laps", cars[i].laps},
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

void HudModel::updateSplits(const RaceState* race, const RaceDrivers& drivers) {
    QVariantList now;
    if (race != nullptr && race->phase == RaceState::Phase::Racing)
        for (const bool ahead : {true, false}) {
            const std::optional<Split>& split = ahead ? race->splits.ahead : race->splits.behind;
            if (!split)
                continue;
            const hud::SplitLine line = hud::splitLine(*split, ahead);
            now.append(QVariantMap{{"code", drivers.code(line.car)},
                                   {"colour", drivers.colour(line.car)},
                                   {"ahead", ahead},
                                   {"gap", text(line.gap)},
                                   {"change", text(line.change)},
                                   {"trend", line.trend}});
        }
    if (now == splits_)
        return;
    splits_ = std::move(now);
    emit splitsChanged();
}

void HudModel::setAbout(const About& about, const RaceState* race, const RaceDrivers& drivers) {
    std::vector<hud::RadarBlip> blips;
    std::vector<hud::CarNames::Car> named;
    const std::vector<hud::NameRank> ranks =
        race != nullptr ? hud::nameRanks(*race) : std::vector<hud::NameRank>();
    for (const About::Car& car : about.cars) {
        if (about.radar)
            if (const auto blip = hud::radarBlip(car.car, car.place, car.turn, about.place, about.turn))
                blips.push_back(*blip);
        if (about.names && car.drawn) {
            const hud::NameRank rank = car.car < ranks.size() ? ranks[car.car] : hud::NameRank{};
            named.push_back({.car = car.car,
                             .place = car.place,
                             .label = drivers.code(car.car).toStdString(),
                             .rank = rank.rank,
                             .fastest = rank.fastest});
        }
    }

    hud::Radar radar = hud::radarOf(blips);
    if (!radar.cars.empty() || !radar_.cars.empty()) {
        radar_ = std::move(radar);
        for (const hud::Radar::Car& car : radar_.cars) {
            if (radarColours_.size() <= car.blip.car)
                radarColours_.resize(car.blip.car + 1);
            radarColours_[car.blip.car] = QColor(drivers.colour(car.blip.car));
        }
        emit radarChanged();
    }

    QVariantList names;
    for (const hud::CarName& name : carNames_.look(named, about.view)) {
        // To half pixels, so that it doesn't tremble
        names.append(QVariantMap{{"label", text(name.label)},
                                 {"place", name.rank > 0 ? QStringLiteral("P%1").arg(name.rank) : QString()},
                                 {"podium", name.rank <= 3 ? name.rank : 0},
                                 {"fastest", name.fastest},
                                 {"opacity", js::round(name.opacity * 100.0) / 100.0},
                                 {"x", js::round(name.x * 2.0) / 2.0},
                                 {"y", js::round((name.y - hud::CarNames::kLift) * 2.0) / 2.0}});
    }
    if (names == names_)
        return;
    names_ = std::move(names);
    emit namesChanged();
}

QColor HudModel::radarColour(std::size_t car) const {
    return car < radarColours_.size() ? radarColours_[car] : colour(hud::Tone::Slate);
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
    case hud::Tone::Dim:
        return QColor(0x5b, 0x62, 0x75);
    case hud::Tone::Shift:
    case hud::Tone::Info:
        break;
    }
    return QColor(0x00, 0xe5, 0xff);
}

QVariantMap HudModel::energy() const {
    if (!r_.energy)
        return {};
    const hud::BladeReadings::Energy& e = *r_.energy;
    constexpr std::array kLooks{"text", "plate", "frame", "crossed"};
    return {{"charge", text(e.charge)},
            {"title", text(e.title)},
            {"look", QString::fromLatin1(kLooks[static_cast<std::size_t>(e.look)])},
            {"bar", e.bar},
            {"colour", colour(e.tone)},
            {"word", text(e.word)},
            {"wordColour", colour(e.wordTone)}};
}

void HudModel::updatePower(const DriveState& car, hud::EnergyState state, double nowMs) {
    constexpr std::array kStates{"neutral", "deploy",  "braking", "liftCoast", "superclip",
                                 "trickle", "clipped", "boost",   "overtake"};
    constexpr std::array kOvertakes{"", "on", "auto", "available", "locked", "lowGrip"};
    QVariantMap power;
    if (car.motor) {
        const BoostReading boost = car.boost.value_or(BoostReading{});
        power = {{"charge", js::min(100.0, js::max(0.0, car.motor->charge))},
                 {"kw", js::round(car.motor->power * 10.0) / 10.0},
                 {"state", QString::fromLatin1(kStates[static_cast<std::size_t>(state)])},
                 {"boosts", boost.on()},
                 {"of2026", boost.of2026},
                 {"overtake", QString::fromLatin1(kOvertakes[static_cast<std::size_t>(boost.overtake)])},
                 {"lowGrip", boost.lowGrip},
                 {"mode", car.energyMode ? text(hud::energyModeName(*car.energyMode)) : QString()},
                 {"code", car.energyMode
                              ? text(std::string(kEnergyModeNames[static_cast<std::size_t>(*car.energyMode)]))
                              : QString()}};
    }
    if (car.motor)
        for (const auto& [name, dial] :
             {std::pair{"most", TunerDial::MotorDeployKw}, {"regen", TunerDial::RegenKw}})
            if (const auto& kw = tuner_[static_cast<std::size_t>(dial)])
                power[QLatin1String(name)] = js::round(*kw);
    QVariantMap flaps;
    if (car.flaps) {
        const hud::FlapReadout now = hud::flapReadout(*car.flaps);
        flaps = {{"label", text(now.label)},
                 {"open", now.open},
                 {"armed", now.armed},
                 {"queued", now.queued},
                 {"onStraights", now.onStraights}};
    }
    QVariantMap notice;
    if (const auto now = flapNotices_.update(car.flaps, nowMs)) {
        constexpr std::array kVariants{"solid", "outline", "soft"};
        constexpr std::array kIcons{"drsOpen", "drsClosed", "overtake"};
        notice = {{"badge", text(now->badge)},
                  {"text", text(now->text)},
                  {"tone", now->look == hud::FlapNotice::Look::Soft ? "neutral" : "info"},
                  {"variant", QString::fromLatin1(kVariants[static_cast<std::size_t>(now->look)])},
                  {"icon", QString::fromLatin1(kIcons[static_cast<std::size_t>(now->icon)])}};
    }
    if (power == power_ && flaps == flaps_ && notice == flapNotice_ && openCar_ == car.boost.has_value())
        return;
    openCar_ = car.boost.has_value();
    power_ = std::move(power);
    flaps_ = std::move(flaps);
    flapNotice_ = std::move(notice);
    emit powerChanged();
}

QVariantMap HudModel::beside() const {
    const auto overlap = [this](const std::optional<std::size_t>& car) {
        return car ? radar_.cars[*car].overlap : 0;
    };
    return {{"left", overlap(radar_.left)}, {"right", overlap(radar_.right)}};
}

double HudModel::closeRadarOpacity() const {
    double opacity = 0.0;
    for (const hud::Radar::Car& car : radar_.cars)
        if (hud::besideRange(car.blip))
            opacity = std::max(opacity, car.opacity);
    return opacity;
}

QVariantList HudModel::mapSectors() const {
    QVariantList out;
    for (const std::string& path : map_.sectorPaths)
        out.append(text(path));
    return out;
}

QVariantList HudModel::leds() const {
    QVariantList list;
    for (std::size_t i = 0; i < r_.ledOn.size(); i++)
        list.append(r_.ledOn[i] ? colour(r_.ledTone[i]) : QColor(Qt::transparent));
    return list;
}

QVariantList HudModel::sectors() const {
    QVariantList list;
    for (const hud::BladeReadings::Sector& s : r_.sectors)
        list.append(QVariantMap{{"time", text(s.time)},
                                {"lit", s.lit},
                                {"tag", text(s.tag)},
                                {"done", s.mark.has_value()},
                                {"colour", colour(s.mark.value_or(hud::Tone::Slate))},
                                {"fill", s.fill}});
    return list;
}

QVariantList HudModel::tyres() const {
    QVariantList list;
    for (const hud::BladeReadings::Tyre& tyre : r_.tyres)
        list.append(QVariantMap{{"temp", text(tyre.temp)},
                                {"heat", tyre.flat ? colour(hud::Tone::Loss) : colourOf(tyre.heat)},
                                {"outside", tyre.outside},
                                {"flat", tyre.flat}});
    return list;
}

QVariantMap HudModel::tyreSet() const {
    return {{"compound", text(std::string(kCompoundSlotNames[static_cast<std::size_t>(compound_)]))},
            {"word", text(r_.compound)},
            {"life", text(r_.tyreLife)},
            {"lifeColour", colour(r_.tyreLifeTone)}};
}

QVariantMap HudModel::fuel() const {
    return {{"kg", text(r_.fuel)},           {"short", r_.fuelShort},
            {"laps", text(r_.fuelLaps)},     {"known", r_.fuelLapsKnown},
            {"margin", text(r_.fuelMargin)}, {"marginShort", r_.fuelMarginShort}};
}

QVariantList HudModel::electronics() const {
    const auto dial = [](const char* name, const hud::BladeReadings::Dial& d) {
        return QVariantMap{{"name", name}, {"value", text(d.value)}, {"off", d.off}, {"working", d.working}};
    };
    return {dial("TC", r_.traction), dial("ABS", r_.abs), dial("Bias", r_.bias), dial("Map", r_.engineMap)};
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
