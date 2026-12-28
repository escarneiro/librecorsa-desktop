#include "app/hud_others.hpp"

#include "app/hud_model.hpp"
#include "app/race_drivers.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/hud_format.hpp"
#include "hud/mfd_sheets.hpp"
#include "hud/race_screens.hpp"
#include "hud/race_tables.hpp"
#include "hud/start_board.hpp"
#include "hud/tiny_pedal.hpp"
#include "sim/drive_state.hpp"
#include "sim/track.hpp"

#include <QColor>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

namespace tiny = hud::tiny;

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

QColor colourOf(std::uint32_t rgb) {
    return QColor::fromRgb(rgb);
}

/// Puts it in its place. @returns whether it is another one
template <typename T> bool renew(T& kept, T now) {
    if (kept == now)
        return false;
    kept = std::move(now);
    return true;
}

/// "-.-" without one
QString figure(const std::optional<double>& value, int digits = 1) {
    return value ? text(js::toFixed(*value, digits)) : QStringLiteral("-.-");
}

QString withSign(const std::optional<double>& value) {
    return (value && *value >= 0.0 ? QStringLiteral("+") : QString()) + figure(value);
}

/// Of the ABS's and traction control's shares, to 3 places as the web's telemetry has them
double cutOf(double left) {
    return js::round(js::max(0.0, 1.0 - left) * 1000.0) / 1000.0;
}

} // namespace

void HudOthers::setLayout(const std::string& layout) {
    const Layout now = layout == "tinypedal"    ? Layout::TinyPedal
                       : layout == "irdashies"  ? Layout::IrDashies
                       : layout == "racevision" ? Layout::RaceVision
                       : layout == "h2h"        ? Layout::HeadToHead
                       : layout == "retro"      ? Layout::Retro
                       : layout == "blocks"     ? Layout::Blocks
                       : layout == "grand-prix" ? Layout::GrandPrix
                                                : Layout::Other;
    if (now == layout_)
        return;
    clear();
    layout_ = now;
}

void HudOthers::clear() {
    run_.reset();
    trail_.clear();
    if (renew(order_, {}))
        emit orderChanged();
    if (renew(near_, {}))
        emit nearChanged();
    if (renew(laps_, {}))
        emit lapsChanged();
    const bool sectors = renew(sectors_, {});
    const bool flag = renew(flag_, {});
    if (renew(flags_, {}) || sectors || flag)
        emit flagsChanged();
    if (renew(pit_, {}))
        emit pitChanged();
    if (renew(damage_, {}))
        emit damageChanged();
    if (renew(duel_, {}))
        emit duelChanged();
    if (renew(sides_, {}))
        emit sidesChanged();
}

QString HudOthers::lapTime(std::optional<double> ms) const {
    const bool wide =
        layout_ == Layout::RaceVision || layout_ == Layout::HeadToHead || layout_ == Layout::Blocks;
    return text(wide ? hud::wideLapTime(ms) : hud::formatLapTime(ms));
}

void HudOthers::update(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    if (layout_ == Layout::Other)
        return;
    if (run_ != about.runId) {
        run_ = about.runId;
        peak_ = 0.0;
        trail_.clear();
        trailAt_ = -1.0;
    }
    updateClocks(car, about);
    updateLaps(car, about);
    updateRunning(car, in);
    updateFuel(car, in, about);
    updateTrail(car, about);
    if (layout_ == Layout::HeadToHead)
        updateDuel(car, about);
    else
        updateLists(car, about);
    if (layout_ == Layout::TinyPedal)
        updateTiny(car, in, about);
    else if (layout_ == Layout::Retro)
        updateRetro(car, about);
    else if (layout_ == Layout::Blocks)
        updateBlocks(car, in, about);
    else if (layout_ == Layout::GrandPrix)
        updateGrandPrix(car, in, about);
}

QVariantMap HudOthers::rowOf(const hud::ListRow& row, const About& about) const {
    // irDashies counts whole laps only, the others the nearest
    const double laps = layout_ == Layout::IrDashies ? row.laps : js::round(row.laps);
    return {{"car", static_cast<int>(row.car)},
            {"code", about.drivers.code(row.car)},
            {"colour", about.drivers.colour(row.car)},
            {"player", row.player},
            {"position", row.position},
            {"lap", row.lap},
            {"laps", row.player     ? 0
                     : laps >= 1.0  ? 1
                     : laps <= -1.0 ? -1
                                    : 0},
            {"status", row.out                      ? "out"
                       : row.finished               ? "finished"
                       : !hud::pitWord(row).empty() ? "pit"
                                                    : ""},
            {"pit", text(hud::pitWord(row))},
            {"best", lapTime(row.best)},
            {"last", lapTime(row.last)},
            {"fastest", row.fastest},
            {"fastestNow", row.fastestNow},
            {"ownBest", row.ownBest}};
}

void HudOthers::updateLists(const DriveState& car, const About& about) {
    QVariantList order;
    QVariantList near;
    const RaceState* race = car.race.get();
    if (race != nullptr && layout_ == Layout::GrandPrix) {
        order = sixOf(*race, about);
    } else if (race != nullptr) {
        const int leaderLap = race->order.empty() ? 0 : race->order.front().lap;
        const hud::GapsTo gaps = leader_ ? hud::GapsTo::Leader : hud::GapsTo::Player;
        const auto fastest = hud::bestOfAll(race, car.times.best);
        for (const hud::ListRow& row : hud::orderRows(*race, gaps, about.lapLength, fastest,
                                                      static_cast<std::size_t>(std::max(0, orderLines_)))) {
            QVariantMap line = rowOf(row, about);
            const bool first = row.position == 1 && layout_ != Layout::IrDashies;
            line["gap"] = layout_ == Layout::Blocks ? text(hud::blocksGap(row, gaps, leaderLap))
                          : first    ? QString::fromLatin1(layout_ == Layout::TinyPedal ? "LDR" : "-")
                          : !row.gap ? QString::fromLatin1(layout_ == Layout::TinyPedal ? "---" : "-")
                                     : text(hud::formatGap(*row.gap));
            order.append(line);
        }
        for (const hud::ListRow& row :
             hud::nearRows(*race, about.lapLength, car.times.best ? car.times.best : car.times.last, fastest,
                           static_cast<std::size_t>(std::max(0, nearEach_)))) {
            QVariantMap line = rowOf(row, about);
            const double gap = *row.gap;
            line["nearest"] = !row.player && std::abs(gap) > 0.0 && std::abs(gap) <= 1.5;
            line["gap"] = layout_ == Layout::RaceVision ? text(js::toFixed(gap, 1))
                          : layout_ == Layout::Retro    ? text(hud::retroGap(row))
                          : row.player
                              ? QStringLiteral("0.0")
                              : text((gap > 0.0 ? "+" : "-") + js::toFixed(js::min(99.9, std::abs(gap)), 1));
            near.append(line);
        }
    }
    if (renew(order_, std::move(order)))
        emit orderChanged();
    if (renew(near_, std::move(near)))
        emit nearChanged();
}

void HudOthers::updateClocks(const DriveState& car, const About& about) {
    const RaceState* race = car.race.get();
    const auto left = race != nullptr ? hud::raceClock(*race) : std::nullopt;
    const WeatherNow weather = car.weather.value_or(WeatherNow{});
    const LimitsReading& limits = car.limits;
    const double seconds = car.qualifying ? car.qualifying->left : about.seconds;
    // Out of the race it is never "finished"
    QString session = car.qualifying     ? QStringLiteral("QUALIFYING")
                      : car.times.outLap ? QStringLiteral("OUT LAP")
                                         : QStringLiteral("PRACTICE");
    if (race != nullptr) {
        session = QStringLiteral("RACE");
        const auto me = std::ranges::find(race->order, true, &RaceState::Standing::player);
        if (race->phase == RaceState::Phase::Finished)
            session = me == race->order.end() || !(me->out || me->disqualified) ? QStringLiteral("FINISHED")
                      : me->disqualified ? QStringLiteral("DISQUALIFIED")
                                         : QStringLiteral("RETIRED");
    }
    Clocks now{.clock = text(left                        ? *left
                             : layout_ == Layout::Blocks ? hud::longClock(seconds)
                                                         : hud::sessionClock(seconds)),
               .lap = {{"lap", race != nullptr ? race->lap : about.lap},
                       {"of", race != nullptr ? race->laps.value_or(0) : 0},
                       {"timed", left.has_value()},
                       {"done", std::floor(js::max(0.0, js::min(1.0, car.place.s / about.lapLength)) * 16.0)},
                       {"sector", about.track.sampleAt(car.place.s).sector}},
               .strikes = {{"count", text(js::text(limits.points))},
                           {"any", limits.points > 0.0},
                           {"of", limits.of},
                           {"near", limits.of > 0 && limits.points >= limits.of - 1},
                           {"times", limits.strikes}},
               .best = lapTime(car.times.best),
               .last = lapTime(car.times.last),
               .weather = {{"rain", js::round(js::max(0.0, js::min(1.0, weather.rain)) * 100.0)},
                           {"falls", weather.rain > 0.05},
                           {"wet", weather.water >= 0.03},
                           {"icon", weather.rain > 0.5    ? "weatherStorm"
                                    : weather.rain > 0.05 ? "weatherRain"
                                                          : "weatherClear"}},
               .everybodysBest = lapTime(hud::bestOfAll(race, car.times.best)),
               .ideal = lapTime(hud::idealLapMs(car.times.bestSectors)),
               .session = std::move(session)};
    if (renew(clocks_, std::move(now)))
        emit clockChanged();
}

void HudOthers::updateLaps(const DriveState& car, const About& about) {
    QVariantList laps;
    const std::optional<double> best = car.times.best;
    for (const hud::DrivenLap& lap : about.book.laps()) {
        const bool isBest = best && lap.ms <= *best;
        const std::optional<double> delta = best ? std::optional((lap.ms - *best) / 1000.0) : std::nullopt;
        QString told = QStringLiteral("---");
        if (delta && !isBest) {
            told = text(hud::formatDelta(*delta));
            // The web cuts its last digit off
            told.chop(1);
        }
        laps.append(QVariantMap{
            {"lap", lap.lap},
            {"time", lapTime(lap.ms)},
            {"valid", lap.valid},
            {"best", isBest},
            {"faster", delta && *delta <= 0.0},
            {"delta", told},
            {"apart", best && lap.ms != *best ? text(hud::formatDelta(*delta)) : QString()},
            {"behind", delta && lap.valid && !isBest ? text("+" + js::toFixed(*delta, 3)) : QString()}});
    }
    if (renew(laps_, std::move(laps)))
        emit lapsChanged();
}

void HudOthers::updateRunning(const DriveState& car, const hud::BladeInputs& in) {
    // On the out-lap no lap is timed yet
    const bool changed = renew(running_, car.times.outLap ? QStringLiteral("00:00.000")
                                                          : text(hud::wideLapTime(car.times.now)));
    const tiny::DeltaBar bar = tiny::deltaBar(in.deltaS, layout_ == Layout::TinyPedal ? 2.0 : 1.0);
    const double width = layout_ == Layout::Blocks ? hud::blocksDelta(in.deltaS) * 100.0
                         : layout_ == Layout::GrandPrix
                             ? js::min(100.0, std::abs(in.deltaS.value_or(0.0)) * 35.0)
                             : bar.width;
    const bool moved =
        renew(bar_, {{"known", bar.known}, {"gain", bar.gain}, {"from", bar.from}, {"width", width}});
    const bool foretold = renew(
        predicted_,
        lapTime(hud::predictedLapMs(in.deltaLapTimeMs ? in.deltaLapTimeMs : car.times.best, in.deltaS)));
    const std::string delta = layout_ != Layout::Retro ? hud::shortDelta(in.deltaS)
                              : in.deltaS              ? hud::formatDeltaFit(*in.deltaS, 2)
                                                       : std::string(hud::kNoTime);
    if (renew(delta_, text(delta)) || changed || moved || foretold)
        emit runningChanged();
}

void HudOthers::updateFuel(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    const RaceState* race = car.race.get();
    const std::optional<double> lap = car.times.best ? car.times.best : car.times.last;
    const tiny::Fuel f =
        tiny::fuel(in.fuel, in.fuelPerLap, about.book.startFuel(), lap, race, car.place.s / about.lapLength);
    lowFuel_ = f.low;
    const std::optional<double> atFlag = hud::fuelAtFlag(in.fuel, in.fuelPerLap, race);
    QVariantMap now{{"some", in.fuel > 0.0},
                    {"left", figure(f.left)},
                    {"perLap", f.perLap ? figure(f.perLap, 2) : QString()},
                    {"laps", f.laps ? figure(f.laps) : QString()},
                    {"minutes", figure(f.minutes)},
                    {"end", withSign(f.atEnd)},
                    {"short", f.missing && *f.missing > 0.1},
                    // To a thousandth, or it would change in each frame
                    {"share", js::round(f.share * 1000.0) / 1000.0},
                    {"start", js::round(f.startShare * 1000.0) / 1000.0},
                    {"low", f.low},
                    {"last", f.laps && *f.laps < 2.0},
                    {"remaining", text(f.minutes ? hud::longClock(*f.minutes * 60.0) : "--:--:--")}};
    if (f.missing)
        now["missing"] = figure(f.missing);
    if (atFlag) {
        now["flag"] = text((*atFlag >= 0.0 ? "" : "\u2212") + js::toFixed(std::abs(*atFlag), 1));
        now["flagGood"] = *atFlag >= 0.0;
    }
    if (renew(fuel_, std::move(now)))
        emit fuelChanged();
}

void HudOthers::updateTrail(const DriveState& car, const About& about) {
    // Some 60 times a second at most, as HudModel's own trace
    constexpr double kApartMs = 16.0;
    const double now = static_cast<double>(car.steps) * kVehicleStep * 1000.0;
    if (now < trailNow_)
        trail_.clear();
    trailNow_ = now;
    const double force = about.force ? js::min(1.0, std::abs(about.force->force)) : 0.0;
    if (trailAt_ < 0.0 || now < trailAt_ || now - trailAt_ >= kApartMs) {
        trailAt_ = now;
        std::array<double, kWheels> ratios{};
        for (std::size_t i = 0; i < kWheels; i++)
            ratios[i] = car.slips[i].ratio;
        const tiny::Slips slips =
            tiny::slips(ratios, car.throttle, car.brake, js::max(0.0, car.place.forwards * 3.6));
        trail_.add({.throttle = car.throttle,
                    .brake = car.brake,
                    .throttleOut = car.throttle * (1.0 - cutOf(car.traction)),
                    .brakeOut = car.brake * (1.0 - cutOf(car.brakes)),
                    .clutch = std::clamp(car.clutch, 0.0, 1.0),
                    .force = force,
                    .lock = slips.lock,
                    .spin = slips.spin},
                   now);
    }
    if (renew(force_, {{"amount", js::round(force * 100.0) / 100.0},
                       {"clips", about.force.has_value() && about.force->clips}}))
        emit forceChanged();
    emit trailChanged();
}

void HudOthers::updateTiny(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    constexpr std::array kZones{"normal", "safe", "redline", "over"};
    const tiny::Revs revs = tiny::revs(in.rpm, in.revRange);
    if (renew(revs_, {{"share", revs.share}, {"zone", kZones[static_cast<std::size_t>(revs.zone)]}}))
        emit revsChanged();

    QVariantList flags;
    for (const tiny::Flag& flag :
         tiny::flags(car.pit ? &*car.pit : nullptr, car.race.get(), in.speedKmh, lowFuel_))
        flags.append(QVariantMap{{"word", text(flag.word)}, {"fill", colourOf(flag.fill)}});
    if (renew(flags_, std::move(flags)))
        emit flagsChanged();

    QVariantMap pit;
    if (car.pit) {
        const tiny::PitEstimate stop = tiny::pitEstimate(*car.pit);
        pit = {{"box", text(stop.box)},
               {"active", stop.active},
               {"stop", text(stop.stop)},
               {"letter", QString(QLatin1Char(stop.next.letter))},
               {"colour", colourOf(stop.next.colour)}};
    }
    const bool limiter = car.pit && car.pit->limiter;
    if (renew(pit_, std::move(pit)) || limiter != limiter_) {
        limiter_ = limiter;
        emit pitChanged();
    }

    const TrackSample at = about.track.sampleAt(car.place.s);
    QString turn = QStringLiteral("Straight");
    if (at.turn > 0) {
        turn = QStringLiteral("T%1").arg(at.turn);
        const auto& turns = about.track.data().turns;
        const auto named = std::ranges::find(turns, at.turn, &Turn::number);
        if (named != turns.end() && !named->name.empty())
            turn += QStringLiteral(" · ") + text(named->name);
    }
    const double slope = at.slopeSin * 100.0;
    if (renew(road_, {{"sector", at.sector},
                      {"turn", turn},
                      {"slope", (slope >= 0.0 ? QStringLiteral("+") : QString()) +
                                    text(js::toFixed(slope, 1)) + QStringLiteral("%")}}))
        emit roadChanged();

    QVariantMap damage;
    if (car.damage && (car.damage->overall >= 0.01 || car.damage->anyPunctured())) {
        const DamageReading& d = *car.damage;
        QVariantList wheels;
        for (std::size_t i = 0; i < kWheels; i++)
            wheels.append(colourOf(tiny::damageColour(d.suspension[i], d.punctured[i])));
        damage = {{"percent", js::round(d.overall * 100.0)},
                  {"front", colourOf(tiny::damageColour(d.front))},
                  {"rear", colourOf(tiny::damageColour(d.rear))},
                  {"left", colourOf(tiny::damageColour(d.left))},
                  {"right", colourOf(tiny::damageColour(d.right))},
                  {"wheels", wheels}};
    }
    if (renew(damage_, std::move(damage)))
        emit damageChanged();

    updateTyres(car, in, about);
    updateWheels(car, about);
}

void HudOthers::updateRetro(const DriveState& car, const About& about) {
    const TrackSample at = about.track.sampleAt(car.place.s);
    QString corner;
    QString name;
    if (at.turn > 0) {
        corner = QStringLiteral("T%1").arg(at.turn);
        const auto& turns = about.track.data().turns;
        const auto named = std::ranges::find(turns, at.turn, &Turn::number);
        if (named != turns.end())
            name = text(named->name);
    }
    if (renew(road_, {{"corner", corner}, {"name", name}}))
        emit roadChanged();
}

void HudOthers::updateBlocks(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    // Just over the line the lap that ended keeps its colours
    constexpr double kKeptMs = 4000.0;
    const std::span<const hud::DrivenLap> laps = about.book.laps();
    const bool ended = in.currentSector == 1 && in.currentLapTimeMs < kKeptMs && !laps.empty();
    const std::size_t before = ended ? 1 : 0;
    QVariantList sectors;
    for (std::size_t i = 0; i < 3; i++) {
        const int at = static_cast<int>(i) + 1;
        std::optional<double> ms;
        if (ended)
            ms = laps.front().sectors[i];
        else if (!in.outLap && at < in.currentSector)
            ms = in.sectorTimesMs[i];
        QVariantMap sector{{"time", QString()}, {"now", !ended && at == in.currentSector}};
        if (ms && *ms > 0.0) {
            const auto previous = laps.size() > before ? laps[before].sectors[i] : std::nullopt;
            sector["time"] = text(hud::formatSectorTime(*ms));
            sector["colour"] = HudModel::colour(
                hud::blocksSector(*ms, car.times.bestSectors[i], previous, car.race == nullptr));
        }
        sectors.append(sector);
    }
    constexpr std::array kKinds{"wrong", "finished", "yellow", "blue", "lastLap"};
    QVariantMap flag;
    if (const auto row = hud::blocksFlag(
            car.race.get(), car.limits, car.place.offTrack, in.lapInvalid, in.currentLapTimeMs,
            [&](std::size_t other) { return about.drivers.code(other).toStdString(); }))
        flag = {{"kind", kKinds[static_cast<std::size_t>(row->kind)]}, {"text", text(row->text)}};
    const bool other = renew(sectors_, std::move(sectors));
    if (renew(flag_, std::move(flag)) || other)
        emit flagsChanged();
    if (renew(revs_, {{"boost", text(js::toFixed(js::max(0.0, car.boostBar - 1.0), 2))}}))
        emit revsChanged();
}

QVariantList HudOthers::sixOf(const RaceState& race, const About& about) const {
    std::optional<std::size_t> player;
    for (std::size_t i = 0; i < race.order.size(); i++)
        if (race.order[i].player)
            player = i;
    QVariantList order;
    for (const std::size_t at : hud::grandPrixRows(race.order.size(), player)) {
        const RaceState::Standing& it = race.order[at];
        const hud::GrandPrixTyres tyres = hud::grandPrixTyres(it.tyres);
        order.append(QVariantMap{
            {"code", about.drivers.code(it.car)},
            {"player", it.player},
            {"position", static_cast<int>(at) + 1},
            {"gap", text(hud::grandPrixGap(race, at, leader_ ? hud::GapsTo::Leader : hud::GapsTo::Player))},
            {"letter", QString(QLatin1Char(tyres.letter))},
            {"ink", colourOf(tyres.colour)}});
    }
    return order;
}

void HudOthers::updateGrandPrix(const DriveState& car, const hud::BladeInputs& in, const About&) {
    const auto [low, full] = in.revRange;
    const auto share = [](double part) { return std::clamp(part, 0.0, 1.0); };
    if (renew(revs_, {{"share", share((in.rpm - low) / js::max(1.0, full - low))},
                      {"dial", share(in.rpm / js::max(1.0, full))},
                      {"shift", in.rpm >= full * 0.96}}))
        emit revsChanged();
    QVariantList tyres;
    for (const TyreReading& tyre : car.tyres) {
        QString temperature = text(hud::formatTemperature(tyre.temp, in.temperature));
        // Without its sign
        temperature.chop(1);
        const double wear = js::round(tyre.wearPct);
        tyres.append(QVariantMap{{"temp", temperature},
                                 {"colour", colourOf(hud::grandPrixHeat(tyre.temp))},
                                 {"wear", wear},
                                 {"wearColour", colourOf(hud::grandPrixWear(wear))}});
    }
    const hud::GrandPrixTyres on = hud::grandPrixTyres(car.compound);
    const bool other =
        renew(compound_, {{"letter", QString(QLatin1Char(on.letter))}, {"colour", colourOf(on.colour)}});
    if (renew(tyres_, std::move(tyres)) || other)
        emit tyresChanged();
}

void HudOthers::updateTyres(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    const auto degrees = [&](double celsius) {
        QString out = text(hud::formatTemperature(celsius, in.temperature));
        // Without its sign
        out.chop(1);
        return out;
    };
    QVariantList tyres;
    for (const TyreReading& tyre : car.tyres) {
        QVariantList strips;
        for (const double band : tyre.bands) {
            const tiny::Cell cell = tiny::tyreCell(band, car.tyreWindow);
            strips.append(QVariantMap{
                {"temp", degrees(band)}, {"fill", colourOf(cell.fill)}, {"ink", colourOf(cell.ink)}});
        }
        const tiny::Cell brake = tiny::brakeCell(tyre.brake);
        const double offset = tyre.psi - tyre.bestPsi;
        tyres.append(QVariantMap{{"strips", strips},
                                 {"life", js::round(js::max(0.0, 100.0 - tyre.wearPct))},
                                 {"brake", degrees(tyre.brake)},
                                 {"brakeFill", colourOf(brake.fill)},
                                 {"brakeInk", colourOf(brake.ink)},
                                 {"pressure", text(hud::formatPressure(tyre.psi, about.pressure))},
                                 {"offset", text(hud::formatPressureDelta(offset, about.pressure))},
                                 {"pressureInk", colourOf(tiny::pressureColour(offset))}});
    }
    const tiny::Compound on = tiny::compound(car.compound);
    const bool other =
        renew(compound_, {{"letter", QString(QLatin1Char(on.letter))}, {"colour", colourOf(on.colour)}});
    if (renew(tyres_, std::move(tyres)) || other)
        emit tyresChanged();
}

void HudOthers::updateWheels(const DriveState& car, const About&) {
    std::array<double, kWheels> loads{};
    for (std::size_t i = 0; i < kWheels; i++)
        loads[i] = car.slips[i].load;
    const std::array<double, 4> shares = tiny::loadShares(loads);
    const std::array heights{js::round(car.chassis.frontHeight * 1000.0),
                             js::round(car.chassis.rearHeight * 1000.0)};
    QVariantList wheels;
    for (std::size_t i = 0; i < kWheels; i++) {
        constexpr double kDegrees = 180.0 / std::numbers::pi;
        const double cut = cutOf(car.wheelBrakes[i]);
        const double angle = std::abs(car.slips[i].angle) * kDegrees;
        const double height = heights[i < 2 ? 0 : 1];
        wheels.append(
            QVariantMap{{"brake", js::round(std::clamp(car.brake * (1.0 - cut), 0.0, 1.0) * 100.0) / 100.0},
                        {"abs", cut > 0.04 && car.brake > 0.05},
                        {"load", js::round(shares[i])},
                        {"angle", js::round(angle)},
                        {"slips", js::round(std::abs(car.slips[i].ratio) * 100.0) >= 15.0},
                        {"slides", angle >= 8.0},
                        {"height", js::max(0.0, height)},
                        {"low", height < 6.0}});
    }
    const double side = std::isfinite(car.pose.lateralG) ? car.pose.lateralG : 0.0;
    const double along = std::isfinite(car.pose.longitudinalG) ? car.pose.longitudinalG : 0.0;
    peak_ = js::max(peak_, js::hypot(side, along));
    const bool other = renew(
        forces_, {{"side", side}, {"along", along}, {"peak", peak_}, {"rake", heights[1] - heights[0]}});
    if (renew(wheels_, std::move(wheels)) || other)
        emit wheelsChanged();
}

void HudOthers::updateDuel(const DriveState& car, const About& about) {
    QVariantMap duel;
    if (car.race) {
        const hud::HeadToHead got = hud::headToHead(*car.race, car.times.best, car.times.last);
        const auto next = [&](const std::optional<hud::Neighbour>& it) -> QVariant {
            if (!it)
                return {};
            return QVariantMap{{"car", static_cast<int>(it->car)},
                               {"code", about.drivers.code(it->car)},
                               {"place", it->position},
                               {"best", text(it->best)},
                               {"last", text(it->last)},
                               {"gap", text(it->gap)},
                               {"delta", text(it->delta)},
                               {"slower", it->slower}};
        };
        duel = {{"ahead", next(got.ahead)},
                {"behind", next(got.behind)},
                {"place", got.position},
                {"best", text(got.best)},
                {"last", text(got.last)}};
        for (const RaceState::Standing& it : car.race->order)
            if (it.player)
                duel["code"] = about.drivers.code(it.car);
        if (const auto left = hud::raceClock(*car.race))
            duel["timeLeft"] = text(*left);
    }
    if (renew(duel_, std::move(duel)))
        emit duelChanged();

    std::vector<hud::RadarBlip> blips;
    for (const hud::Radar::Car& other : about.radar.cars)
        blips.push_back(other.blip);
    const hud::BothSides got = hud::alongside(blips);
    const auto side = [](const std::optional<hud::Alongside>& it) -> QVariant {
        return it ? QVariant(QVariantMap{{"from", it->from}, {"to", it->to}}) : QVariant();
    };
    if (renew(sides_, {{"left", side(got.left)}, {"right", side(got.right)}}))
        emit sidesChanged();
}

} // namespace lcd
