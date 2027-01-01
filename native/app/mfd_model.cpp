#include "app/mfd_model.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/drive_state.hpp"

#include <QColor>

#include <algorithm>
#include <array>
#include <cmath>

namespace lcd {

namespace {

/// Opened by a press, it closes again after this long without one, if the player has it so
constexpr double kFoldMs = 3500.0;
constexpr double kNoticeMs = 1800.0;
/// The crew has an order long before this
constexpr double kOrderMs = 250.0;
/// An aid that takes more than this share off is at work
constexpr double kWorking = 0.02;
constexpr std::array kTabs{"car", "pit", "info"};
constexpr std::array kSheets{"rel", "stnd", "tyre", "energy", "radar"};

template <typename Names> int indexIn(const Names& names, const std::string& name) {
    const auto found = std::ranges::find(names, name);
    return found == std::end(names) ? -1 : static_cast<int>(found - std::begin(names));
}

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

QString compoundOf(CompoundSlot tyres) {
    return QString::fromLatin1(kCompoundSlotNames[static_cast<std::size_t>(tyres)]);
}

QColor colourOf(const hud::Rgb& c) {
    if (std::isnan(c.r) || std::isnan(c.g) || std::isnan(c.b))
        return Qt::transparent;
    return QColor::fromRgb(static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b));
}

const char* toneName(hud::CardTone tone) {
    return tone == hud::CardTone::Caution ? "caution" : tone == hud::CardTone::Loss ? "loss" : "ideal";
}

const char* conditionName(hud::TyreCondition condition) {
    switch (condition) {
    case hud::TyreCondition::Grain:
        return "grain";
    case hud::TyreCondition::Blister:
        return "blister";
    case hud::TyreCondition::FlatSpot:
        return "flat";
    case hud::TyreCondition::Dirt:
        return "dirt";
    }
    return "";
}

hud::TemperatureUnit temperatureOf(const PlayerSettings& settings) {
    return settings.temperatureUnit == "f" ? hud::TemperatureUnit::Fahrenheit : hud::TemperatureUnit::Celsius;
}

} // namespace

MfdModel::MfdModel(Hooks hooks) : hooks_(std::move(hooks)) {
    showLaps();
    showSummary();
}

QString MfdModel::tab() const {
    return QString::fromLatin1(kTabs[static_cast<std::size_t>(shownTab())]);
}

QString MfdModel::sheet() const {
    return QString::fromLatin1(kSheets[static_cast<std::size_t>(nav_.sheet)]);
}

void MfdModel::start() {
    const PlayerSettings& settings = hooks_.settings();
    MfdNav nav = nav_;
    if (const int tab = indexIn(kTabs, settings.mfdTab); tab >= 0)
        nav.tab = static_cast<MfdTab>(tab);
    if (const int sheet = indexIn(kSheets, settings.mfdSheet); sheet >= 0)
        nav.sheet = static_cast<MfdSheet>(sheet);
    if (nav.sheet == MfdSheet::Radar && !radarSheet_)
        nav.sheet = MfdSheet::Relative;
    go(nav);
    follow();
}

void MfdModel::setRadarSheet(bool shown) {
    if (shown == radarSheet_)
        return;
    radarSheet_ = shown;
    emit sheetsChanged();
    if (!shown)
        leaveSheet(MfdSheet::Radar);
}

void MfdModel::setEnergySheet(bool shown) {
    if (shown == energySheet_)
        return;
    energySheet_ = shown;
    emit sheetsChanged();
    if (!shown)
        leaveSheet(MfdSheet::Energy);
}

void MfdModel::leaveSheet(MfdSheet gone) {
    if (nav_.sheet != gone)
        return;
    MfdNav nav = nav_;
    nav.sheet = MfdSheet::Relative;
    go(nav);
}

std::vector<MfdSheet> MfdModel::sheetsNow() const {
    std::vector<MfdSheet> out(kUsualSheets.begin(), kUsualSheets.end());
    if (energySheet_)
        out.push_back(MfdSheet::Energy);
    if (radarSheet_)
        out.push_back(MfdSheet::Radar);
    return out;
}

QStringList MfdModel::sheets() const {
    QStringList out;
    for (const MfdSheet sheet : sheetsNow())
        out.append(QLatin1String(kSheets[static_cast<std::size_t>(sheet)]));
    return out;
}

void MfdModel::follow() {
    if (!hooks_.settings().mfdFolds)
        foldsAt_.reset();
    showValues();
    showPit();
    showSummary();
}

void MfdModel::setTuner(const GarageTuner& tuner, const MotorSteps& motor) {
    tuner_ = tuner;
    motor_ = motor;
    std::vector<CarDial> dials = carDials(tuner_, true, motor_);
    if (dials != dials_) {
        dials_ = std::move(dials);
        dialsShown_.clear();
        for (const CarDial dial : dials_) {
            const DialWords& words = wordsOf(dial);
            dialsShown_.append(QVariantMap{{"title", QString::fromLatin1(words.title)},
                                           {"brief", QString::fromLatin1(words.brief)},
                                           {"low", QString::fromLatin1(words.low)},
                                           {"high", QString::fromLatin1(words.high)},
                                           {"rare", isRare(dial)},
                                           {"preset", dial == CarDial::Preset}});
        }
        MfdNav nav = nav_;
        nav.row = std::clamp(nav.row, 0, std::max(0, static_cast<int>(dials_.size()) - 1));
        emit dialsChanged();
        go(nav);
    }
    showValues();
    showSummary();
}

void MfdModel::update(const DriveState& car, std::uint64_t runId, double nowMs, const RaceDrivers& drivers,
                      const LapDeltaTracker& best, double lapLength) {
    nowMs_ = nowMs;
    lapLength_ = lapLength;
    if (foldsAt_ && nowMs >= *foldsAt_) {
        foldsAt_.reset();
        pressOpened_ = false;
        MfdNav nav = nav_;
        nav.folded = true;
        go(nav);
    }
    if (noticeEnds_ && nowMs >= *noticeEnds_) {
        noticeEnds_.reset();
        notice_.clear();
        emit noticeChanged();
    }
    std::optional<PitReading> pit = car.pit;
    if (pit && ordered_) {
        if (pit->orders == *ordered_ || nowMs > orderedUntil_)
            ordered_.reset();
        else
            pit->orders = *ordered_;
    }
    if (pit != pit_) {
        const bool before = pit_.has_value();
        pit_ = std::move(pit);
        if (pit_.has_value() != before)
            emit navChanged();
        showPit();
        showSummary();
    }
    const bool traction = 1.0 - car.traction > kWorking;
    const bool abs = 1.0 - car.brakes > kWorking;
    if (traction != traction_ || abs != abs_) {
        traction_ = traction;
        abs_ = abs;
        showValues();
    }
    double wear = 0.0;
    for (const TyreReading& tyre : car.tyres)
        wear += tyre.wearPct;
    // To 2 places, as the web's telemetry has it
    const double fuel = js::round(car.fuel * 100.0) / 100.0;
    if (fuelRun_ != runId) {
        fuelRun_ = runId;
        startFuel_ = fuel;
        burns_ = false;
    } else if (startFuel_ - fuel > 0.05) {
        burns_ = true;
    }
    setEnergySheet(car.motor || burns_);
    if (history_.update(
            car.times,
            {wear / static_cast<double>(car.tyres.size()), fuel, car.motor ? car.motor->charge : 0.0},
            runId)) {
        showLaps();
        showSummary();
    }
    if (std::string line = hud::tyresSummary(car.tyres, temperatureOf(hooks_.settings()));
        line != tyresLine_) {
        tyresLine_ = std::move(line);
        if (nav_.folded)
            showSummary();
    }
    if (!nav_.folded && shownTab() == MfdTab::Info && nav_.sheet == MfdSheet::Tyres)
        showTyres(car);
    if (shownTab() == MfdTab::Info && nav_.sheet == MfdSheet::Energy)
        showEnergy(car);

    const bool raced = race_ != nullptr;
    const bool moved = race_ != car.race;
    race_ = car.race;
    drivers_ = drivers;
    if (race_) {
        const bool relative = shownTab() == MfdTab::Info && nav_.sheet == MfdSheet::Relative;
        if ((relative && moved) || trends_.due(car.times.lap, runId)) {
            near_ = hud::relativeCars(*race_, car.place.s, car.place.forwards, lapLength, &best);
            trends_.update(near_, car.times.lap, runId);
        }
    } else {
        near_.clear();
        trends_ = {};
    }
    if (moved || raced != (race_ != nullptr))
        showRace();
}

std::array<int, 2> MfdModel::scrolls() const {
    if (!race_ || race_->position == 0)
        return {};
    const auto window =
        hud::standingsWindow(static_cast<int>(race_->order.size()), static_cast<int>(race_->position) - 1, 0);
    return {window.least, window.most};
}

void MfdModel::showRace() {
    QVariantMap relative;
    QVariantMap standings;
    const bool info = shownTab() == MfdTab::Info;
    if (race_ && info && !nav_.folded && nav_.sheet == MfdSheet::Relative) {
        const hud::RelativeSheet sheet = hud::relativeSheet(near_, trends_, drivers_.codes);
        QVariantList rows;
        for (const hud::RelativeSheet::Row& row : sheet.rows) {
            QVariantMap shown = drivers_.driver(row.car);
            shown["position"] = row.position;
            shown["compound"] = compoundOf(row.tyres);
            shown["laps"] = text(row.laps);
            shown["pit"] = row.inPits;
            shown["gap"] = text(row.gap);
            shown["trend"] = text(row.trend);
            shown["good"] = row.good;
            shown["close"] = row.close;
            rows.append(shown);
        }
        relative = {{"rows", rows},
                    {"ahead", text(sheet.ahead)},
                    {"catching", sheet.catching},
                    {"behind", text(sheet.behind)},
                    {"caught", sheet.caught}};
    }
    if (race_ && info && !nav_.folded && nav_.sheet == MfdSheet::Standings) {
        const hud::StandingsSheet sheet = hud::standingsSheet(*race_, nav_.scroll, drivers_.codes);
        QVariantList rows;
        for (const hud::StandingsSheet::Row& row : sheet.rows) {
            QVariantMap shown = drivers_.driver(row.car);
            shown["position"] = row.position;
            shown["gained"] = row.gained;
            shown["compound"] = compoundOf(row.tyres);
            shown["stops"] = text(row.stops);
            shown["best"] = text(row.best);
            shown["fastest"] = row.fastest;
            shown["gap"] = text(row.gap);
            rows.append(shown);
        }
        standings = {{"rows", rows},
                     {"broken", sheet.broken},
                     {"fastest", text(sheet.fastest)},
                     {"range", text(sheet.range)}};
    }
    showSummary();
    if (relative == relative_ && standings == standings_ && racing_ == racing())
        return;
    racing_ = racing();
    relative_ = std::move(relative);
    standings_ = std::move(standings);
    emit raceChanged();
}

void MfdModel::hide() {
    if (race_) {
        race_.reset();
        near_.clear();
        trends_ = {};
        showRace();
    }
    if (noticeEnds_) {
        noticeEnds_.reset();
        notice_.clear();
        emit noticeChanged();
    }
}

void MfdModel::press(MfdPress press) {
    const MfdNav before = nav_;
    const MfdMove move =
        mfdPress(before, press, static_cast<int>(dials_.size()), pit_.has_value(), scrolls(), sheetsNow());
    if (press == MfdPress::Toggle) {
        pressOpened_ = false;
        foldsAt_.reset();
    } else if (before.folded && !move.nav.folded) {
        pressOpened_ = true;
    }
    go(move.nav);
    if (move.turns != 0 && move.nav.tab == MfdTab::Pit)
        turnPit(move.nav.pitRow, move.turns);
    else if (move.turns != 0)
        turn(move.nav.row, move.turns);
    if (pressOpened_ && hooks_.settings().mfdFolds && !nav_.folded)
        foldsAt_ = nowMs_ + kFoldMs;
}

void MfdModel::turn(int row, int way) {
    if (row < 0 || static_cast<std::size_t>(row) >= dials_.size())
        return;
    const CarDial dial = dials_[static_cast<std::size_t>(row)];
    if (dial != CarDial::Preset) {
        if (const auto patch = dialStep(tuner_, dial, way, motor_))
            hooks_.turn(*patch);
        return;
    }
    const auto matching = matchingPreset(hooks_.settings().tunerPresets, tuner_);
    const int most = static_cast<int>(kTunerPresets) - 1;
    const int from = matching ? static_cast<int>(*matching) : way > 0 ? -1 : most + 1;
    const int to = std::clamp(from + way, 0, most);
    if (matching && to == static_cast<int>(*matching))
        return;
    const TunerPreset preset = hooks_.settings().tunerPresets[static_cast<std::size_t>(to)];
    hooks_.turn(presetFor(preset, tuner_));
    say("MPS preset", preset.name);
}

void MfdModel::turnPit(int row, int way) {
    if (!pit_ || row < 0 || row >= kPitRows)
        return;
    PitPlans plans = hooks_.settings().pitPlans;
    if (!pitStep(static_cast<PitRow>(row), way, pit_->orders, plans))
        return;
    ordered_ = pit_->orders;
    orderedUntil_ = nowMs_ + kOrderMs;
    hooks_.order(pit_->orders);
    if (plans != hooks_.settings().pitPlans) {
        PlayerSettings next = hooks_.settings();
        next.pitPlans = plans;
        hooks_.change(next);
    }
    showPit();
    showSummary();
}

void MfdModel::choosePreset(std::size_t slot) {
    const TunerPreset preset = hooks_.settings().tunerPresets[slot % kTunerPresets];
    lastPreset_ = slot % kTunerPresets;
    hooks_.turn(presetFor(preset, tuner_));
    say("MPS preset", preset.name);
}

void MfdModel::nextPreset() {
    const auto matching = matchingPreset(hooks_.settings().tunerPresets, tuner_);
    const auto base = matching ? matching : lastPreset_;
    choosePreset(base ? *base + 1 : 0);
}

void MfdModel::savePreset() {
    PlayerSettings next = hooks_.settings();
    const auto at = matchingPreset(next.tunerPresets, tuner_);
    if (!at)
        return;
    next.tunerPresets[*at] = capturedPreset(next.tunerPresets[*at], tuner_);
    const std::string name = next.tunerPresets[*at].name;
    hooks_.change(next);
    say("Preset saved", name);
}

void MfdModel::say(const char* label, const std::string& name) {
    noticeEnds_ = nowMs_ + kNoticeMs;
    notice_ = {{"label", QString::fromLatin1(label)}, {"name", text(name)}};
    emit noticeChanged();
}

void MfdModel::go(const MfdNav& nav) {
    if (nav == nav_)
        return;
    const MfdNav before = std::exchange(nav_, nav);
    showRace();
    emit navChanged();
    if (nav.tab == before.tab && nav.sheet == before.sheet)
        return;
    PlayerSettings next = hooks_.settings();
    next.mfdTab = kTabs[static_cast<std::size_t>(nav.tab)];
    next.mfdSheet = kSheets[static_cast<std::size_t>(nav.sheet)];
    hooks_.change(next);
}

void MfdModel::point(const MfdNav& nav) {
    pressOpened_ = false;
    foldsAt_.reset();
    go(nav);
}

void MfdModel::open(bool open) {
    MfdNav nav = nav_;
    nav.folded = !open;
    point(nav);
}

void MfdModel::showTab(const QString& tab) {
    MfdNav nav = nav_;
    if (const int at = indexIn(kTabs, tab.toStdString()); at >= 0)
        nav.tab = static_cast<MfdTab>(at);
    point(nav);
}

void MfdModel::showSheet(const QString& sheet) {
    MfdNav nav = nav_;
    if (const int at = indexIn(kSheets, sheet.toStdString()); at >= 0)
        nav.sheet = static_cast<MfdSheet>(at);
    point(nav);
}

void MfdModel::pointAt(int row) {
    MfdNav nav = nav_;
    nav.row = std::clamp(row, 0, std::max(0, static_cast<int>(dials_.size()) - 1));
    point(nav);
}

void MfdModel::step(int row, int way) {
    pointAt(row);
    turn(row, way < 0 ? -1 : 1);
}

void MfdModel::pointAtPit(int row) {
    MfdNav nav = nav_;
    nav.pitRow = std::clamp(row, 0, kPitRows - 1);
    point(nav);
}

void MfdModel::stepPit(int row, int way) {
    pointAtPit(row);
    turnPit(row, way < 0 ? -1 : 1);
}

void MfdModel::showPit() {
    QVariantMap now;
    QVariantList list;
    if (pit_) {
        const auto slot = [](CompoundSlot compound) {
            const std::string_view name = kCompoundSlotNames[static_cast<std::size_t>(compound)];
            return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
        };
        const PitPlans& plans = hooks_.settings().pitPlans;
        const hud::PitSheet sheet = hud::pitSheet(*pit_, plans);
        const auto picked = matchingPlan(plans, pit_->orders);
        now = {{"plan", text(sheet.plan)},
               {"picked", picked ? static_cast<int>(*picked) : -1},
               {"boxing", pit_->orders.boxing},
               {"compound", slot(pit_->orders.compound)},
               {"repair", text(sheet.repair)},
               {"repairs", sheet.repairs},
               {"stops", text(sheet.stops)},
               {"owes", sheet.owes},
               {"compounds", !sheet.twoCompounds ? 0 : *sheet.twoCompounds ? 1 : 2},
               {"damage", text(sheet.damage)},
               {"foot", text(sheet.foot)}};
        for (std::size_t i = 0; i < plans.size(); i++)
            list.append(QVariantMap{{"name", QStringLiteral("Plan ") + QChar(static_cast<char16_t>(u'A' + i))},
                                    {"compound", slot(plans[i].compound)},
                                    {"tyres", QString::fromLatin1(hud::compoundName(plans[i].compound))},
                                    {"repair", plans[i].repair}});
    }
    if (now == pitShown_ && list == plansShown_)
        return;
    pitShown_ = std::move(now);
    plansShown_ = std::move(list);
    emit pitChanged();
}

void MfdModel::showValues() {
    const TunerPresets& presets = hooks_.settings().tunerPresets;
    const auto at = matchingPreset(presets, tuner_);
    QVariantList now;
    for (const CarDial dial : dials_) {
        const DialFill fill = dialFill(tuner_, dial, motor_);
        const bool preset = dial == CarDial::Preset;
        now.append(QVariantMap{
            {"text",
             preset ? at ? text(presets[*at].name) : QStringLiteral("Custom") : text(dialText(tuner_, dial))},
            {"off", isOff(tuner_, dial)},
            {"active", (dial == CarDial::Traction && traction_) || (dial == CarDial::Abs && abs_)},
            {"filled", static_cast<int>(std::floor(fill.share * fill.pieces + 0.5))},
            {"pieces", fill.pieces}});
    }
    if (now == values_)
        return;
    values_ = std::move(now);
    emit valuesChanged();
}

void MfdModel::showSummary() {
    QStringList now;
    if (shownTab() == MfdTab::Pit) {
        now.append(text(hud::pitSummary(*pit_)));
    } else if (nav_.tab == MfdTab::Car) {
        for (const std::string& part : dialsSummary(tuner_))
            now.append(text(part));
    } else if (nav_.sheet == MfdSheet::Relative) {
        const auto next = hud::relativeSummary(near_, drivers_.codes);
        if (!next[0].empty())
            now.append(QStringLiteral("▲ ") + text(next[0]));
        if (!next[1].empty())
            now.append(QStringLiteral("▼ ") + text(next[1]));
        if (now.isEmpty())
            now.append(QStringLiteral("Clear"));
    } else if (nav_.sheet == MfdSheet::Standings) {
        now.append(race_ && race_->position > 0
                       ? QStringLiteral("P%1/%2").arg(race_->position).arg(race_->order.size())
                       : text(hud::lapsText(history_.laps().size())));
    } else if (nav_.sheet == MfdSheet::Energy) {
        now.append(text(energyLine_));
    } else {
        now.append(text(tyresLine_));
    }
    if (now == summary_)
        return;
    summary_ = std::move(now);
    emit summaryChanged();
}

void MfdModel::showLaps() {
    const hud::LapsSheet sheet = hud::lapsSheet(history_.laps());
    QVariantList rows;
    for (const hud::LapsSheet::Row& row : sheet.rows) {
        QVariantList sectors;
        QVariantList best;
        for (std::size_t i = 0; i < 3; i++) {
            sectors.append(text(row.sectors[i]));
            best.append(row.bestSectors[i]);
        }
        rows.append(QVariantMap{{"lap", row.lap},
                                {"time", text(row.time)},
                                {"sectors", sectors},
                                {"valid", row.valid},
                                {"best", row.best},
                                {"bestSectors", best}});
    }
    laps_ = {{"rows", rows}, {"best", text(sheet.best)}, {"count", text(sheet.count)}};
    emit lapsChanged();
}

void MfdModel::showTyres(const DriveState& car) {
    const PlayerSettings& settings = hooks_.settings();
    const hud::TemperatureUnit unit = temperatureOf(settings);
    const hud::TyreCardReadings card = hud::tyreCardReadings(
        car.tyres, car.tyreWindow, unit,
        settings.pressureUnit == "psi" ? hud::PressureUnit::Psi : hud::PressureUnit::Bar);
    const hud::TyresSheet sheet = hud::tyresSheet(car.tyres, car.tyreWindow, history_.laps(), unit);
    QVariantList corners;
    for (std::size_t i = 0; i < kWheels; i++) {
        const hud::TyreCornerReadings& c = card.corners[i];
        const hud::TyresSheet::Corner& own = sheet.corners[i];
        corners.append(QVariantMap{
            {"edge", colourOf(c.edge)},
            {"bands", QVariantList{colourOf(c.bands[0]), colourOf(c.bands[1]), colourOf(c.bands[2])}},
            {"treadFill", c.treadFill},
            {"flatSpot", c.flatSpot.value_or(-1.0)},
            {"temperature", text(c.temperature)},
            {"temperatureColour", colourOf(c.temperatureColour)},
            {"pressure", text(c.pressure)},
            {"pressureDelta", text(c.pressureDelta)},
            {"deltaTone", QString::fromLatin1(toneName(c.deltaTone))},
            {"tread", text(own.tread)},
            {"brakes", text(own.brakes)},
            {"worst", own.worst ? QString::fromLatin1(conditionName(*own.worst)) : QString()}});
    }
    QVariantMap now{{"window", text(sheet.window)},
                    {"heat", text(sheet.heat)},
                    {"tooHot", sheet.tooHot},
                    {"treadLeft", text(sheet.treadLeft)},
                    {"corners", corners}};
    if (now == tyres_)
        return;
    tyres_ = std::move(now);
    emit tyresChanged();
}

void MfdModel::showEnergy(const DriveState& car) {
    hud::EnergyNow now;
    if (car.motor)
        now.charge = car.motor->charge;
    if (car.boost) {
        now.toGive = car.boost->toGive;
        now.toCharge = car.boost->toCharge;
        now.lapCharge = car.boost->lapCharge;
    }
    for (const CarDial dial : {CarDial::MotorDrive, CarDial::Energy})
        if (std::ranges::find(dials_, dial) != dials_.end())
            now.mode = dialText(tuner_, dial);
    now.fuel = js::round(car.fuel * 100.0) / 100.0;
    now.burns = burns_;
    if (const RaceState* race = car.race.get()) {
        now.lap = race->lap;
        if (race->laps && *race->laps > 0 && race->phase != RaceState::Phase::Finished) {
            const auto own = std::ranges::find(race->order, true, &RaceState::Standing::player);
            const double done = own != race->order.end() ? own->distance / lapLength_
                                                         : race->lap - 1 + car.place.s / lapLength_;
            now.lapsToGo = js::max(0.0, *race->laps - done);
        }
    }
    std::string line = burns_ ? js::toFixed(now.fuel, 1) + " kg  " : std::string();
    line += js::text(js::round(now.charge.value_or(0.0))) + "%";
    if (line != energyLine_) {
        energyLine_ = std::move(line);
        showSummary();
    }
    if (nav_.folded)
        return;
    const hud::EnergySheet sheet = hud::energySheet(now, history_.laps());
    constexpr std::array kTones{"", "good", "caution"};
    QVariantMap shown{{"battery", sheet.battery},
                      {"charge", js::round(sheet.charge)},
                      {"share", clamp(sheet.charge / 100.0, 0.0, 1.0)},
                      {"toGive", text(sheet.toGive)},
                      {"noneToGive", sheet.noneToGive},
                      {"toCharge", text(sheet.toCharge)},
                      {"noneToCharge", sheet.noneToCharge},
                      {"chargeLimit", text(sheet.chargeLimit)},
                      {"mode", text(sheet.mode)},
                      {"perLap", text(sheet.perLap)},
                      {"drains", sheet.drains},
                      {"outlook", text(sheet.outlook)},
                      {"runsFlat", sheet.runsFlat},
                      {"burns", sheet.burns},
                      {"fuel", text(sheet.fuel)},
                      {"fuelLaps", text(sheet.fuelLaps)},
                      {"fuelPerLap", text(sheet.fuelPerLap)},
                      {"target", text(sheet.target)},
                      {"foot", text(sheet.foot)},
                      {"tone", QString::fromLatin1(kTones[static_cast<std::size_t>(sheet.footTone)])},
                      {"advice", text(sheet.advice)}};
    if (shown == energy_)
        return;
    energy_ = std::move(shown);
    emit energyChanged();
}

} // namespace lcd
