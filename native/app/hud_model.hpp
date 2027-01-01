#pragma once

#include "app/hud_games.hpp"
#include "app/hud_others.hpp"
#include "app/hud_tables.hpp"
#include "hud/blade.hpp"
#include "hud/cars_about.hpp"
#include "hud/flap_words.hpp"
#include "hud/frame_rate.hpp"
#include "hud/hud_map.hpp"
#include "hud/hud_notices.hpp"
#include "hud/input_trace.hpp"
#include "hud/lap_card.hpp"
#include "hud/layout_parts.hpp"
#include "hud/race_control.hpp"
#include "hud/suspension_card.hpp"
#include "hud/tyre_advice.hpp"
#include "sim/car_damage.hpp"
#include "sim/force_meter.hpp"
#include "sim/lap_delta.hpp"
#include "sim/lap_recorder.hpp"
#include "sim/setup_data.hpp"

#include <QColor>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace lcd {

struct DriveState;
struct RaceDrivers;
struct RaceState;
class Track;

/// The HUD as Hud.qml draws it: the web version's default layout (`hud/blade`), read from the car each frame, and
/// the delta to the best lap kept here (`LapDeltaTracker`, out-laps left out as the web's HUD leaves them).
/// Colours are the web's palette (`globals.css`). Top left, the circuit's map (`hud/hud_map`), whole or zoomed round
/// the car as the `hud.mapMode` setting says, under the order window's header (the session and the lap).
class HudModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(QString speed READ speed NOTIFY changed)
    Q_PROPERTY(QString speedUnit READ speedUnit NOTIFY changed)
    Q_PROPERTY(QString gear READ gear NOTIFY changed)
    Q_PROPERTY(bool shift READ shift NOTIFY changed)
    /// The rev lights from the end in: each lit one's colour, or transparent
    Q_PROPERTY(QVariantList leds READ leds NOTIFY changed)
    Q_PROPERTY(QString delta READ delta NOTIFY changed)
    Q_PROPERTY(QColor deltaColor READ deltaColor NOTIFY changed)
    Q_PROPERTY(double deltaBar READ deltaBar NOTIFY changed)
    /// To the best lap (s), 0 without one
    Q_PROPERTY(double deltaSeconds READ deltaSeconds NOTIFY changed)
    Q_PROPERTY(bool deltaGaining READ deltaGaining NOTIFY changed)
    Q_PROPERTY(QString rpm READ rpm NOTIFY changed)
    Q_PROPERTY(double engineRpm READ engineRpm NOTIFY changed)
    /// Where the rev lights are all lit
    Q_PROPERTY(double fullRevs READ fullRevs NOTIFY changed)
    Q_PROPERTY(double rpmBar READ rpmBar NOTIFY changed)
    Q_PROPERTY(QColor rpmColor READ rpmColor NOTIFY changed)
    /// A hybrid's battery, in the revs' place: charge, bar, colour, word, wordColour; empty for other cars
    Q_PROPERTY(QVariantMap energy READ energy NOTIFY changed)
    /// What else the layouts say of it (empty without a battery): {charge (percent), kw (below 0 it charges),
    /// state (hud::EnergyState: "deploy"), boosts (the driver's button), of2026, overtake ("", "on", "auto",
    /// "available", "locked", "lowGrip"), lowGrip, mode ("Attack", empty without one), code ("PSH"), most,
    /// regen (kW, what the driver has set for the motor, on a car with such dials)}
    Q_PROPERTY(QVariantMap power READ power NOTIFY powerChanged)
    /// The moving wing (hud::FlapReadout): {label, open, armed, queued, onStraights}; empty on a car without
    /// one
    Q_PROPERTY(QVariantMap flaps READ flaps NOTIFY powerChanged)
    /// A single-seater: drawn so from above
    Q_PROPERTY(bool openCar READ openCar NOTIFY powerChanged)
    /// What is said of it at the top centre: {badge, text, tone, variant, icon}, or empty
    Q_PROPERTY(QVariantMap flapNotice READ flapNotice NOTIFY powerChanged)
    Q_PROPERTY(QString lapClock READ lapClock NOTIFY changed)
    Q_PROPERTY(bool lapInvalid READ lapInvalid NOTIFY changed)
    /// The clock's tag, upper case, and its colour
    Q_PROPERTY(QString tag READ tag NOTIFY changed)
    Q_PROPERTY(QColor tagColor READ tagColor NOTIFY changed)
    Q_PROPERTY(QString last READ last NOTIFY changed)
    Q_PROPERTY(bool lastInvalid READ lastInvalid NOTIFY changed)
    Q_PROPERTY(bool lastMark READ lastMark NOTIFY changed)
    Q_PROPERTY(QString best READ best NOTIFY changed)
    Q_PROPERTY(QColor bestColor READ bestColor NOTIFY changed)
    Q_PROPERTY(QString optimal READ optimal NOTIFY changed)
    Q_PROPERTY(QColor optimalColor READ optimalColor NOTIFY changed)
    Q_PROPERTY(QString predicted READ predicted NOTIFY changed)
    Q_PROPERTY(QColor predictedColor READ predictedColor NOTIFY changed)
    /// 1 up (gaining), -1 down, 0 none
    Q_PROPERTY(int predictedTrend READ predictedTrend NOTIFY changed)

    /// The lap's three: {time, lit, tag, done (it has a colour), colour, fill (0 to 1)}
    Q_PROPERTY(QVariantList sectors READ sectors NOTIFY changed)
    /// The four, the front left first: {temp, heat (colour), outside, flat}
    Q_PROPERTY(QVariantList tyres READ tyres NOTIFY cellsChanged)
    /// {compound (its slot's name), word, life, lifeColour}
    Q_PROPERTY(QVariantMap tyreSet READ tyreSet NOTIFY cellsChanged)
    /// {kg, short, laps, known, margin, marginShort}
    Q_PROPERTY(QVariantMap fuel READ fuel NOTIFY cellsChanged)
    /// TC, ABS, bias and the engine's map: {name, value, off, working}
    Q_PROPERTY(QVariantList electronics READ electronics NOTIFY cellsChanged)

    /// The pedals, what the aids let through of them, and the front wheels: {clutch, throttle, throttleOut,
    /// tc, brake, brakeOut, abs, steer, angle ("12.3°")}. The trace of them is `trace`
    Q_PROPERTY(QVariantMap pedals READ pedals NOTIFY inputsChanged)
    /// The steering wheel's force, while one has it: {force, clips, peak, amount, peakText, suggested (0 for
    /// none), suggestion}; else empty
    Q_PROPERTY(QVariantMap force READ force NOTIFY forceChanged)
    /// Frames a second, "--" at first
    Q_PROPERTY(QString frameRate READ frameRate NOTIFY frameRateChanged)
    /// The cars before and behind the player's in the race: {code, colour, ahead, gap, change, trend}
    /// (`hud::SplitLine`)
    Q_PROPERTY(QVariantList splits READ splits NOTIFY splitsChanged)
    /// How far a car is beside the player's on each side: {left, right}, 0 for none, 1 in part, 2 fully
    Q_PROPERTY(QVariantMap beside READ beside NOTIFY radarChanged)
    /// Of a radar that only looks beside the car (`hud::besideRange`)
    Q_PROPERTY(double closeRadarOpacity READ closeRadarOpacity NOTIFY radarChanged)
    /// Of the radar (0 to 1), 0 with nobody close
    Q_PROPERTY(double radarOpacity READ radarOpacity NOTIFY radarChanged)
    /// Over the other cars, the nearest first: {label, place ("P3" or empty), podium (1 to 3, else 0),
    /// fastest, opacity, x, y (its bottom's middle, px)}
    Q_PROPERTY(QVariantList names READ names NOTIFY namesChanged)

    /// The race's tables, the run's laps, the fuel and the tyres in full
    Q_PROPERTY(QObject* tables READ tables CONSTANT)

    /// What the GT-Like, F1-Like and ACC-Like layouts show beside them
    Q_PROPERTY(QObject* games READ games CONSTANT)
    /// And what those after other projects' HUDs do (HudOthers)
    Q_PROPERTY(QObject* others READ others CONSTANT)

    // What only some layouts show, worked out while one of them does (`setLayout`)
    /// Rev lights from the left, transparent while dark
    Q_PROPERTY(QVariantList revStrip READ revStrip NOTIFY changed)
    /// "11 480", and its share of a dial that has the shift point at 90 %
    Q_PROPERTY(QString revs READ revs NOTIFY changed)
    Q_PROPERTY(double revDial READ revDial NOTIFY changed)
    /// The session's line (`hud::SessionStrip`): {clock, flag, colour, chequered, lap, lastLap}
    Q_PROPERTY(QVariantMap sessionLine READ sessionLine NOTIFY partsChanged)
    /// The cars near on the road: {position, code, colour, player, gap, laps, change, trend}, the farthest
    /// ahead first
    Q_PROPERTY(QVariantList road READ road NOTIFY partsChanged)
    /// The tyres with their brakes: {temp, fill, light, flat, pressure, brake, brakeTemp}, the front left
    /// first
    Q_PROPERTY(QVariantList tyreBlocks READ tyreBlocks NOTIFY partsChanged)
    /// "bar" or "psi"
    Q_PROPERTY(QString pressureUnit READ pressureUnit NOTIFY partsChanged)

    /// The lap just driven (`hud::LapCard`), until it is put away: {number (another with each lap), title,
    /// time, line, card (each {words, tone, icon, trend}), sectors ({time, words, colour, slower}), figures
    /// ({value, words}), theoretical, corners ({number, name, speed, change, colour, bar (its colour),
    /// height}), picked}; or empty
    Q_PROPERTY(QVariantMap lap READ lap NOTIFY lapChanged)
    /// It is opened: all of it, not only the line
    Q_PROPERTY(bool lapOpen READ lapOpen WRITE setLapOpen NOTIFY lapOpenChanged)
    /// How the suspension works (`hud::SuspensionCard`), while the player wants to see it: {wheels ({slip,
    /// gap, gapColour, grip, gripColour, fill}), height, balance, locking, traction, abs, wall}; or empty
    Q_PROPERTY(QVariantMap suspension READ suspension NOTIFY suspensionChanged)
    /// Why the car doesn't follow the player's hands: {title, detail, how}, or empty
    Q_PROPERTY(QVariantMap inputOff READ inputOff NOTIFY noticesChanged)
    /// The tyres that the road asks for: {compound, words}, or empty
    Q_PROPERTY(QVariantMap tyreCall READ tyreCall NOTIFY noticesChanged)

    /// The warnings at the top centre (`hud/hud_notices`): "wrong way" is up
    Q_PROPERTY(bool wrongWay READ wrongWay NOTIFY noticesChanged)
    /// "low", "critical" or none
    Q_PROPERTY(QString lowFuel READ lowFuel NOTIFY noticesChanged)
    /// How much was left when it was called ("1.4 laps left")
    Q_PROPERTY(QString fuelLeft READ fuelLeft NOTIFY noticesChanged)

    /// How a stop goes (`hud/pit_sheets`): {tone, ring, badge, done, line, side, key, fault, work (-1 for none),
    /// compound}, or empty
    Q_PROPERTY(QVariantMap pit READ pit NOTIFY pitChanged)
    /// Qualifying's clock: {lastLap, line, best, hasBest}, empty without one
    Q_PROPERTY(QVariantMap qualifying READ qualifying NOTIFY qualifyingChanged)
    /// Why the car can't go on, and the way out: {title, detail, tow, alarm, towed, stalled, hold}, or empty
    Q_PROPERTY(QVariantMap recovery READ recovery NOTIFY recoveryChanged)
    /// What is broken on the car, empty while it is as new: each zone and corner from 0 to 1, and in words
    Q_PROPERTY(QVariantMap damage READ damage NOTIFY damageChanged)
    /// What has just broken, for a few seconds; else empty
    Q_PROPERTY(QVariantMap damageAlert READ damageAlert NOTIFY damageAlertChanged)

    /// What the track limits say (`hud/race_control`): {kind ("giveBack", "call", "offTrack"), tone, icon,
    /// flag, urgent, badge, text, detail, points, pips, filled, left, progress}, or empty
    Q_PROPERTY(QVariantMap limits READ limits NOTIFY limitsChanged)
    /// And in the order window's foot: {penalty, count, any, squares, filled}
    Q_PROPERTY(QVariantMap limitsFoot READ limitsFoot NOTIFY limitsChanged)

    /// The order window's header outside a race (`RaceModel` has a race's): the session ("Practice") and the
    /// lap ("Lap 2", "Out lap"; a point-to-point course's "Run 2"), both shown upper case
    Q_PROPERTY(QString session READ session NOTIFY changed)
    Q_PROPERTY(QString lapWord READ lapWord NOTIFY changed)
    /// For finding a place on the circuit while testing: metres along the lap (as the probes count them), the
    /// offset from the centreline and the place in the world
    Q_PROPERTY(QString odometer READ odometer NOTIFY odometerChanged)

    /// The circuit as SVG path data, in map units (`HudMap`)
    Q_PROPERTY(QString mapPath READ mapPath NOTIFY mapChanged)
    /// And its pit lane, or empty
    Q_PROPERTY(QString mapPits READ mapPits NOTIFY mapChanged)
    /// Which way the car heads on it (degrees, 0 to the right)
    Q_PROPERTY(double mapHeading READ mapHeading NOTIFY mapMoved)
    /// Each sector of it; and how wide and high the whole is (map units)
    Q_PROPERTY(QVariantList mapSectors READ mapSectors NOTIFY mapChanged)
    Q_PROPERTY(QPointF mapSize READ mapSize NOTIFY mapChanged)
    /// Zoomed round the car, heading up
    Q_PROPERTY(bool mapLocal READ mapLocal NOTIFY mapChanged)
    /// The warnings as one slim line each, without the detail
    Q_PROPERTY(bool noticesCompact READ noticesCompact NOTIFY noticesCompactChanged)
    /// What of the map is shown (map units), and its size on the screen (px)
    Q_PROPERTY(QRectF mapViewBox READ mapViewBox NOTIFY mapMoved)
    Q_PROPERTY(double mapWidth READ mapWidth NOTIFY mapMoved)
    Q_PROPERTY(double mapHeight READ mapHeight NOTIFY mapMoved)
    /// Map units a pixel: stroke widths are so many pixels times this
    Q_PROPERTY(double mapUnit READ mapUnit NOTIFY mapMoved)
    /// Zoomed: the road turned about the car (degrees, to 2 places as the web's)
    Q_PROPERTY(double mapRotation READ mapRotation NOTIFY mapMoved)
    Q_PROPERTY(QPointF mapCar READ mapCar NOTIFY mapMoved)
    /// Zoomed: the shown circle's radius (map units)
    Q_PROPERTY(double mapRadius READ mapRadius NOTIFY mapMoved)
    /// The start line: x1, y1, x2, y2 (map units)
    Q_PROPERTY(QVariantList mapStart READ mapStart NOTIFY mapMoved)
    /// A race's other cars on it, the last one first: {x, y (map units), shown, position, colour, dark (its
    /// number), out, size (px)}; and the player's place, 0 for none, with the size of its number
    Q_PROPERTY(QVariantList mapCars READ mapCars NOTIFY mapMoved)
    Q_PROPERTY(int mapPlace READ mapPlace NOTIFY mapMoved)
    Q_PROPERTY(double mapPlaceSize READ mapPlaceSize NOTIFY mapMoved)

public:
    /// @param track the circuit: its length for the delta's traces, and its map
    /// @param revRange the car's rev lights: first and all lit (`CarData::revLights`)
    HudModel(const Track& track, std::array<double, 2> revRange, QObject* parent = nullptr);

    /// A frame of the driven car: the delta's trace goes on, and the readings change when anything shown does
    /// @param runId changes with each restart, as the web's: the lap under way starts over, the best one
    /// stays
    /// @param nowMs any steady clock, which goes on while the car is paused
    /// @param drivers of its race, if it is in one
    void update(const DriveState& car, std::uint64_t runId, double nowMs, const RaceDrivers& drivers);
    /// The speed's unit, from the next frame
    void setUnit(hud::SpeedUnit unit);
    void setTemperatureUnit(hud::TemperatureUnit unit) { temperature_ = unit; }
    /// The dials as the car has them, for its electronics
    void setTuner(const GarageTuner& tuner) { tuner_ = tuner; }
    /// What the steering wheel's force does, from the next frame; none where no wheel pushes back
    void setForce(const std::optional<ForceReading>& force) { reading_ = force; }
    /// A picture was drawn, for the frame rate
    void countFrame(double nowMs);
    /// The cars about the player's in this frame, once its camera is known. None with nobody about
    struct About {
        struct Car {
            /// In the field's order
            std::size_t car = 0;
            Vector3 place;
            Quaternion turn;
            /// It is in the picture
            bool drawn = false;
        };
        std::vector<Car> cars;
        Vector3 place;
        Quaternion turn;
        hud::CarNames::View view;
        /// What of it the player wants to see
        bool radar = true;
        bool names = true;
    };
    void setAbout(const About& about, const RaceState* race, const RaceDrivers& drivers);
    void forgetFrames();
    const hud::InputTrace& trace() const { return trace_; }
    const hud::Radar& radar() const { return radar_; }
    /// Of another car on the radar
    QColor radarColour(std::size_t car) const;
    /// Of the trace: the driven time, so nothing passes while the car waits (ms)
    double traceNow() const { return traceNow_; }
    /// What the pit limiter's key is called, or empty
    void setLimiterKey(const std::string& name) {
        limiterKey_ = name;
        games_.setLimiterKey(name);
    }
    /// No car driven: the HUD goes
    void hide();
    /// Another car: its laps aren't comparable with the last one's
    /// @param owner whose laps they are from now on
    void forgetBest(LapRecorder::Owner owner = {});
    /// What the car is driven with, for the lap's recording, before each `update`
    /// @param device "keyboard", "controller", "wheel" or ""
    /// @param clock ms since 1970
    void setDriving(LapConditions conditions, std::string_view device, double clock);
    /// Laps are compared with this one from now on, and with none but the session's next best without
    void setBest(const LapRecording* lap);
    /// A lap of a practice just completed, once
    /// A lap's number as the HUD says it, counted since the run began
    int lapNumber(int lap) const { return std::max(1, lap - lapBase_); }
    std::optional<LapRecorder::Lap> takeLap() { return std::exchange(lapDone_, std::nullopt); }
    /// Where the best lap was when, for the time between two places on the circuit
    const LapDeltaTracker& bestLap() const { return tracker_; }
    /// To the best lap in the last update, + slower
    std::optional<double> deltaS() const { return deltaS_; }
    /// Another car or circuit: their rev lights, lap and map, and nothing kept of the last
    void setContent(const Track& track, std::array<double, 2> revRange);
    /// The map zoomed round the car (the `hud.mapMode` setting's "local"), from the next frame
    void setMapLocal(bool local);
    /// The `hud.preset` setting: what it shows is worked out
    void setLayout(const std::string& layout);
    void setPressureUnit(hud::PressureUnit unit) { pressure_ = unit; }
    /// The `hud.lapSummary` setting
    void setLapsTold(bool told);
    /// The `hud.engineeringTelemetry` setting
    void setSuspensionShown(bool shown) { suspensionShown_ = shown; }
    /// A car with only one kind of tyre is never called in for others
    void setOneTyre(bool one) { oneTyre_ = one; }
    /// What takes the car back from the autopilot: a key's name, or none for a pedal
    void setTakeOverKey(const QString& key) { takeOverKey_ = key; }
    /// The free camera is up, and the control that leaves it: its `control`'s name, or a gamepad's `button`
    /// by its number, or empty when none does
    void setFreeCamera(std::optional<QVariantMap> leftBy) { freeCamera_ = std::move(leftBy); }
    /// The `hud.raceMessages` setting
    void setMessages(hud::RaceMessages shows) { messages_ = shows; }
    /// The `hud.noticeSize` setting's "compact"
    void setNoticesCompact(bool compact);

    /// The palette's colour for a meaning
    static QColor colour(hud::Tone tone);

    bool shown() const { return shown_; }
    QString speed() const { return text(r_.speed); }
    QString speedUnit() const { return text(r_.speedUnit); }
    QString gear() const { return text(r_.gear); }
    bool shift() const { return r_.shift; }
    QVariantList leds() const;
    QString delta() const { return text(r_.delta); }
    QColor deltaColor() const { return colour(r_.deltaTone); }
    double deltaSeconds() const { return deltaS_.value_or(0.0); }
    double deltaBar() const { return r_.deltaBar; }
    bool deltaGaining() const { return r_.deltaGaining; }
    QString rpm() const { return text(r_.rpm); }
    double engineRpm() const { return rpm_; }
    double fullRevs() const { return revRange_[1]; }
    double rpmBar() const { return r_.rpmBar; }
    QColor rpmColor() const { return colour(r_.rpmTone); }
    QVariantMap energy() const;
    QVariantMap power() const { return power_; }
    QVariantMap flaps() const { return flaps_; }
    bool openCar() const { return openCar_; }
    QVariantMap flapNotice() const { return flapNotice_; }
    QString lapClock() const { return text(r_.lapClock); }
    bool lapInvalid() const { return r_.lapInvalid; }
    QString tag() const;
    QColor tagColor() const;
    QString last() const { return text(r_.last); }
    bool lastInvalid() const { return r_.lastInvalid; }
    bool lastMark() const { return r_.lastMark; }
    QString best() const { return text(r_.best); }
    QColor bestColor() const { return colour(r_.bestTone); }
    QString optimal() const { return text(r_.optimal); }
    QColor optimalColor() const { return colour(r_.optimalKnown ? hud::Tone::Chalk : hud::Tone::Slate); }
    QString predicted() const { return text(r_.predicted); }
    QColor predictedColor() const { return colour(r_.predictedTone); }
    int predictedTrend() const { return r_.predictedTrend; }
    QVariantList sectors() const;
    QVariantList tyres() const;
    QVariantMap tyreSet() const;
    QVariantMap fuel() const;
    QVariantList electronics() const;
    QVariantMap pedals() const;
    QVariantMap force() const { return force_; }
    QString frameRate() const;
    QVariantList splits() const { return splits_; }
    QObject* tables() { return &tables_; }
    HudTables& tableModel() { return tables_; }
    QObject* games() { return &games_; }
    HudGames& gameModel() { return games_; }
    QObject* others() { return &others_; }
    HudOthers& otherModel() { return others_; }
    QVariantMap beside() const;
    double closeRadarOpacity() const;
    double radarOpacity() const { return radar_.opacity; }
    QVariantList names() const { return names_; }
    QVariantList revStrip() const { return revLights(12); }
    /// So many rev lights: a binding also has to read `rpm`
    Q_INVOKABLE QVariantList revLights(int lights) const;
    QString revs() const;
    double revDial() const;
    QVariantMap sessionLine() const { return sessionLine_; }
    QVariantList road() const { return road_; }
    QVariantList tyreBlocks() const { return tyreBlocks_; }
    QString pressureUnit() const;
    QVariantMap lap() const { return lap_; }
    bool lapOpen() const { return lapOpen_; }
    void setLapOpen(bool open);
    /// Tells of a lap: for the tests, a made-up one
    void tellOf(LapSummary lap);
    Q_INVOKABLE void closeLap();
    QVariantMap suspension() const { return suspension_; }
    QVariantMap inputOff() const { return inputOff_; }
    QVariantMap tyreCall() const { return tyreCall_; }
    bool wrongWay() const { return wrongWay_; }
    QString lowFuel() const;
    QString fuelLeft() const;
    QVariantMap pit() const { return pit_; }
    QVariantMap qualifying() const { return qualifying_; }
    QVariantMap recovery() const { return recovery_; }
    QVariantMap damage() const { return damage_; }
    QVariantMap damageAlert() const { return damageAlert_; }
    QString session() const {
        return qualifying_.isEmpty() ? QStringLiteral("Practice") : QStringLiteral("Qualifying");
    }
    QString lapWord() const { return lapWord_; }
    QString odometer() const { return odometer_; }
    QString mapPath() const { return mapPath_; }
    QString mapPits() const { return mapPits_; }
    QVariantList mapSectors() const;
    QPointF mapSize() const { return {map_.w, map_.h}; }
    bool mapLocal() const { return view_.local; }
    bool noticesCompact() const { return noticesCompact_; }
    QVariantMap limits() const;
    QVariantMap limitsFoot() const;
    QRectF mapViewBox() const { return {view_.viewBox[0], view_.viewBox[1], view_.viewBox[2], view_.viewBox[3]}; }
    double mapWidth() const { return view_.width; }
    double mapHeight() const { return view_.height; }
    double mapUnit() const { return view_.unitsPerPx; }
    double mapRotation() const;
    double mapHeading() const;
    QPointF mapCar() const { return {view_.car[0], view_.car[1]}; }
    double mapRadius() const { return view_.radius; }
    QVariantList mapStart() const;
    QVariantList mapCars() const { return mapCars_; }
    int mapPlace() const { return mapPlace_; }
    double mapPlaceSize() const { return hud::dotNumberSize(mapPlace_, true); }

signals:
    void changed();
    /// The tyres, the fuel or the electronics
    void cellsChanged();
    void inputsChanged();
    void forceChanged();
    void frameRateChanged();
    void splitsChanged();
    void radarChanged();
    void namesChanged();
    void partsChanged();
    void lapChanged();
    void lapOpenChanged();
    void suspensionChanged();
    void noticesChanged();
    void powerChanged();
    void noticesCompactChanged();
    void limitsChanged();
    void pitChanged();
    void qualifyingChanged();
    void recoveryChanged();
    void damageChanged();
    void damageAlertChanged();
    /// Another circuit or mode
    void mapChanged();
    /// The car moved on the map
    void mapMoved();
    void odometerChanged();

private:
    static QString text(const std::string& s) { return QString::fromStdString(s); }
    void updatePit(const DriveState& car);
    void updatePower(const DriveState& car, hud::EnergyState state, double nowMs);
    void updateLimits(const DriveState& car, const RaceDrivers& drivers);
    void updateDamage(const DriveState& car, std::uint64_t runId, double nowMs);
    void updateInputs(const DriveState& car, std::uint64_t runId);
    void updateForce(double nowMs);
    void updateParts(const DriveState& car, std::uint64_t runId, double nowMs, const RaceDrivers& drivers);
    void updateLap(const DriveState& car, std::uint64_t runId);
    void tellLap();
    void updateSuspension(const DriveState& car);
    QVariantMap inputOffOf(const DriveState& car) const;
    QVariantMap tyreCallOf(const DriveState& car, double nowMs);
    void updateSplits(const RaceState* race, const RaceDrivers& drivers);
    /// @returns whether any moved
    bool updateMapCars(const RaceState* race, const RaceDrivers& drivers);
    void updateNotices(const DriveState& car, std::uint64_t runId, double nowMs);

    std::array<double, 2> revRange_;
    hud::SpeedUnit unit_ = hud::SpeedUnit::Kmh;
    hud::TemperatureUnit temperature_ = hud::TemperatureUnit::Celsius;
    GarageTuner tuner_{};
    hud::InputTrace trace_;
    hud::InputSample inputs_;
    double steeringLock_ = 0.0;
    double clutch_ = 0.0;
    HudTables tables_;
    HudGames games_;
    HudOthers others_;
    // The aids work on the pedals
    bool tractionWorks_ = false;
    bool absWorks_ = false;
    double traceNow_ = 0.0;
    double sampledAt_ = 0.0;
    std::uint64_t traceRun_ = 0;
    std::optional<ForceReading> reading_;
    double forceShownAt_ = 0.0;
    QVariantMap force_;
    hud::FrameRate frameRate_;
    QVariantList splits_;
    hud::Radar radar_;
    std::vector<QColor> radarColours_;
    hud::CarNames carNames_;
    QVariantList names_;
    /// A layout that shows more than Blade does
    bool parts_ = false;
    hud::PressureUnit pressure_ = hud::PressureUnit::Bar;
    double rpm_ = 0.0;
    /// Driven in this run (s), without the pauses
    double driven_ = 0.0;
    std::optional<std::uint64_t> drivenRun_;
    std::optional<double> drivenAt_;
    QVariantMap sessionLine_;
    QVariantList road_;
    QVariantList tyreBlocks_;
    LapRecorder recorder_;
    std::optional<LapRecorder::Lap> lapDone_;
    std::optional<LapConditions> lapConditions_;
    std::string_view lapDevice_;
    double lapClock_ = 0.0;
    /// What race control said last
    std::shared_ptr<const LimitsCall> heard_;
    bool lapsTold_ = true;
    std::optional<LapSummary> told_;
    /// Of the lap told of, as the HUD counts them
    int toldNumber_ = 0;
    /// Of the laps told of since the start
    int tellings_ = 0;
    QVariantMap lap_;
    bool lapOpen_ = false;
    bool suspensionShown_ = false;
    std::optional<hud::SuspensionCard> suspensionCard_;
    QVariantMap suspension_;
    QString takeOverKey_;
    std::optional<QVariantMap> freeCamera_;
    QVariantMap inputOff_;
    bool oneTyre_ = false;
    hud::TyreAdvice tyreAdvice_;
    QVariantMap tyreCall_;
    CompoundSlot compound_ = CompoundSlot::Soft;
    LapDeltaTracker tracker_;
    std::optional<double> deltaS_;
    hud::BladeReadings r_;
    hud::WrongWayWatch wrongWayWatch_;
    hud::FuelUse fuelUse_;
    hud::HeldEnergy energy_;
    std::optional<std::uint64_t> energyRun_;
    QVariantMap power_;
    QVariantMap flaps_;
    QVariantMap flapNotice_;
    bool openCar_ = false;
    hud::FlapNotices flapNotices_;
    hud::LowFuelWatch lowFuelWatch_;
    bool wrongWay_ = false;
    std::optional<hud::LowFuelWatch::Notice> lowFuel_;
    std::string limiterKey_;
    QVariantMap pit_;
    QVariantMap qualifying_;
    QVariantMap recovery_;
    QVariantMap damage_;
    std::optional<DamageReading> shownDamage_;
    DamageAlerts damageAlerts_;
    QVariantMap damageAlert_;
    double alertEnds_ = 0.0;
    std::uint64_t alertRun_ = 0;
    QString lapWord_;
    QString odometer_;
    // The session's first lap, so a run starts at lap 1 (the web's `useSessionLapBase`)
    std::optional<std::uint64_t> lapRun_;
    int lapBase_ = 0;
    bool pointToPoint_ = false;
    double trackLength_ = 0.0;
    /// To know the sector that the car is in
    const Track* track_ = nullptr;
    hud::HudMap map_;
    QString mapPath_;
    QString mapPits_;
    bool mapLocal_ = false;
    bool noticesCompact_ = false;
    hud::RaceMessages messages_ = hud::RaceMessages::All;
    std::optional<hud::LimitsNotice> limits_;
    hud::LimitsFoot limitsFoot_;
    double progress_ = 0.0;
    hud::BladeMapView view_;
    QVariantList mapCars_;
    int mapPlace_ = 0;
    bool shown_ = false;
};

} // namespace lcd
