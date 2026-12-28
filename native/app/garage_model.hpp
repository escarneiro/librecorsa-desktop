#pragma once

#include "content/garage_file.hpp"
#include "content/setup_share.hpp"
#include "hud/tyre_card.hpp"
#include "sim/car_data.hpp"
#include "sim/setup_sheet.hpp"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <filesystem>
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
    /// The compounds the car can choose from, softest first, by id ("soft"…; none for a car on one tyre), and the one on it
    Q_PROPERTY(QVariantList compounds READ compounds NOTIFY carChanged)
    Q_PROPERTY(QString compound READ compoundName NOTIFY valuesChanged)
    /// The car's wing packages differ; the one on it ("low_downforce", "balanced" or "high_downforce"), and what it does
    /// to the car, as the texts under menu.garage's `aeroPackageRange` (balanced: what the others would) or
    /// `aeroPackageVsBalanced` take it: {speed, low, high} or {speed, downforce, drag}
    Q_PROPERTY(bool choosesAero READ choosesAero NOTIFY carChanged)
    /// The packages to choose from: the balanced one, and those that aren't the same wings
    Q_PROPERTY(QStringList aeroPackages READ aeroPackages NOTIFY carChanged)
    Q_PROPERTY(QString aeroPackage READ aeroPackageName NOTIFY valuesChanged)
    Q_PROPERTY(QVariantMap aeroEffect READ aeroEffect NOTIFY valuesChanged)
    /// The last thing done, for the note under the saved setups: {key (a menu.garage text), name, page, max, undo,
    /// seq}; empty for none
    Q_PROPERTY(QVariantMap note READ note NOTIFY noteChanged)
    /// What a share code was just copied for, for 2 s: "current", a saved setup's id, or ""
    Q_PROPERTY(QString copied READ copied NOTIFY copiedChanged)
    /// The live car's tyres and brakes for the card of a page with the `liveTyres` extra (`hud::tyreCardReadings`):
    /// {window, compound, corners: [{edge, bands, treadFill, innerLeft, flatSpot (-1 for none), brakeFill,
    /// brakeColour, coreTick, life, lifeTone, temperature, temperatureColour, pressure, pressureDelta, deltaTone,
    /// brake, padGrip, conditions: [grain, blister, flat, dirt]}]}, colours as colours and tones by name; empty
    /// without a live car. Worked out only while `watching`
    Q_PROPERTY(QVariantMap liveTyres READ liveTyres NOTIFY liveTyresChanged)
    /// The card is on the screen
    Q_PROPERTY(bool watching MEMBER watching_ NOTIFY watchingChanged)

public:
    /// Where the changes go
    struct Hooks {
        std::function<void(const ChassisSetup&)> chassis;
        std::function<void(const TyreSetup&)> tyres;
        std::function<void(CompoundSlot)> compound;
        std::function<void(AeroPackage)> aeroPackage;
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
        CompoundSlot compound = CompoundSlot::Soft;
        AeroPackage aeroPackage = AeroPackage::Balanced;
        std::vector<GaragePreset> presets;
        /// "bar" or "psi"
        std::string pressureUnit = "bar";
        /// "c" or "f"
        std::string temperatureUnit = "c";
        /// "kmh" or "mph"
        std::string speedUnit = "kmh";
        /// The player's, by its id
        std::string assistPreset;
    };

    /// Where an exported setup goes, and where Load .json looks
    struct Folders {
        std::filesystem::path exports;
        std::vector<std::filesystem::path> imports;
    };

    explicit GarageModel(Hooks hooks, Folders folders = {}, QObject* parent = nullptr);
    /// The car's setup as a lap keeps it
    SharedSetup ofLap() const;

    /// Again on another car or another of its setups from outside: the note goes with another car
    void setWorld(World world);
    /// What the car comes with on its compound; `on`: it is on them
    void setOwnTyres(const TyreSetup& own, bool on);
    /// The pits' crew fitted another compound
    void setFitted(CompoundSlot compound, const TyreSetup& own, bool on);
    /// What the car's dials show now
    void setTuner(const GarageTuner& tuner);
    void setPressureUnit(const std::string& unit);
    /// Which aids the pages offer
    void setAssistPreset(const std::string& preset);
    void setTemperatureUnit(const std::string& unit);
    void setSpeedUnit(const std::string& unit);
    /// The live car each frame, none without one
    void setLive(const std::optional<DriveState>& car);
    void setFolders(Folders folders) { folders_ = std::move(folders); }

    bool available() const { return car_ != nullptr && !sheet_.empty(); }
    QVariantList pages() const { return pages_; }
    QVariantMap values() const;
    QVariantMap changedCounts() const;
    QVariantList presets() const;
    bool listFull() const { return presets_.size() >= kGaragePresetsMost; }
    QString onlyTyre() const;
    QVariantList compounds() const;
    QString compoundName() const;
    bool choosesAero() const;
    QStringList aeroPackages() const;
    QString aeroPackageName() const;
    QVariantMap aeroEffect() const;
    QVariantMap note() const { return note_; }
    QString copied() const { return copied_; }
    QVariantMap liveTyres() const { return liveTyres_; }

    /// What the row shows for a value (the slider's text while it moves)
    Q_INVOKABLE QString textOf(const QString& rowId, double value) const;
    Q_INVOKABLE void setValue(const QString& rowId, double value);
    /// By its id; one the car hasn't is passed over
    Q_INVOKABLE void setCompound(const QString& id);
    Q_INVOKABLE void setAeroPackage(const QString& id);
    Q_INVOKABLE void resetRow(const QString& rowId);
    /// The page's rows back at the car's own (the dials stay)
    Q_INVOKABLE void resetPage(const QString& pageId);
    /// The setup and the wings' package back at the car's own (the dials and the compound stay)
    Q_INVOKABLE void resetAll();
    /// Saved under the name, or the first free "Setup N"; one of the same name is overwritten
    Q_INVOKABLE void savePreset(const QString& name);
    Q_INVOKABLE void loadPreset(const QString& id);
    Q_INVOKABLE void deletePreset(const QString& id);
    /// Undoes what the note tells of
    Q_INVOKABLE void undo();
    Q_INVOKABLE void dismissNote();

    /// The share code of the setup as it stands, under the name typed, or of a saved setup, to the clipboard
    Q_INVOKABLE void copyCode(const QString& presetId, const QString& name);
    /// The setup as it stands, as a .json file in the exports folder; `fallback` names it when `name` is empty
    Q_INVOKABLE void exportFile(const QString& name, const QString& fallback);
    /// What a pasted code or JSON holds: {valid, name, car, differentCar, aero, compound, chassisChanges, brakeBias};
    /// `valid` false for text that is neither
    Q_INVOKABLE QVariantMap preview(const QString& text) const;
    /// The setup a code or JSON holds on the car; saved too when `save`
    Q_INVOKABLE void applyCode(const QString& text, bool save);
    /// The .json files Load .json offers, newest first: [{path, name, folder}]
    Q_INVOKABLE QVariantList importFiles() const;
    /// A file's setup as a code for the import field, or "" with a note of what was wrong
    Q_INVOKABLE QString readFile(const QString& path);

signals:
    void carChanged();
    void valuesChanged();
    void presetsChanged();
    void noteChanged();
    void copiedChanged();
    void liveTyresChanged();
    void watchingChanged();

private:
    Hooks hooks_;
    const CarData* car_ = nullptr;
    /// The model it drives as, which a shared setup names
    std::string model_;
    std::string garageKey_;
    std::vector<SetupGroup> sheet_;
    /// What the pages show of it on the assist preset
    std::vector<SetupGroup> shown_;
    TyreSetup ownTyres_;
    SetupState state_;
    CompoundSlot compound_ = CompoundSlot::Soft;
    AeroPackage aeroPackage_ = AeroPackage::Balanced;
    std::vector<GaragePreset> presets_;
    std::string pressureUnit_ = "bar";
    std::string temperatureUnit_ = "c";
    std::string speedUnit_ = "kmh";
    std::string assistPreset_;
    bool watching_ = false;
    QVariantMap liveTyres_;
    QVariantList pages_;
    QVariantMap note_;
    int noteSeq_ = 0;
    std::function<void()> undo_;
    QTimer noteTimer_;
    Folders folders_;
    QString copied_;
    QTimer copiedTimer_;

    void buildPages();
    /// The package is other wings than the balanced one
    bool offers(AeroPackage package) const;
    const SetupRow* rowOf(const QString& id) const;
    QString shown(const SetupRow& row, double value) const;
    /// Sends the state's chassis, tyres or dials to the car
    void put(const SetupState& next, bool chassis, bool tyres, bool dials);
    /// The whole setup as it stands, put back by the function (for an undo)
    std::function<void()> whatIs();
    void setNote(QVariantMap note, std::function<void()> undo = {});
    void keepPresets(std::vector<GaragePreset> presets);
    SharedSetup currentShared(const QString& name) const;
    /// A saved setup put on the car as Load does
    void loadSetup(const GaragePreset& preset);
};

} // namespace lcd
