#include "app/garage_model.hpp"

#include "core/js_text.hpp"

#include <QDateTime>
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

GarageModel::GarageModel(Hooks hooks, QObject* parent) : QObject(parent), hooks_(std::move(hooks)) {
    noteTimer_.setSingleShot(true);
    connect(&noteTimer_, &QTimer::timeout, this, &GarageModel::dismissNote);
}

void GarageModel::setWorld(World world) {
    const bool newCar = world.car != car_ || (world.car && world.car->model != model_);
    car_ = world.car;
    model_ = car_ ? car_->model : std::string();
    ownTyres_ = world.ownTyres;
    state_ = world.setup;
    presets_ = std::move(world.presets);
    pressureUnit_ = world.pressureUnit;
    sheet_ = car_ ? sheetFor(car_->garage.sheet, ownTyres_) : std::vector<SetupGroup>{};
    pages_.clear();
    for (const SetupGroup& group : sheet_) {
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

void GarageModel::setTuner(const GarageTuner& tuner) {
    if (tuner == state_.tuner)
        return;
    state_.tuner = tuner;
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
    for (const SetupGroup& group : sheet_)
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

void GarageModel::restore(const SetupState& before) {
    put(before, true, true, true);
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
    const SetupState before = state_;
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
    setNote({{"key", "pageReset"}, {"page", qs(group->label)}}, [this, before] { restore(before); });
}

void GarageModel::resetAll() {
    const SetupState before = state_;
    put({.chassis = ChassisSetup{}, .tyres = ownTyres_, .tuner = state_.tuner}, true, true, false);
    setNote({{"key", "allReset"}}, [this, before] { restore(before); });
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
                        .compound = "medium",
                        .aero = "balanced",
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
    const SetupState before = state_;
    // Every value back through the sheet's own ranges, as the sliders would give them
    put(withPreset(sheet_, state_, preset->chassis, preset->tyres, preset->tuner), true, true, true);
    setNote({{"key", "loaded"}, {"name", qs(preset->name)}}, [this, before] { restore(before); });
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

} // namespace lcd
