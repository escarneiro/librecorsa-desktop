#pragma once

#include "career/show_context.hpp"
#include "hud/hud_format.hpp"
#include "hud/mfd_sheets.hpp"
#include "sim/car_data.hpp"
#include "sim/pre_race_show.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace lcd {

class Track;

/// The show before a career's round for QML: which scene is on, and what its cards say (the web's
/// `PreRaceShow.tsx`)
class ShowModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool playing READ playing NOTIFY sceneChanged)
    /// "title", "circuit", "aerial", "tyres", "gridIntro", "gridPair", "field", "car" or "ready"; "" without
    /// a show
    Q_PROPERTY(QString scene READ scene NOTIFY sceneChanged)
    /// The one before it, "" for the first
    Q_PROPERTY(QString before READ before NOTIFY sceneChanged)
    /// Another for each scene of each show: what is drawn for one starts anew with it
    Q_PROPERTY(int number READ number NOTIFY sceneChanged)
    /// The scene's, in ms; 0 for the last
    Q_PROPERTY(int length READ length NOTIFY sceneChanged)
    /// What the scene shows, by its name:
    /// title: {heading, ribbon, subtitle}; circuit: {name, place, round, specs: [text]};
    /// aerial: {name, place, items, standings: [{place, first, last, colour, player, points}]};
    /// tyres: {dry: [{compound, name, fitted}], wet}; gridIntro: {items};
    /// gridPair: {cards: [{place, first, last, number, code, colour, player, lap}]};
    /// field: {drivers: [{first, last, number, code, colour, player}]};
    /// car: {name, round, title, sub, specs, target}; ready: {name, items, button}.
    /// `items` are a ribbon's: [{text, tone, dot}]
    Q_PROPERTY(QVariantMap card READ card NOTIFY sceneChanged)
    /// Of the way to the last scene, 0 to 1
    Q_PROPERTY(double share READ share NOTIFY timeChanged)
    /// Since it began (s)
    Q_PROPERTY(double time READ time NOTIFY timeChanged)

public:
    using QObject::QObject;

    /// The circuit, which has to last as long
    struct Place {
        const Track* track = nullptr;
        QString name;
        QString layout;
        QString city;
        QString country;
    };
    void setCircuit(Place place);
    /// A test day's car
    struct Car {
        QString title;
        /// "road", "gt3"...
        QString classId;
        int year = 0;
        /// With the driver, without fuel (kg)
        double mass = 0.0;
        /// Of the weight, on the front wheels
        double front = 0.0;
        bool allWheels = false;
        bool frontWheels = false;
        double limiter = 0.0;
        /// The lap to aim at (ms)
        std::optional<double> aim{};
    };
    /// What there is to show, none for nothing: told again when something of it changes
    void arm(std::optional<career::ShowContext> of, std::optional<Car> car = std::nullopt);
    const std::optional<career::ShowContext>& context() const { return context_; }

    /// What its cards say of the drive
    struct Drive {
        double air = 0.0;
        double road = 0.0;
        double rain = 0.0;
        /// %
        double humidity = 0.0;
        /// On the road (mm)
        double water = 0.0;
        /// m/s, in the world
        Vector3 wind;
        CompoundSlot compound = CompoundSlot::Soft;
        /// Without a choice: one set for everything
        bool oneTyre = false;
        hud::SpeedUnit speedUnit = hud::SpeedUnit::Kmh;
        hud::TemperatureUnit temperatureUnit = hud::TemperatureUnit::Celsius;
    };
    void update(const PreRaceShow::Frame& frame, const Drive& drive);

    bool playing() const { return show_.playing(); }
    bool wantsGrid() const { return show_.wantsGrid(); }
    bool gridShowNext() const { return show_.gridShowNext(); }
    std::optional<ShowView> view(double aspect, const PreRaceShow::Cars& cars) {
        return show_.view(aspect, cars);
    }
    /// Where it is in its piece of music (s), and where a press took it, told once
    double musicTime() const {
        return show_.clock() ? show_.clock()->timeline().musicFrom + show_.clock()->time() : 0.0;
    }
    double musicFrom() const { return show_.clock() ? show_.clock()->timeline().musicFrom : 0.0; }
    std::optional<double> takeJump() { return show_.takeJump(); }
    /// It ended since last asked
    bool takeEnd() { return show_.takeEnd(); }

    // As PreRaceShow's
    Q_INVOKABLE void next();
    Q_INVOKABLE void skip();
    Q_INVOKABLE void start();
    /// A key or a button
    void press(double now);

    QString scene() const { return scene_; }
    QString before() const { return before_; }
    int number() const { return number_; }
    int length() const { return length_; }
    QVariantMap card() const { return card_; }
    double share() const;
    double time() const { return show_.clock() ? show_.clock()->time() : 0.0; }
    /// "Series · Round n of m", "" with nothing to show
    QString roundLine() const;
    const Track* track() const { return place_.track; }

signals:
    void sceneChanged();
    void timeChanged();

private:
    /// Tells of another scene, if there is one
    void follow();
    QVariantMap cardOf(const ShowMoment& moment) const;
    /// The race's terms: its laps, its stops, how the grid is set; a test day's aim
    QStringList terms() const;
    QString placeLine() const;
    QVariantMap circuitCard() const;
    QVariantMap aerialCard() const;
    QVariantMap tyresCard() const;
    QVariantMap gridCard(int pair) const;
    QVariantMap carCard() const;
    QVariantMap readyCard() const;

    PreRaceShow show_;
    Place place_;
    std::optional<career::ShowContext> context_;
    std::optional<Car> car_;
    Drive drive_;
    int shown_ = -1;
    int count_ = 0;
    QString scene_;
    QString before_;
    int number_ = 0;
    int length_ = 0;
    QVariantMap card_;
};

} // namespace lcd
