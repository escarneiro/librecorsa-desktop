#pragma once

#include "content/garage_file.hpp"
#include "sim/car_data.hpp"
#include "sim/setup_sheet.hpp"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// The Garage for QML (the web's EngineersGarage): the car's setup sheet page by page, each row's value and what it
/// shows, the setups saved by name, and a note of the last thing done, most of them undoable. What the player changes
/// goes to the car and is kept through `Hooks`.
class GarageModel : public QObject {
    Q_OBJECT
    /// The car has a setup sheet
    Q_PROPERTY(bool available READ available NOTIFY carChanged)
    /// [{id, label, shortLabel, extras: [name], rows: [{id, label, dial, toggle, tuner, min, max, step, base, invert,
    /// more, less}]}]; `dial` is the row's name on the dashboard's dials, as menu.garage names them ("" for none)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY carChanged)
    /// Each row's by its id: {value, text, baseText, changed}
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)
    /// Changed rows by page id
    Q_PROPERTY(QVariantMap changedCounts READ changedCounts NOTIFY valuesChanged)
    /// The setups saved for the car, newest first: [{id, name}]
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
    Q_PROPERTY(bool listFull READ listFull NOTIFY presetsChanged)
    /// The tyre a car on one compound has ("" when it has a choice)
    Q_PROPERTY(QString onlyTyre READ onlyTyre NOTIFY carChanged)
    /// The last thing done, for the note under the saved setups: {key (a menu.garage text), name, page, max, undo,
    /// seq}; empty for none
    Q_PROPERTY(QVariantMap note READ note NOTIFY noteChanged)

public:
    /// Where the changes go
    struct Hooks {
        std::function<void(const ChassisSetup&)> chassis;
        std::function<void(const TyreSetup&)> tyres;
        /// The dials set (the others missing); `setTuner` then tells what the car shows
        std::function<void(const GarageTuner&)> dials;
        /// Keeps the list: false when it couldn't be
        std::function<bool(const std::vector<GaragePreset>&)> keepPresets;
    };

    /// The car and its setup as they stand
    struct World {
        /// None: a car without physics (no Garage)
        const CarData* car = nullptr;
        /// What the car came with
        TyreSetup ownTyres;
        SetupState setup;
        std::vector<GaragePreset> presets;
        /// "bar" or "psi"
        std::string pressureUnit = "bar";
    };

    explicit GarageModel(Hooks hooks, QObject* parent = nullptr);

    /// Again on another car or another of its setups from outside: the note goes with another car
    void setWorld(World world);
    /// What the car's dials show now
    void setTuner(const GarageTuner& tuner);
    void setPressureUnit(const std::string& unit);

    bool available() const { return car_ != nullptr && !sheet_.empty(); }
    QVariantList pages() const { return pages_; }
    QVariantMap values() const;
    QVariantMap changedCounts() const;
    QVariantList presets() const;
    bool listFull() const { return presets_.size() >= kGaragePresetsMost; }
    QString onlyTyre() const;
    QVariantMap note() const { return note_; }

    /// What the row shows for a value (the slider's text while it moves)
    Q_INVOKABLE QString textOf(const QString& rowId, double value) const;
    Q_INVOKABLE void setValue(const QString& rowId, double value);
    Q_INVOKABLE void resetRow(const QString& rowId);
    /// The page's rows back at the car's own (the dials stay)
    Q_INVOKABLE void resetPage(const QString& pageId);
    /// The setup back at the car's own (the dials stay)
    Q_INVOKABLE void resetAll();
    /// Saved under the name, or the first free "Setup N"; one of the same name is overwritten
    Q_INVOKABLE void savePreset(const QString& name);
    Q_INVOKABLE void loadPreset(const QString& id);
    Q_INVOKABLE void deletePreset(const QString& id);
    /// Undoes what the note tells of
    Q_INVOKABLE void undo();
    Q_INVOKABLE void dismissNote();

signals:
    void carChanged();
    void valuesChanged();
    void presetsChanged();
    void noteChanged();

private:
    Hooks hooks_;
    const CarData* car_ = nullptr;
    std::string model_;
    std::vector<SetupGroup> sheet_;
    TyreSetup ownTyres_;
    SetupState state_;
    std::vector<GaragePreset> presets_;
    std::string pressureUnit_ = "bar";
    QVariantList pages_;
    QVariantMap note_;
    int noteSeq_ = 0;
    std::function<void()> undo_;
    QTimer noteTimer_;

    const SetupRow* rowOf(const QString& id) const;
    QString shown(const SetupRow& row, double value) const;
    /// Sends the state's chassis, tyres or dials to the car
    void put(const SetupState& next, bool chassis, bool tyres, bool dials);
    void restore(const SetupState& before);
    void setNote(QVariantMap note, std::function<void()> undo = {});
    void keepPresets(std::vector<GaragePreset> presets);
};

} // namespace lcd
