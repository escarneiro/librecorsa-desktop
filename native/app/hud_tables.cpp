#include "app/hud_tables.hpp"

#include "app/hud_model.hpp"
#include "app/race_drivers.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/mfd_sheets.hpp"
#include "hud/race_tables.hpp"
#include "sim/drive_state.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <utility>

namespace lcd {

namespace {

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

QVariant known(const std::optional<double>& value) {
    return value ? QVariant(*value) : QVariant();
}

QColor colourOf(const hud::Rgb& c) {
    const auto channel = [](double v) {
        return std::isfinite(v) ? static_cast<int>(js::max(0.0, js::min(255.0, v))) : 0;
    };
    return {channel(c.r), channel(c.g), channel(c.b)};
}

/// Puts it in its place. @returns whether it is another one
template <typename T> bool renew(T& kept, T now) {
    if (kept == now)
        return false;
    kept = std::move(now);
    return true;
}

} // namespace

void HudTables::update(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    book_.update({.runId = about.runId,
                  .lap = car.times.lap,
                  .last = car.times.last,
                  .lastCounts = car.times.lastCounts,
                  .sectors = car.times.sectors,
                  .bestSectors = car.times.bestSectors,
                  .fuel = in.fuel,
                  .speed = in.speedKmh});
    if (!about.shown)
        return;
    race_ = car.race;
    lapLength_ = about.lapLength;
    lapTime_ = car.times.best ? car.times.best : car.times.last;
    updateRows(car.race.get(), about);
    updateTyres(car, about);
    updateCar(car, in, about);

    constexpr std::array kStates{"toCome", "running", "done"};
    QVariantList sectors;
    for (const hud::SectorRead& read : hud::sectorReads(in, book_.startBests()))
        sectors.append(QVariantMap{{"state", kStates[static_cast<std::size_t>(read.state)]},
                                   {"time", text(read.time)},
                                   {"delta", text(read.delta)},
                                   {"mark", !read.mark                      ? ""
                                            : *read.mark == hud::Tone::Best ? "best"
                                            : *read.mark == hud::Tone::Gain ? "pb"
                                                                            : "slower"},
                                   {"colour", HudModel::colour(read.mark.value_or(hud::Tone::Slate))}});
    if (renew(sectors_, std::move(sectors)))
        emit sectorsChanged();

    QVariantList laps;
    for (const hud::DrivenLap& lap : book_.laps()) {
        QVariantList through;
        for (const std::optional<double>& sector : lap.sectors)
            through.append(text(sector ? hud::formatSectorTime(*sector) : std::string(hud::kNoTime)));
        laps.append(QVariantMap{{"lap", lap.lap},
                                {"time", text(hud::formatLapTime(lap.ms))},
                                {"sectors", through},
                                {"valid", lap.valid},
                                {"best", lap.valid && car.times.best && lap.ms <= *car.times.best + 0.5}});
    }
    if (renew(laps_, std::move(laps)))
        emit lapsChanged();

    const hud::FuelSheet fuel = hud::fuelSheet(in.fuel, about.fuelPerLap, book_.startFuel(), car.race.get(),
                                               car.place.s / about.lapLength);
    if (renew(fuel_, {{"fuel", fuel.fuel},
                      {"perLap", known(fuel.perLap)},
                      {"laps", known(fuel.laps)},
                      {"toGo", known(fuel.toGo)},
                      {"marginLaps", known(fuel.marginLaps())},
                      {"marginKg", known(fuel.marginKg())},
                      {"used", fuel.used},
                      {"share", fuel.share},
                      {"low", fuel.low}}))
        emit fuelChanged();
}

void HudTables::updateRows(const RaceState* race, const About& about) {
    constexpr std::array kKinds{"grid", "green", "caution", "blue", "lastLap", "finished", "out"};
    std::vector<hud::FieldRow> now = race != nullptr ? hud::fieldRows(*race) : std::vector<hud::FieldRow>();
    QVariantMap flag;
    if (race != nullptr) {
        const hud::RaceFlag shown = hud::raceFlag(*race);
        flag = {{"kind", kKinds[static_cast<std::size_t>(shown.kind)]}, {"word", text(shown.word)}};
    }
    if (race != nullptr) {
        moves_++;
        emit moved();
    }
    const bool same = now == fieldRows_ && rows_.size() == static_cast<qsizetype>(now.size());
    if (!renew(flag_, std::move(flag)) && same)
        return;
    if (!same) {
        fieldRows_ = std::move(now);
        rows_.clear();
        for (const hud::FieldRow& row : fieldRows_) {
            const QString colour = about.drivers.colour(row.car);
            rows_.append(QVariantMap{
                {"position", row.position},
                {"code", about.drivers.code(row.car)},
                {"colour", colour},
                {"dark", hud::darkInkOn(colour.mid(1).toUInt(nullptr, 16))},
                {"player", row.player},
                {"out", row.out},
                {"disqualified", row.disqualified},
                {"finished", row.finished},
                {"penalty", row.penalty},
                {"compound", text(std::string(kCompoundSlotNames[static_cast<std::size_t>(row.tyres)]))},
                {"inPits", row.inPits},
                {"stops", row.stops},
                {"toLeader", text(row.toLeader)},
                {"interval", text(row.interval)},
                {"gap", text(row.gap)},
                {"ahead", row.ahead},
                {"side", row.side},
                {"change", text(row.change)},
                {"trend", row.trend},
                {"last", text(row.last)},
                {"best", text(row.best)},
                {"fastest", row.fastest},
                {"fastestNow", row.fastestNow}});
        }
    }
    emit rowsChanged();
}

void HudTables::updateTyres(const DriveState& car, const About& about) {
    std::array<bool, kWheels> flat{};
    if (car.damage)
        flat = car.damage->punctured;
    QVariantList tyres;
    for (const hud::TyreSheet& tyre :
         hud::tyreSheets(car.tyres, car.tyreWindow, flat, about.temperature, about.pressure)) {
        QVariantList strips;
        for (const hud::TyreSheet::Strip& strip : tyre.strips)
            strips.append(QVariantMap{
                {"temp", text(strip.temperature)}, {"heat", colourOf(strip.heat)}, {"level", strip.level}});
        tyres.append(QVariantMap{{"temp", text(tyre.temperature)},
                                 {"outside", tyre.outside},
                                 {"strips", strips},
                                 {"pressure", text(tyre.pressure)},
                                 {"offset", text(tyre.offset)},
                                 {"offsetGood", tyre.offsetGood},
                                 {"brake", text(tyre.brake)},
                                 {"glow", colourOf(tyre.glow)},
                                 {"life", tyre.life},
                                 {"flat", tyre.flat},
                                 {"condition", text(tyre.condition)}});
    }
    QString low = text(hud::formatTemperature(car.tyreWindow[0], about.temperature));
    low.chop(1);
    const bool window =
        renew(window_, {low, text(hud::formatTemperature(car.tyreWindow[1], about.temperature))});
    if (renew(tyres_, std::move(tyres)) || window)
        emit tyresChanged();
}

void HudTables::updateCar(const DriveState& car, const hud::BladeInputs& in, const About& about) {
    constexpr double kGravity = 9.81;
    const hud::ConditionLine line = hud::conditionLine(car.damage);
    const DamageReading whole{};
    const DamageReading& damage = car.damage ? *car.damage : whole;
    QVariantList corners;
    QVariantList flats;
    for (std::size_t i = 0; i < kWheels; i++) {
        corners.append(damage.suspension[i]);
        flats.append(damage.punctured[i]);
    }
    const auto dial = [&](TunerDial which) { return about.tuner[static_cast<std::size_t>(which)]; };
    const auto level = [](const std::optional<double>& value) {
        return value && *value > 0.0 ? text(js::text(*value)) : QStringLiteral("Off");
    };
    const bool traction = dial(TunerDial::TractionLevel).value_or(0.0) > 0.0;
    const bool condition =
        renew(condition_, {{"words", text(line.words)}, {"colour", HudModel::colour(line.tone)}});
    const bool broken = renew(damage_, {{"overall", damage.overall},
                                        {"front", damage.front},
                                        {"rear", damage.rear},
                                        {"left", damage.left},
                                        {"right", damage.right},
                                        {"corners", corners},
                                        {"flats", flats},
                                        {"out", damage.out}});
    const bool dials =
        renew(car_, {{"tc", level(dial(TunerDial::TractionLevel))},
                     {"tcCut", traction ? text(js::text(dial(TunerDial::TractionCutLevel).value_or(0.0)))
                                        : QStringLiteral("--")},
                     // Only a car with a dial for it has this one
                     {"tcSlip", dial(TunerDial::TractionSlipAngleLevel)
                                    ? level(dial(TunerDial::TractionSlipAngleLevel))
                                    : QString()},
                     {"abs", level(dial(TunerDial::AbsLevel))},
                     {"bias", text(js::toFixed(in.brakeBias, 1))},
                     {"migration", text(js::toFixed(dial(TunerDial::BrakeMigrationPct).value_or(0.0), 1))},
                     {"map", text(js::text(in.engineMap))},
                     {"downforce", text(js::text(js::round(car.chassis.downforce / kGravity)))},
                     {"balance", text(js::toFixed(car.chassis.balance, 1))},
                     {"top", text(hud::formatSpeed(book_.topSpeed(), in.unit))},
                     {"topUnit", text(hud::speedUnit(in.unit))}});
    if (condition || broken || dials)
        emit carChanged();
}

void HudTables::clear() {
    book_ = {};
    race_.reset();
    fieldRows_.clear();
    rows_.clear();
    flag_.clear();
    laps_.clear();
    emit rowsChanged();
    emit lapsChanged();
}

std::size_t HudTables::playersRow() const {
    const auto me = std::ranges::find(fieldRows_, true, &hud::FieldRow::player);
    return me == fieldRows_.end() ? 0 : static_cast<std::size_t>(me - fieldRows_.begin());
}

QVariantList HudTables::leaders(int lines) const {
    QVariantList out;
    for (const std::size_t at :
         hud::leadersAndPlayer(fieldRows_.size(), playersRow(), static_cast<std::size_t>(std::max(0, lines))))
        out.append(static_cast<int>(at));
    return out;
}

QVariantList HudTables::around(int lines) const {
    QVariantList out;
    const auto most = static_cast<std::size_t>(std::max(0, lines));
    const std::size_t first = hud::roundThePlayer(fieldRows_.size(), playersRow(), most);
    for (std::size_t i = first; i < std::min(fieldRows_.size(), first + most); i++)
        out.append(static_cast<int>(i));
    return out;
}

QVariantList HudTables::near(int lines) const {
    QVariantList out;
    if (!race_)
        return out;
    for (const hud::RoadRow& row :
         hud::roadWindow(*race_, lapLength_, lapTime_, static_cast<std::size_t>(std::max(0, lines))))
        out.append(QVariantMap{{"row", row.position - 1},
                               {"laps", text(row.laps).replace("L", " L")},
                               {"gap", text(row.gap)},
                               {"road", text(row.road)}});
    return out;
}

} // namespace lcd
