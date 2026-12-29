#include "app/garage_model.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/car_setup.hpp"

#include <QClipboard>
#include <QColor>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace lcd {

namespace {

QString qs(const std::string& s) {
    return QString::fromStdString(s);
}

/// The dials' names on the dashboard (the web's `DIAL_NAMES`): menu.garage keys by row id
QString dialKey(const std::string& id) {
    static const std::vector<std::pair<std::string, QString>> names{
        {"tcLevel", "dialTc"},   {"tc2Level", "dialTc2"},         {"absLevel", "dialAbs"},
        {"brakeBiasPct", "dialBias"}, {"diffEntry", "dialDiffEntry"}, {"diffExit", "dialDiffExit"},
        {"engineMap", "dialEngineMap"}};
    for (const auto& [row, key] : names)
        if (row == id)
            return key;
    return {};
}

/// An effect's text without the arrow some start with (the web's `plain`)
QString plain(const std::string& effect) {
    static const QRegularExpression arrow(QStringLiteral("^[\u25B2\u25BC\u25B4\u25BE]\\s*"));
    return qs(effect).remove(arrow);
}

/// The web's `isChanged`: the dials have no fixed baseline
bool changed(const SetupRow& row, double value) {
    return row.kind != SetupRow::Kind::Tuner && std::abs(value - row.base) > 1e-6;
}

bool isPressure(const SetupRow& row) {
    return row.kind == SetupRow::Kind::Tyre && row.field < 4;
}

constexpr double kPsiPerBar = 14.5037738;
/// Notes that can't be undone go after this (ms)
constexpr int kNoteMs = 2400;

} // namespace

GarageModel::GarageModel(Hooks hooks, Folders folders, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), folders_(std::move(folders)) {
    noteTimer_.setSingleShot(true);
    connect(&noteTimer_, &QTimer::timeout, this, &GarageModel::dismissNote);
    copiedTimer_.setSingleShot(true);
    connect(&copiedTimer_, &QTimer::timeout, this, [this] {
        copied_.clear();
        emit copiedChanged();
    });
}

void GarageModel::setWorld(World world) {
    const bool newCar = world.car != car_ || (world.car && world.car->garageKey != garageKey_);
    car_ = world.car;
    model_ = car_ ? car_->model : std::string();
    garageKey_ = car_ ? car_->garageKey : std::string();
    ownTyres_ = world.ownTyres;
    state_ = world.setup;
    compound_ = world.compound;
    aeroPackage_ = world.aeroPackage;
    speedUnit_ = world.speedUnit;
    presets_ = std::move(world.presets);
    pressureUnit_ = world.pressureUnit;
    temperatureUnit_ = world.temperatureUnit;
    assistPreset_ = world.assistPreset;
    buildPages();
    if (newCar) {
        undo_ = {};
        note_.clear();
        noteTimer_.stop();
        emit noteChanged();
    }
    emit carChanged();
    emit valuesChanged();
    emit presetsChanged();
}

void GarageModel::setOwnTyres(const TyreSetup& own, bool on) {
    ownTyres_ = own;
    if (on)
        state_.tyres = own;
    buildPages();
    emit carChanged();
    emit valuesChanged();
}

void GarageModel::setFitted(CompoundSlot compound, const TyreSetup& own, bool on) {
    compound_ = compound;
    setOwnTyres(own, on);
}

void GarageModel::buildPages() {
    sheet_ = car_ ? sheetFor(car_->garage.sheet, ownTyres_) : std::vector<SetupGroup>{};
    shown_ = car_ ? sheetOnPreset(sheet_, car_->garage, assistPreset_) : sheet_;
    pages_.clear();
    for (const SetupGroup& group : shown_) {
        QVariantList rows;
        for (const SetupRow& row : group.rows)
            rows.append(QVariantMap{{"id", qs(row.id)},
                                    {"label", qs(row.label)},
                                    {"dial", dialKey(row.id)},
                                    {"toggle", row.toggle},
                                    {"tuner", row.kind == SetupRow::Kind::Tuner},
                                    {"min", row.min},
                                    {"max", row.max},
                                    {"step", row.step},
                                    {"base", row.base},
                                    {"invert", row.invert},
                                    {"more", plain(row.more)},
                                    {"less", plain(row.less)}});
        QStringList extras;
        for (const std::string& extra : group.extras)
            extras.append(qs(extra));
        pages_.append(QVariantMap{{"id", qs(group.id)},
                                  {"label", qs(group.label)},
                                  {"shortLabel", qs(group.shortLabel)},
                                  {"extras", extras},
                                  {"rows", rows}});
    }
}

void GarageModel::setTuner(const GarageTuner& tuner) {
    if (tuner == state_.tuner)
        return;
    state_.tuner = tuner;
    emit valuesChanged();
}

void GarageModel::setTemperatureUnit(const std::string& unit) {
    temperatureUnit_ = unit;
}

void GarageModel::setSpeedUnit(const std::string& unit) {
    if (unit == speedUnit_)
        return;
    speedUnit_ = unit;
    emit valuesChanged();
}

namespace {

QColor colourOf(const hud::Rgb& c) {
    if (std::isnan(c.r) || std::isnan(c.g) || std::isnan(c.b))
        return Qt::transparent;
    return QColor::fromRgb(static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b));
}

QString toneName(hud::CardTone tone) {
    switch (tone) {
    case hud::CardTone::Fog: return "fog";
    case hud::CardTone::Slate: return "slate";
    case hud::CardTone::Ideal: return "ideal";
    case hud::CardTone::Caution: return "caution";
    case hud::CardTone::Loss: return "loss";
    }
    return "slate";
}

QString conditionName(hud::TyreCondition condition) {
    switch (condition) {
    case hud::TyreCondition::Grain: return "grain";
    case hud::TyreCondition::Blister: return "blister";
    case hud::TyreCondition::FlatSpot: return "flat";
    case hud::TyreCondition::Dirt: return "dirt";
    }
    return "dirt";
}

} // namespace

void GarageModel::setLive(const std::optional<DriveState>& car) {
    if (!car || !watching_) {
        if (!liveTyres_.isEmpty()) {
            liveTyres_.clear();
            emit liveTyresChanged();
        }
        return;
    }
    const hud::TyreCardReadings card = hud::tyreCardReadings(
        car->tyres, car->tyreWindow,
        temperatureUnit_ == "f" ? hud::TemperatureUnit::Fahrenheit : hud::TemperatureUnit::Celsius,
        pressureUnit_ == "psi" ? hud::PressureUnit::Psi : hud::PressureUnit::Bar);
    QVariantList corners;
    for (const hud::TyreCornerReadings& c : card.corners) {
        QVariantList conditions;
        for (const hud::TyreCondition k : c.conditions)
            conditions.append(conditionName(k));
        corners.append(QVariantMap{{"edge", colourOf(c.edge)},
                                   {"bands", QVariantList{colourOf(c.bands[0]), colourOf(c.bands[1]),
                                                          colourOf(c.bands[2])}},
                                   {"treadFill", c.treadFill},
                                   {"innerLeft", c.innerLeft},
                                   {"flatSpot", c.flatSpot.value_or(-1.0)},
                                   {"brakeFill", c.brakeFill},
                                   {"brakeColour", colourOf(c.brakeColour)},
                                   {"coreTick", c.coreTick.value_or(-1.0)},
                                   {"life", qs(c.life)},
                                   {"lifeTone", toneName(c.lifeTone)},
                                   {"temperature", qs(c.temperature)},
                                   {"temperatureColour", colourOf(c.temperatureColour)},
                                   {"pressure", qs(c.pressure)},
                                   {"pressureDelta", qs(c.pressureDelta)},
                                   {"deltaTone", toneName(c.deltaTone)},
                                   {"brake", qs(c.brake)},
                                   {"padGrip", qs(c.padGrip)},
                                   {"conditions", conditions}});
    }
    liveTyres_ = QVariantMap{{"window", qs(card.window)}, {"compound", compoundName()}, {"corners", corners}};
    emit liveTyresChanged();
}

void GarageModel::setAssistPreset(const std::string& preset) {
    if (preset == assistPreset_)
        return;
    assistPreset_ = preset;
    buildPages();
    emit carChanged();
    emit valuesChanged();
}

void GarageModel::setPressureUnit(const std::string& unit) {
    if (unit == pressureUnit_)
        return;
    pressureUnit_ = unit;
    emit valuesChanged();
}

const SetupRow* GarageModel::rowOf(const QString& id) const {
    const std::string wanted = id.toStdString();
    for (const SetupGroup& group : sheet_)
        for (const SetupRow& row : group.rows)
            if (row.id == wanted)
                return &row;
    return nullptr;
}

QString GarageModel::shown(const SetupRow& row, double value) const {
    // A pressure in the player's unit (the sheet keeps psi), to 2 places in bar and 1 in psi
    if (isPressure(row)) {
        const bool psi = pressureUnit_ == "psi";
        const double bar = value / kPsiPerBar;
        return qs(js::toFixed(psi ? bar * kPsiPerBar : bar, psi ? 1 : 2) + (psi ? " psi" : " bar"));
    }
    return qs(rowText(row, value));
}

QVariantMap GarageModel::values() const {
    QVariantMap out;
    for (const SetupGroup& group : sheet_)
        for (const SetupRow& row : group.rows) {
            const double value = rowValue(row, state_);
            out[qs(row.id)] = QVariantMap{{"value", value},
                                            {"text", shown(row, value)},
                                            {"baseText", shown(row, row.base)},
                                            {"changed", changed(row, value)}};
        }
    return out;
}

QVariantMap GarageModel::changedCounts() const {
    QVariantMap out;
    for (const SetupGroup& group : shown_)
        out[qs(group.id)] = static_cast<int>(
            std::ranges::count_if(group.rows, [this](const SetupRow& row) { return changed(row, rowValue(row, state_)); }));
    return out;
}

QVariantList GarageModel::presets() const {
    QVariantList out;
    for (const GaragePreset& preset : presets_)
        out.append(QVariantMap{{"id", qs(preset.id)}, {"name", qs(preset.name)}});
    return out;
}

QString GarageModel::onlyTyre() const {
    return car_ ? qs(car_->garage.onlyTyre) : QString();
}

QVariantList GarageModel::compounds() const {
    QVariantList out;
    if (car_ && car_->garage.onlyTyre.empty())
        for (const std::string_view name : kCompoundSlotNames)
            out.append(qs(std::string(name)));
    return out;
}

QString GarageModel::compoundName() const {
    return qs(std::string(kCompoundSlotNames[static_cast<std::size_t>(compound_)]));
}

bool GarageModel::choosesAero() const {
    return car_ && !hasOneAeroPackage(*car_);
}

QString GarageModel::aeroPackageName() const {
    return qs(std::string(kAeroPackageNames[static_cast<std::size_t>(aeroPackage_)]));
}

bool GarageModel::offers(AeroPackage package) const {
    return car_ && car_->aeroPackages[static_cast<std::size_t>(package)] !=
                       car_->aeroPackages[static_cast<std::size_t>(AeroPackage::Balanced)];
}

QStringList GarageModel::aeroPackages() const {
    QStringList out;
    for (std::size_t i = 0; i < kAeroPackages; i++)
        if (const auto package = static_cast<AeroPackage>(i);
            package == AeroPackage::Balanced || offers(package))
            out.append(qs(std::string(kAeroPackageNames[i])));
    return out;
}

QVariantMap GarageModel::aeroEffect() const {
    if (!choosesAero())
        return {};
    const auto of = [this](AeroPackage package) { return packageEffect(*car_, state_.chassis, package); };
    const auto kilograms = [](double newtons) {
        const double kg = js::round(newtons / 9.81);
        return QStringLiteral("%1%2 kg").arg(kg > 0.0 ? "+" : kg < 0.0 ? "\u2212" : "").arg(std::abs(kg), 0, 'f', 0);
    };
    const bool miles = speedUnit_ == "mph";
    QVariantMap out{{"speed", QStringLiteral("%1 %2")
                                  .arg(js::round(miles ? kPackageSpeed / 1.609344 : kPackageSpeed), 0, 'f', 0)
                                  .arg(miles ? "mph" : "km/h")}};
    if (aeroPackage_ == AeroPackage::Balanced) {
        // The range between the two, where the car has both
        if (!offers(AeroPackage::LowDownforce) || !offers(AeroPackage::HighDownforce))
            return {};
        out["low"] = kilograms(of(AeroPackage::LowDownforce).downforce);
        out["high"] = kilograms(of(AeroPackage::HighDownforce).downforce);
    } else {
        const PackageEffect effect = of(aeroPackage_);
        out["downforce"] = kilograms(effect.downforce);
        out["drag"] = kilograms(effect.drag);
    }
    return out;
}

void GarageModel::setCompound(const QString& id) {
    const auto found = std::ranges::find(kCompoundSlotNames, id.toStdString());
    if (!car_ || found == kCompoundSlotNames.end() || id == compoundName())
        return;
    compound_ = static_cast<CompoundSlot>(found - kCompoundSlotNames.begin());
    if (hooks_.compound)
        hooks_.compound(compound_);
    emit valuesChanged();
}

void GarageModel::setAeroPackage(const QString& id) {
    const auto found = std::ranges::find(kAeroPackageNames, id.toStdString());
    if (!car_ || found == kAeroPackageNames.end() || id == aeroPackageName())
        return;
    aeroPackage_ = static_cast<AeroPackage>(found - kAeroPackageNames.begin());
    if (hooks_.aeroPackage)
        hooks_.aeroPackage(aeroPackage_);
    emit valuesChanged();
}

QString GarageModel::textOf(const QString& rowId, double value) const {
    const SetupRow* row = rowOf(rowId);
    return row ? shown(*row, value) : QString();
}

void GarageModel::put(const SetupState& next, bool chassis, bool tyres, bool dials) {
    state_ = next;
    if (chassis && hooks_.chassis)
        hooks_.chassis(next.chassis);
    if (tyres && hooks_.tyres)
        hooks_.tyres(next.tyres);
    if (dials && hooks_.dials)
        hooks_.dials(next.tuner);
    emit valuesChanged();
}

std::function<void()> GarageModel::whatIs() {
    return [this, setup = state_, compound = compoundName(), aero = aeroPackageName()] {
        setCompound(compound);
        setAeroPackage(aero);
        put(setup, true, true, true);
    };
}

void GarageModel::setValue(const QString& rowId, double value) {
    const SetupRow* row = rowOf(rowId);
    if (!row)
        return;
    const SetupState next = withRowValue(*row, state_, value);
    switch (row->kind) {
    case SetupRow::Kind::Tyre:
        put(next, false, true, false);
        break;
    case SetupRow::Kind::Tuner: {
        // Only that dial: the others stay as the car has them
        GarageTuner dial{};
        dial[row->field] = next.tuner[row->field];
        state_ = next;
        if (hooks_.dials)
            hooks_.dials(dial);
        emit valuesChanged();
        break;
    }
    default:
        put(next, true, false, false);
    }
}

void GarageModel::resetRow(const QString& rowId) {
    if (const SetupRow* row = rowOf(rowId))
        setValue(rowId, row->base);
}

void GarageModel::resetPage(const QString& pageId) {
    const std::string wanted = pageId.toStdString();
    const auto group = std::ranges::find_if(sheet_, [&wanted](const SetupGroup& g) { return g.id == wanted; });
    if (group == sheet_.end())
        return;
    const std::function<void()> before = whatIs();
    SetupState next = state_;
    bool chassis = false;
    bool tyres = false;
    for (const SetupRow& row : group->rows) {
        if (row.kind == SetupRow::Kind::Tuner)
            continue;
        next = withRowValue(row, next, row.base);
        (row.kind == SetupRow::Kind::Tyre ? tyres : chassis) = true;
    }
    put(next, chassis, tyres, false);
    setNote({{"key", "pageReset"}, {"page", qs(group->label)}}, before);
}

void GarageModel::resetAll() {
    const std::function<void()> before = whatIs();
    put({.chassis = ChassisSetup{}, .tyres = ownTyres_, .tuner = state_.tuner}, true, true, false);
    setAeroPackage(QStringLiteral("balanced"));
    setNote({{"key", "allReset"}}, before);
}

void GarageModel::savePreset(const QString& name) {
    // An unnamed save gets the first free "Setup N": a matching name below means overwrite
    QString label = name.trimmed();
    if (label.isEmpty()) {
        std::set<QString> taken;
        for (const GaragePreset& preset : presets_)
            taken.insert(qs(preset.name).toLower());
        std::size_t n = presets_.size() + 1;
        while (taken.contains(QStringLiteral("setup %1").arg(n)))
            n++;
        label = QStringLiteral("Setup %1").arg(n);
    }
    const auto existing = std::ranges::find_if(
        presets_, [&label](const GaragePreset& preset) { return qs(preset.name).toLower() == label.toLower(); });
    // A full list takes no new setup; a save over an existing name still works
    if (existing == presets_.end() && presets_.size() >= kGaragePresetsMost) {
        setNote({{"key", "listFull"}, {"max", static_cast<int>(kGaragePresetsMost)}});
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    GaragePreset preset{.id = existing != presets_.end() ? existing->id
                                                          : QString::number(now, 36).toStdString(),
                        // As JavaScript's `slice(0, 32)`: UTF-16 units
                        .name = label.left(32).toStdString(),
                        .savedAt = static_cast<double>(now),
                        .chassis = state_.chassis,
                        .tyres = state_.tyres,
                        .tuner = state_.tuner,
                        .compound = compoundName().toStdString(),
                        .aero = aeroPackageName().toStdString(),
                        .kept = {}};
    std::vector<GaragePreset> next{preset};
    for (const GaragePreset& other : presets_)
        if (other.id != preset.id)
            next.push_back(other);
    if (next.size() > kGaragePresetsMost)
        next.resize(kGaragePresetsMost);
    presets_ = next;
    emit presetsChanged();
    const bool kept = !hooks_.keepPresets || hooks_.keepPresets(presets_);
    setNote(kept ? QVariantMap{{"key", "saved"}, {"name", qs(preset.name)}} : QVariantMap{{"key", "saveBlocked"}});
}

void GarageModel::loadPreset(const QString& id) {
    const std::string wanted = id.toStdString();
    const auto preset = std::ranges::find_if(presets_, [&wanted](const GaragePreset& p) { return p.id == wanted; });
    if (preset == presets_.end())
        return;
    loadSetup(*preset);
}

void GarageModel::loadSetup(const GaragePreset& preset) {
    const std::function<void()> before = whatIs();
    // A word that names none leaves what is on the car. The compound first: the web puts it on after the pressures,
    // which then aren't those saved.
    setCompound(qs(preset.compound));
    setAeroPackage(qs(preset.aero));
    // Every value back through the sheet's own ranges, as the sliders would give them
    put(withPreset(sheet_, state_, preset.chassis, preset.tyres, preset.tuner), true, true, true);
    setNote({{"key", "loaded"}, {"name", qs(preset.name)}}, before);
}

void GarageModel::keepPresets(std::vector<GaragePreset> presets) {
    presets_ = std::move(presets);
    emit presetsChanged();
    if (hooks_.keepPresets)
        hooks_.keepPresets(presets_);
}

void GarageModel::deletePreset(const QString& id) {
    const std::string wanted = id.toStdString();
    const auto preset = std::ranges::find_if(presets_, [&wanted](const GaragePreset& p) { return p.id == wanted; });
    if (preset == presets_.end())
        return;
    const QString name = qs(preset->name);
    std::vector<GaragePreset> before = presets_;
    std::vector<GaragePreset> next = presets_;
    std::erase_if(next, [&wanted](const GaragePreset& p) { return p.id == wanted; });
    keepPresets(std::move(next));
    setNote({{"key", "deleted"}, {"name", name}}, [this, before] { keepPresets(before); });
}

void GarageModel::setNote(QVariantMap note, std::function<void()> undo) {
    undo_ = std::move(undo);
    note["undo"] = static_cast<bool>(undo_);
    note["seq"] = ++noteSeq_;
    note_ = std::move(note);
    // One that can be undone stays until the next or until it is dismissed: the Undo mustn't go by a timer
    if (undo_)
        noteTimer_.stop();
    else
        noteTimer_.start(kNoteMs);
    emit noteChanged();
}

void GarageModel::undo() {
    const std::function<void()> undo = std::exchange(undo_, {});
    dismissNote();
    if (undo)
        undo();
}

void GarageModel::dismissNote() {
    undo_ = {};
    noteTimer_.stop();
    if (note_.isEmpty())
        return;
    note_.clear();
    emit noteChanged();
}

SharedSetup GarageModel::currentShared(const QString& name) const {
    return buildSharedSetup(model_, name.trimmed().toStdU16String(), state_.chassis, state_.tyres,
                            compoundName().toStdString(), aeroPackageName().toStdString(), state_.tuner);
}

SharedSetup GarageModel::ofLap() const {
    // Without the fuel: with another's lap one doesn't want to be left with little
    ChassisSetup chassis = state_.chassis;
    chassis[ChassisField::FuelDeltaKg] = 0.0;
    return buildSharedSetup(model_, u"", chassis, state_.tyres, compoundName().toStdString(),
                            aeroPackageName().toStdString(), state_.tuner);
}

void GarageModel::copyCode(const QString& presetId, const QString& name) {
    if (!available())
        return;
    SharedSetup setup;
    QVariantMap note;
    if (presetId.isEmpty()) {
        setup = currentShared(name);
        note = {{"key", "copiedCurrent"}};
    } else {
        const std::string wanted = presetId.toStdString();
        const auto preset =
            std::ranges::find_if(presets_, [&wanted](const GaragePreset& p) { return p.id == wanted; });
        if (preset == presets_.end())
            return;
        // A word the file didn't have is left out, as the web leaves out what is undefined
        const auto word = [](const std::string& w) { return w.empty() ? std::nullopt : std::optional(w); };
        setup = buildSharedSetup(model_, qs(preset->name).toStdU16String(), preset->chassis, preset->tyres,
                                 word(preset->compound), word(preset->aero), preset->tuner);
        note = {{"key", "copiedPreset"}, {"name", qs(preset->name)}};
    }
    const std::u16string code = encodeSetupShareCode(setup);
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (code.empty() || !clipboard) {
        copied_.clear();
        emit copiedChanged();
        setNote({{"key", "copyFailed"}});
        return;
    }
    clipboard->setText(QString::fromStdU16String(code));
    copied_ = presetId.isEmpty() ? QStringLiteral("current") : presetId;
    emit copiedChanged();
    copiedTimer_.start(2000);
    setNote(note);
}

void GarageModel::exportFile(const QString& name, const QString& fallback) {
    if (!available())
        return;
    const SharedSetup setup = currentShared(name);
    // The name the web's download gets, in the exports folder; a car title with a slash can't name a file
    std::string fileName = setupFileName(setup, fallback.toStdString());
    std::ranges::replace(fileName, '/', '-');
    std::error_code error;
    std::filesystem::create_directories(folders_.exports, error);
    const std::filesystem::path path = folders_.exports / fileName;
    QFile file(QString::fromStdString(path.string()));
    if (folders_.exports.empty() || !file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setNote({{"key", "port.exportFailed"}, {"path", QString::fromStdString(path.string())}});
        return;
    }
    file.write(QByteArray::fromStdString(sharedSetupJson(setup, 2)));
    file.close();
    setNote({{"key", "port.exportedTo"},
             {"file", QString::fromStdString(fileName)},
             {"folder", QString::fromStdString(folders_.exports.string())}});
}

QVariantMap GarageModel::preview(const QString& text) const {
    const std::optional<SharedSetup> shared = decodeSetupShareCode(text.toStdU16String());
    if (!shared)
        return {{"valid", false}};
    const ShareCar* car = shareCar(shared->vehicle);
    const SharedSetupSummary summary = summaryOf(*shared);
    return {{"valid", true},
            {"name", shared->name ? QString::fromStdU16String(*shared->name) : QString()},
            {"car", car ? qs(car->label) : qs(shared->vehicle)},
            {"differentCar", shared->vehicle != model_},
            {"aero", summary.aero ? qs(*summary.aero) : QString()},
            {"compound", summary.compound ? qs(*summary.compound) : QString()},
            {"chassisChanges", static_cast<int>(summary.chassisChanges)},
            {"brakeBias", summary.brakeBias ? qs(*summary.brakeBias) : QString()}};
}

void GarageModel::applyCode(const QString& text, bool save) {
    if (!available())
        return;
    const std::optional<SharedSetup> shared = decodeSetupShareCode(text.toStdU16String());
    if (!shared)
        return;
    const ShareCar* own = shareCar(model_);
    const auto fuel = static_cast<std::size_t>(
        std::ranges::find(kChassisFieldNames, std::string_view("fuelDeltaKg")) - kChassisFieldNames.begin());
    const ResolvedSetup resolved =
        resolveSetupForCar(*shared, model_, car_->garage, own && own->f1, state_.tyres, car_->tyreLimits,
                           state_.tuner, state_.chassis.values[fuel], assistPreset_);
    const ShareCar* from = shareCar(shared->vehicle);
    // Its own name, or what car it came from; then, saved, one not taken: "Name (2)" and on
    const QString rawLabel =
        (shared->name ? QString::fromStdU16String(*shared->name)
                      : QStringLiteral("Imported (%1)").arg(from ? qs(from->label) : qs(shared->vehicle)))
            .left(32);
    QString label = rawLabel;
    if (save) {
        std::set<QString> taken;
        for (const GaragePreset& preset : presets_)
            taken.insert(qs(preset.name).toLower());
        if (taken.contains(label.toLower()))
            for (int n = 2; n < 100; n++) {
                const QString suffix = QStringLiteral(" (%1)").arg(n);
                const QString candidate = rawLabel.left(32 - suffix.size()) + suffix;
                if (!taken.contains(candidate.toLower())) {
                    label = candidate;
                    break;
                }
            }
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const GaragePreset preset{.id = QString::number(now, 36).toStdString(),
                              .name = label.toStdString(),
                              .savedAt = static_cast<double>(now),
                              .chassis = resolved.chassis,
                              .tyres = resolved.tyres,
                              .tuner = resolved.tuner,
                              .compound = shared->compound.value_or(compoundName().toStdString()),
                              .aero = shared->aero.value_or(aeroPackageName().toStdString()),
                              .kept = {}};
    const std::function<void()> before = whatIs();
    loadSetup(preset);
    if (!save)
        return;
    if (presets_.size() >= kGaragePresetsMost) {
        setNote({{"key", "appliedListFull"}, {"name", label}, {"max", static_cast<int>(kGaragePresetsMost)}},
                before);
        return;
    }
    std::vector<GaragePreset> next{preset};
    next.insert(next.end(), presets_.begin(), presets_.end());
    presets_ = std::move(next);
    emit presetsChanged();
    if (hooks_.keepPresets && !hooks_.keepPresets(presets_))
        setNote({{"key", "appliedSaveBlocked"}, {"name", label}}, before);
}

QVariantList GarageModel::importFiles() const {
    struct Found {
        std::filesystem::path path;
        std::filesystem::file_time_type when;
        QString folder;
    };
    std::vector<Found> found;
    for (const std::filesystem::path& folder : folders_.imports) {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            std::error_code fileError;
            if (entry.path().extension() == ".json" && entry.is_regular_file(fileError))
                found.push_back({entry.path(), entry.last_write_time(fileError),
                                 QString::fromStdString(folder.filename().string())});
        }
    }
    std::ranges::sort(found, std::greater<>{}, &Found::when);
    QVariantList out;
    for (std::size_t i = 0; i < found.size() && i < 40; i++)
        out.append(QVariantMap{{"path", QString::fromStdString(found[i].path.string())},
                               {"name", QString::fromStdString(found[i].path.filename().string())},
                               {"folder", found[i].folder}});
    return out;
}

QString GarageModel::readFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setNote({{"key", "fileUnreadable"}});
        return {};
    }
    if (file.size() > static_cast<qint64>(kSetupFileMost)) {
        setNote({{"key", "fileTooLarge"}});
        return {};
    }
    // As a browser reads a file's text: UTF-8, its BOM gone
    const QByteArray bytes = file.readAll();
    const std::optional<SharedSetup> parsed =
        decodeSetupShareCode(fromUtf8(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size()))));
    if (!parsed) {
        setNote({{"key", "fileInvalid"}});
        return {};
    }
    return QString::fromStdU16String(encodeSetupShareCode(*parsed));
}

} // namespace lcd
