#include "app/hud_games.hpp"

#include "app/hud_model.hpp"
#include "app/race_drivers.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/layout_parts.hpp"
#include "hud/pit_sheets.hpp"
#include "sim/drive_state.hpp"

#include <QRectF>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace lcd {

namespace {

constexpr double kFeetPerMetre = 3.280839895;

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

double within(double v) {
    return js::max(0.0, js::min(1.0, v));
}

/// Puts it in its place. @returns whether it is another one
template <typename T> bool renew(T& kept, T now) {
    if (kept == now)
        return false;
    kept = std::move(now);
    return true;
}

const char* nameOf(hud::HeatBand band) {
    constexpr std::array kNames{"cold", "right", "warm", "hot"};
    return kNames[static_cast<std::size_t>(band)];
}

QString weatherIcon(const DriveState& car) {
    const WeatherNow weather = car.weather.value_or(WeatherNow{});
    return weather.rain > 0.6     ? QStringLiteral("weatherStorm")
           : weather.rain > 0.25  ? QStringLiteral("weatherRain")
           : weather.rain > 0.02  ? QStringLiteral("weatherDrizzle")
           : weather.water > 0.03 ? QStringLiteral("weatherDrying")
                                  : QStringLiteral("weatherClear");
}

/// It has something to show on the damage's picture
bool anyDamage(const DamageReading& d) {
    return d.overall > 0.01 || d.out || d.anyPunctured() ||
           std::ranges::any_of(d.suspension, [](double s) { return s > 0.01; });
}

} // namespace

void HudGames::setLayout(const std::string& layout) {
    const Layout now = layout == "touring"   ? Layout::Gt
                       : layout == "formula" ? Layout::Formula
                       : layout == "gt-sim"  ? Layout::Acc
                                             : Layout::Other;
    if (now == layout_)
        return;
    clear();
    layout_ = now;
}

void HudGames::setSettings(const GtLikeSettings& gt, const AccLikeSettings& acc, bool leader) {
    gt_ = gt;
    acc_ = acc;
    leader_ = leader;
}

void HudGames::setCarClass(const std::string& carClass) {
    if (carClass == carClass_)
        return;
    carClass_ = carClass;
    gears_.forget();
    red_ = 0.0;
}

void HudGames::forgetRun() {
    turbo_ = false;
    starting_ = false;
    wentAt_.reset();
    ring_.reset();
    raceTime_ = 0.0;
    rates_.clear();
    queue_ = {};
    decision_.reset();
}

void HudGames::clear() {
    const Layout layout = layout_;
    layout_ = Layout::Other;
    run_.reset();
    forgetRun();
    trends_ = {};
    overtakes_ = {};
    events_ = {};
    gears_.forget();
    corner_ = {};
    cue_.reset();
    if (renew(blind_, {}))
        emit blindChanged();
    if (renew(order_, {}))
        emit orderChanged();
    if (renew(timing_, {}))
        emit timingChanged();
    if (renew(overtake_, {}))
        emit overtakeChanged();
    if (renew(countdown_, {}))
        emit countdownChanged();
    if (renew(pit_, {}))
        emit pitChanged();
    if (renew(boost_, {}))
        emit boostChanged();
    if (hint_ != 0 || brakeNow_) {
        hint_ = 0;
        brakeNow_ = false;
        emit cornerChanged();
    }
    if (renew(list_, {}))
        emit listChanged();
    if (renew(banner_, {}))
        emit bannerChanged();
    layout_ = layout;
}

void HudGames::update(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    cue_.reset();
    if (layout_ == Layout::Other)
        return;
    if (run_ != about.runId) {
        run_ = about.runId;
        forgetRun();
    }
    updateClocks(car, in, about);
    if (layout_ == Layout::Acc) {
        updateAcc(car, in, about);
        return;
    }
    updateCorner(car, in);
    if (layout_ == Layout::Gt)
        updateGt(car, in, about);
}

void HudGames::updateClocks(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    const RaceState* race = car.race.get();
    Clocks now{.time = text(hud::sessionClock(car.qualifying ? car.qualifying->left : about.seconds)),
               .timeShort = car.qualifying && car.qualifying->left < 60.0,
               .weather = weatherIcon(car),
               .laps = std::max(0, about.lap - 1),
               .lap = about.lap};
    if (race != nullptr) {
        now.lap = race->lap;
        now.laps = std::max(0, race->lap - 1);
        if (const auto left = hud::raceClock(*race))
            now.left = text(*left);
        if (race->timeLeft) {
            raceTime_ = std::max(raceTime_, *race->timeLeft);
            now.done = js::round(within(1.0 - *race->timeLeft / std::max(1.0, raceTime_)) * 1000.0) / 1000.0;
        }
        if (race->laps && *race->laps > 0) {
            now.lapsLeft = std::max(0, *race->laps - race->lap + 1);
            // To a thousandth, or it would change in each frame
            now.done = js::round(within((race->lap - 1 + in.race->progress) / *race->laps) * 1000.0) / 1000.0;
        }
    }
    if (renew(clocks_, std::move(now)))
        emit timeChanged();
}

void HudGames::updateCorner(const DriveState& car, const hud::BladeInputs& in) {
    double slip = 0.0;
    for (const WheelSlip& wheel : car.slips)
        slip = js::max(slip, wheel.combined);
    const int hint = gears_
                         .update({.gear = car.gear,
                                  .kmh = in.speedKmh,
                                  .rpm = in.rpm,
                                  .grip = car.clutchGrip,
                                  .slip = slip,
                                  .throttle = car.throttle,
                                  .brake = car.brake,
                                  .autopilot = car.autopilot,
                                  .corner = corner_,
                                  .full = in.revRange[1]})
                         .value_or(0);
    const bool waits = car.race != nullptr && car.race->phase == RaceState::Phase::Lights;
    const bool brake = !waits && hud::brakeNow(corner_, car.autopilot, in.speedKmh, car.brake);
    if (hint != hint_ || brake != brakeNow_) {
        hint_ = hint;
        brakeNow_ = brake;
        emit cornerChanged();
    }
}

void HudGames::updateDial(double red) {
    if (red == red_)
        return;
    red_ = red;
    const hud::DialScale scale = hud::dialScale(red);
    QVariantList marks;
    for (int i = 0; i * scale.step <= scale.top + 1e-6; i++)
        marks.append(QVariantMap{{"at", i * scale.step}, {"text", text(hud::dialMark(i * scale.step))}});
    dial_ = {{"round", carClass_ == "road" || carClass_ == "classic"},
             {"top", scale.top},
             {"step", scale.step},
             {"red", red},
             {"marks", marks}};
    emit dialChanged();
}

void HudGames::updateGt(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    const RaceState* race = car.race.get();
    updateDial(in.revRange[1]);
    updateTread(car);
    updateOrder(race, about);
    updateStart(race, about);
    updatePit(car, in);
    updateLamps(car, in);
    updateBoost(car);

    QVariantMap blind;
    if (gt_.blindSpot) {
        std::vector<hud::BesideCar> beside;
        for (const hud::Radar::Car& other : about.radar.cars)
            beside.push_back({other.blip.x, other.blip.z});
        const hud::BlindSpot spot = hud::blindSpot(beside);
        blind = {{"left", spot.left}, {"right", spot.right}};
    }
    if (renew(blind_, std::move(blind)))
        emit blindChanged();

    events_.update(about.runId, car.times.lap, in, about.nowMs);
    QVariantMap timing;
    if (const auto& event = events_.now()) {
        const bool best = event->mark == hud::Tone::Best;
        const bool gain = event->mark == hud::Tone::Gain;
        timing = {{"id", static_cast<qulonglong>(event->id)},
                  {"sector", event->sector},
                  {"time", text(hud::formatLapTime(event->ms))},
                  {"gap", event->gap ? text(hud::formatDeltaFit(*event->gap / 1000.0)) : QString()},
                  {"better", event->gap && *event->gap <= 0.0},
                  {"mark", best   ? "best"
                           : gain ? "pb"
                                  : "slower"},
                  {"colour", HudModel::colour(event->mark)}};
        if (event->id != std::exchange(chimed_, event->id) && gt_.timer && gt_.chimes && (best || gain))
            cue_ = event->sector == 0 ? (best ? RaceCue::LapBest : RaceCue::LapGain)
                                      : (best ? RaceCue::SectorBest : RaceCue::SectorGain);
    }
    if (renew(timing_, std::move(timing)))
        emit timingChanged();

    overtakes_.update(about.runId, gt_.overtake ? race : nullptr, about.lapLength, about.nowMs);
    QVariantMap card;
    if (const auto passed = overtakes_.now(about.nowMs))
        card = {{"id", static_cast<qulonglong>(passed->id)},
                {"code", about.drivers.code(passed->car)},
                {"colour", about.drivers.colour(passed->car)}};
    if (renew(overtake_, std::move(card)))
        emit overtakeChanged();
}

void HudGames::updateOrder(const RaceState* race, const About& about) {
    QVariantList rows;
    const auto player = race == nullptr ? std::vector<RaceState::Standing>::const_iterator{}
                                        : std::ranges::find(race->order, true, &RaceState::Standing::player);
    if (race != nullptr && gt_.order && player != race->order.end()) {
        const bool racing = race->phase == RaceState::Phase::Racing;
        const RaceState::Standing& me = *player;
        if (racing && about.lapLength > 0.0) {
            std::map<std::size_t, double> gaps;
            for (const RaceState::Standing& other : race->order)
                if (!other.player)
                    gaps[other.car] = other.gap - me.gap;
            trends_.sample(about.runId, me.distance / about.lapLength, gaps);
        }
        for (const std::optional<std::size_t>& at :
             hud::gtOrder(race->order.size(), static_cast<std::size_t>(player - race->order.begin()))) {
            if (!at) {
                rows.append(QVariantMap{{"row", -1}});
                continue;
            }
            const RaceState::Standing& other = race->order[*at];
            const double gap = other.gap - me.gap;
            const auto trend =
                racing && !other.player && !other.out ? trends_.of(other.car, gap) : std::nullopt;
            using Trend = hud::GapTrend;
            // Closing on a car ahead, or away from one behind
            const bool good = trend && (*trend == Trend::Closing) == (gap < 0.0);
            rows.append(QVariantMap{{"row", static_cast<int>(*at)},
                                    {"gap", other.player ? text("+" + hud::formatGap(other.gap, true))
                                                         : text((gap < 0.0 ? "\u2212" : "+") +
                                                                hud::formatGap(std::abs(gap), true))},
                                    {"ahead", gap < 0.0},
                                    {"bar", js::round(hud::gapBar(gap) * 1000.0) / 1000.0},
                                    {"trend", !trend                     ? ""
                                              : *trend == Trend::Closing ? "closing"
                                              : *trend == Trend::Opening ? "opening"
                                                                         : "steady"},
                                    {"good", good},
                                    {"net", static_cast<std::size_t>(other.car) < connections_.size()
                                                ? connections_[static_cast<std::size_t>(other.car)]
                                                : -1}});
        }
    }
    if (renew(order_, std::move(rows)))
        emit orderChanged();
}

void HudGames::updateStart(const RaceState* race, const About& about) {
    using Kind = hud::Countdown::Kind;
    std::optional<hud::Countdown> ring;
    if (race == nullptr) {
        starting_ = false;
        wentAt_.reset();
    } else {
        const bool starts = race->phase == RaceState::Phase::Lights || race->formation.has_value();
        if (std::exchange(starting_, starts) && !starts && race->phase == RaceState::Phase::Racing)
            wentAt_ = about.nowMs;
        if (gt_.countdown)
            ring = hud::countdown(*race, wentAt_ ? std::optional(about.nowMs - *wentAt_) : std::nullopt);
    }
    if (gt_.countdownBeeps)
        switch (hud::countdownCue(ring_, ring)) {
        case hud::CountdownCue::Pip:
            cue_ = RaceCue::StartStep;
            break;
        case hud::CountdownCue::Go:
            cue_ = RaceCue::StartGo;
            break;
        case hud::CountdownCue::None:
            break;
        }
    ring_ = ring;
    QVariantMap now;
    if (ring)
        now = {{"kind", ring->kind == Kind::Wait      ? "wait"
                        : ring->kind == Kind::Lights  ? "lights"
                        : ring->kind == Kind::Rolling ? "rolling"
                                                      : "go"},
               {"ticks", ring->ticks},
               {"full", ring->full},
               {"number", ring->number.value_or(-1)}};
    if (renew(countdown_, std::move(now)))
        emit countdownChanged();
}

void HudGames::updatePit(const DriveState& car, const hud::BladeInputs& in) {
    QVariantMap now;
    if (gt_.pitPanel && hud::pitPanelShown(car.pit, car.place.pit.has_value(), car.race.get())) {
        const PitReading& pit = *car.pit;
        const bool miles = in.unit == hud::SpeedUnit::Mph;
        const bool works = pit.phase == PitPhase::Servicing;
        const double speed = std::abs(car.place.forwards) * 3.6;
        const hud::StopTime stop = hud::stopTime(pit);
        QString place = QStringLiteral("--");
        if (works)
            place = text(js::toFixed(pit.left, 1) + " s");
        else if (pit.phase == PitPhase::Box)
            place = QStringLiteral("In box");
        else if (pit.toBox && *pit.toBox > 0.0)
            place = text(js::text(js::round(miles ? *pit.toBox * kFeetPerMetre : *pit.toBox)) +
                         (miles ? " ft" : " m"));
        now = {{"over", pit.overLimit},
               {"limiter", pit.limiter},
               {"speed", text(hud::formatSpeed(speed, in.unit))},
               {"limit", text(hud::formatSpeed(pit.limitKmh, in.unit))},
               {"unit", QString::fromLatin1(hud::speedUnit(in.unit))},
               {"bar", js::round(hud::limitBar(speed, pit.limitKmh) * 1000.0) / 1000.0},
               {"box", static_cast<int>(pit.box) + 1},
               {"place", place},
               {"works", works},
               {"done", works && pit.total > 0.0 ? within(1.0 - pit.left / pit.total) : 0.0},
               {"compound",
                text(std::string(kCompoundSlotNames[static_cast<std::size_t>(pit.orders.compound)]))},
               {"name", QString::fromLatin1(hud::compoundName(pit.orders.compound))},
               {"repairs", pit.orders.repair && pit.repair > 0.0},
               {"seconds", text(js::toFixed(stop.seconds, 1))},
               {"exact", stop.exact}};
    }
    if (renew(pit_, std::move(now)))
        emit pitChanged();
}

void HudGames::updateLamps(const DriveState& car, const hud::BladeInputs& in) {
    const auto aid = [](double level, bool works) { return level <= 0.0 ? "off" : works ? "working" : "on"; };
    const DamageReading* damage = car.damage ? &*car.damage : nullptr;
    const bool out = damage != nullptr && damage->out;
    QVariantMap now{{"abs", aid(in.absLevel, in.absCuts)},
                    {"tc", aid(in.tractionLevel, in.tractionCuts)},
                    // Keys and sticks always steer through it, a wheel never
                    {"steer", device_ == "keyboard" || device_ == "controller" ? "on" : "off"},
                    {"limiter", car.pit && car.pit->overLimit ? "warning"
                                : car.pit && car.pit->limiter ? "working"
                                                              : "off"},
                    {"engine", car.stalled || out ? "warning" : "off"},
                    {"damage", out || (damage != nullptr && damage->anyPunctured()) ? "warning"
                               : damage != nullptr && damage->overall > 0.02        ? "working"
                                                                                    : "off"},
                    {"broken", damage != nullptr && anyDamage(*damage)},
                    {"rain", car.weather && car.weather->rain > 0.02 ? "on" : "off"},
                    {"device", device_}};
    if (renew(lamps_, std::move(now)))
        emit lampsChanged();
}

void HudGames::updateBoost(const DriveState& car) {
    // The web's shows the air's own pressure too, and so a turbo in every car
    const double over = js::round((car.boostBar - 1.0) * 100.0) / 100.0;
    turbo_ = turbo_ || std::abs(over) > 0.05;
    QVariantMap now;
    if (turbo_)
        now = {{"bar", over},
               {"text", text((over >= 0.0 ? "+" : "\u2212") + js::toFixed(std::abs(over), 2))}};
    if (renew(boost_, std::move(now)))
        emit boostChanged();
}

void HudGames::updateTread(const DriveState& car) {
    QVariantList now;
    for (const TyreReading& tyre : car.tyres)
        now.append(
            QVariant(QVariantList{100.0 - tyre.wears[0], 100.0 - tyre.wears[1], 100.0 - tyre.wears[2]}));
    if (renew(tread_, std::move(now)))
        emit treadChanged();
}

void HudGames::updateAcc(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    updateList(car, about);
    updateBanner(car, in, about);
    updateBands(car);
    const hud::AccFuel fuel =
        hud::accFuel(in.fuel, about.fuelPerLap, car.race.get(), car.place.s / about.lapLength);
    QVariantMap now{{"low", fuel.low}};
    if (fuel.laps)
        now["laps"] = text(js::toFixed(*fuel.laps, 1));
    if (fuel.margin) {
        now["short"] = *fuel.margin < 0.0;
        now["margin"] = text((*fuel.margin < 0.0 ? "\u2212" : "+") + js::toFixed(std::abs(*fuel.margin), 1));
    }
    if (renew(fuel_, std::move(now)))
        emit fuelChanged();
}

void HudGames::updateList(const DriveState& car, const About& about) {
    QVariantList rows;
    if (const RaceState* race = car.race.get(); race != nullptr && acc_.relative) {
        const bool road = acc_.list == "relative";
        const bool inPits = car.place.pit.has_value();
        const std::vector<hud::AccRow> list =
            road ? hud::accRoad(*race, about.lapLength, car.times.best ? car.times.best : car.times.last,
                                inPits)
                 : hud::accOrder(*race, leader_ ? hud::GapsTo::Leader : hud::GapsTo::Player, inPits);
        for (const hud::AccRow& row : list) {
            if (!row.used) {
                rows.append(QVariantMap{{"used", false}});
                continue;
            }
            const int tone = road && !row.player ? rates_.update(row.car, row.gap, row.laps, about.nowMs) : 0;
            rows.append(QVariantMap{{"used", true},
                                    {"code", about.drivers.code(row.car)},
                                    {"colour", about.drivers.colour(row.car)},
                                    {"player", row.player},
                                    {"position", row.position},
                                    {"gap", text(hud::accGap(row.gap, road))},
                                    {"tone", tone},
                                    {"laps", row.laps},
                                    {"inPits", row.inPits}});
        }
    }
    if (renew(list_, std::move(rows)))
        emit listChanged();
}

void HudGames::updateBanner(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    if (car.limits.call != decision_) {
        decision_ = car.limits.call;
        decisions_++;
    }
    const RaceState* race = car.race.get();
    QVariantMap now;
    if (!acc_.banner || (race != nullptr && race->phase == RaceState::Phase::Lights)) {
        queue_ = {};
    } else {
        const hud::BannerNews news{.limits = car.limits,
                                   .limitsId = decisions_,
                                   .offTrack = car.place.offTrack,
                                   .race = race,
                                   .pit = car.pit ? &*car.pit : nullptr};
        const hud::BannerQueue::View view = queue_.update(about.nowMs, hud::bannerItems(news));
        if (view.item) {
            const hud::BannerLine line =
                hud::bannerLine(*view.item, news, in.unit, limiterKey_,
                                [&](std::size_t of) { return about.drivers.code(of).toStdString(); });
            constexpr std::array kTones{"info", "caution", "loss", "gain", "neutral"};
            now = {{"tone", kTones[static_cast<std::size_t>(line.tone)]},
                   {"icon", text(line.icon)},
                   {"flag", text(line.flag)},
                   {"tag", text(line.tag)},
                   {"text", text(line.text)},
                   {"detail", text(line.detail)},
                   {"number", text(line.number)},
                   {"numberTone", line.numberTone},
                   {"filled", line.meter ? line.meter->filled : 0},
                   {"of", line.meter && line.meter->points.empty() ? line.meter->of : 0},
                   {"points", line.meter ? text(line.meter->points) : QString()},
                   {"bar", line.bar ? within(*line.bar) : -1.0},
                   {"waiting", static_cast<int>(view.waiting)}};
        }
    }
    if (renew(banner_, std::move(now)))
        emit bannerChanged();
}

void HudGames::updateBands(const DriveState& car) {
    QVariantList now;
    for (const TyreReading& tyre : car.tyres) {
        QVariantList bands;
        QVariantList wear;
        QVariantList tread;
        for (std::size_t i = 0; i < tyre.bands.size(); i++) {
            bands.append(nameOf(hud::tyreBand(tyre.bands[i], car.tyreWindow)));
            wear.append(nameOf(hud::wearBand(tyre.wears[i])));
            tread.append(js::max(0.0, 100.0 - tyre.wears[i]));
        }
        now.append(QVariantMap{{"bands", bands},
                               {"tyre", nameOf(hud::tyreBand(tyre.temp, car.tyreWindow))},
                               {"brake", nameOf(hud::brakeBand(tyre.brake))},
                               {"brakeShare", js::min(1.0, js::max(0.06, tyre.brake / 1100.0))},
                               {"pressure", nameOf(hud::pressureBand(tyre.psi, tyre.bestPsi))},
                               {"wear", wear},
                               {"tread", tread},
                               {"worn", nameOf(hud::wearBand(tyre.wearPct))}});
    }
    if (renew(bands_, std::move(now)))
        emit bandsChanged();
}

double HudGames::fitOf(double size, double width, double height, bool force) const {
    return hud::accFit(size, width, height,
                       {.session = acc_.session,
                        .banner = acc_.banner,
                        .radar = acc_.radar ? acc_.radarScale() : 0.0,
                        .force = force});
}

double HudGames::topEnd() const {
    return hud::accTopEnd({.session = acc_.session, .banner = acc_.banner});
}

double HudGames::radarLift(double width, double rowScale, double radarScale) const {
    return hud::accRadarLift(width, rowScale, radarScale).value_or(-1.0);
}

QVariantMap HudGames::arcBand(const QVariantList& boxes, double from, double to, double screen,
                              double want) const {
    std::vector<hud::ScreenBox> panels;
    for (const QVariant& box : boxes) {
        const QRectF r = box.toRectF();
        panels.push_back({r.left(), r.right(), r.top(), r.bottom()});
    }
    const auto band = hud::arcBand(panels, from, to, screen, want);
    return band ? QVariantMap{{"top", band->top}, {"height", band->height}} : QVariantMap();
}

} // namespace lcd
