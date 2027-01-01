#pragma once

#include "app/browser_model.hpp"
#include "app/career_drive.hpp"
#include "app/career_model.hpp"
#include "app/clip_model.hpp"
#include "app/content_downloads.hpp"
#include "app/control_bindings.hpp"
#include "app/garage_model.hpp"
#include "app/ghost_car.hpp"
#include "app/heard_field.hpp"
#include "app/hud_editor_model.hpp"
#include "app/hud_model.hpp"
#include "app/line_guide.hpp"
#include "app/mfd_model.hpp"
#include "app/mods_model.hpp"
#include "app/online_session.hpp"
#include "app/other_cars.hpp"
#include "app/race_model.hpp"
#include "app/race_show.hpp"
#include "app/replay_model.hpp"
#include "app/rerun.hpp"
#include "app/room_model.hpp"
#include "app/show_model.hpp"
#include "app/soundtrack.hpp"
#include "app/telemetry_model.hpp"
#include "app/telemetry_sender.hpp"
#include "app/watch_model.hpp"
#include "audio/car_sound_player.hpp"
#include "content/cabin.hpp"
#include "content/car_dash.hpp"
#include "content/car_dents.hpp"
#include "content/car_extras.hpp"
#include "content/car_mirrors.hpp"
#include "content/car_rig.hpp"
#include "content/car_wheels.hpp"
#include "content/car_wipers.hpp"
#include "content/driver_record.hpp"
#include "content/game_content.hpp"
#include "content/garage_file.hpp"
#include "content/headlamps.hpp"
#include "content/lap_file.hpp"
#include "content/player_settings.hpp"
#include "content/recorded_drive.hpp"
#include "content/stand_in_driver.hpp"
#include "content/tyre_seating.hpp"
#include "content/windscreen.hpp"
#include "core/chance.hpp"
#include "hud/hud_mirror.hpp"
#include "hud/shift_beep.hpp"
#include "input/controls.hpp"
#include "input/driving.hpp"
#include "input/extra_switches.hpp"
#include "input/force_feedback.hpp"
#include "input/headlight_switch.hpp"
#include "input/keys_down.hpp"
#include "input/mfd.hpp"
#include "render/flag_panels_look.hpp"
#include "render/graphics_plan.hpp"
#include "render/renderer.hpp"
#include "render/start_lamps_look.hpp"
#include "sim/car_grime.hpp"
#include "sim/car_particles.hpp"
#include "sim/day_clock.hpp"
#include "sim/drive_thread.hpp"
#include "sim/driver_seat.hpp"
#include "sim/driving_camera.hpp"
#include "sim/driving_view.hpp"
#include "sim/free_camera.hpp"
#include "sim/post_flags.hpp"
#include "sim/title_camera.hpp"
#include "sim/track.hpp"
#include "sim/track_ground.hpp"
#include "sim/tyre_spray.hpp"
#include "sim/weather.hpp"
#include "sim/windscreen_water.hpp"
#include "sim/wipers.hpp"

#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QTimer>
#include <QVariantMap>

#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>

class QEvent;
class QKeyEvent;

namespace lcd {

/// The car on its place at the start, driven by the player, the autopilot or along a recorded lap, and the
/// camera around it, on it or flying along the lap, as the interface (Main.qml), the mouse, the keyboard and a
/// gamepad control it
class SceneControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool spinning READ spinning WRITE setSpinning NOTIFY spinningChanged)
    Q_PROPERTY(bool flying READ flying WRITE setFlying NOTIFY flyingChanged)
    Q_PROPERTY(bool driving READ driving WRITE setDriving NOTIFY drivingChanged)
    Q_PROPERTY(bool hasRecording READ hasRecording NOTIFY contentChanged)
    Q_PROPERTY(bool canAutopilot READ canAutopilot NOTIFY contentChanged)
    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
    Q_PROPERTY(bool autopilot READ autopilot WRITE setAutopilot NOTIFY autopilotChanged)
    Q_PROPERTY(QString instruments READ instruments NOTIFY instrumentsChanged)
    Q_PROPERTY(QString seat READ seatName WRITE setSeatName NOTIFY seatChanged)
    /// The driving views this car has, as `seat` names them
    Q_PROPERTY(QStringList views READ views NOTIFY viewsChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(bool forPictures READ forPictures NOTIFY forPicturesChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool forceFeedback READ forceFeedback WRITE setForceFeedback NOTIFY forceFeedbackChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    /// The HUD while a car is driven live (HudModel)
    Q_PROPERTY(QObject* hud READ hud CONSTANT)
    /// The in-car menu (MfdModel)
    Q_PROPERTY(QObject* mfd READ mfd CONSTANT)
    /// Where the HUD's groups are, and their editor (HudEditorModel)
    Q_PROPERTY(QObject* hudEditor READ hudEditor CONSTANT)
    Q_PROPERTY(bool hudShown READ hudShown NOTIFY hudShownChanged)
    /// The HUD's odometer, for testing: O shows and hides it
    Q_PROPERTY(bool odometerShown READ odometerShown WRITE setOdometerShown NOTIFY odometerShownChanged)
    /// The processors' and graphics card's use, for testing: U shows and hides it. The text is UsageMonitor's.
    Q_PROPERTY(bool usageShown READ usageShown WRITE setUsageShown NOTIFY usageShownChanged)
    Q_PROPERTY(QString usage READ usage NOTIFY usageChanged)
    /// Where the HUD's mirror is; empty while it isn't there
    Q_PROPERTY(QRectF mirrorPlace READ mirrorPlace NOTIFY mirrorPlaceChanged)
    /// "kmh" or "mph"
    Q_PROPERTY(QString speedUnit READ speedUnit WRITE setSpeedUnit NOTIFY speedUnitChanged)
    /// The pause menu's highlighted item (`kMenu`)
    Q_PROPERTY(bool seatPanel READ seatPanel NOTIFY seatPanelChanged)
    Q_PROPERTY(bool replaying READ replaying NOTIFY replayingChanged)
    Q_PROPERTY(bool canFlashback READ canFlashback NOTIFY replayingChanged)
    /// Its bar (ReplayModel)
    Q_PROPERTY(QObject* replay READ replayModel CONSTANT)
    /// A stretch of it as a video (ClipModel)
    Q_PROPERTY(QObject* clip READ clipModel CONSTANT)
    /// A list over the replay's bar has the keys
    Q_PROPERTY(bool replayPicks MEMBER replayPicks_ NOTIFY replayingChanged)
    /// The row under the cursor, of the panel's six
    Q_PROPERTY(int seatRow READ seatRow WRITE setSeatRow NOTIFY seatPanelChanged)
    /// How the view is moved, by the rows' names (up, forwards, right in metres, tilt and wider in degrees),
    /// and `fieldOfView` as it is seen (degrees)
    Q_PROPERTY(QVariantMap seatShift READ seatShift NOTIFY seatPanelChanged)
    /// Some car's seat isn't as the car has it
    Q_PROPERTY(bool seatsMoved READ seatsMoved NOTIFY settingsChanged)
    /// The strength and minimum force of the chosen car's own, {gain, minForce}, empty where it drives with
    /// the wheel's; and how many cars have theirs
    Q_PROPERTY(QVariantMap carForce READ carForce NOTIFY carForceChanged)
    Q_PROPERTY(int carForces READ carForces NOTIFY carForceChanged)
    /// The car's own, from the cockpit (degrees)
    Q_PROPERTY(double carFieldOfView READ carFieldOfView NOTIFY contentChanged)
    /// A race's result is shown: its buttons take keys and pad first, the rest stay the drive's
    Q_PROPERTY(bool resultsOpen READ resultsOpen WRITE setResultsOpen NOTIFY resultsOpenChanged)
    /// Its items, as they are called now; the race's settings only in one
    Q_PROPERTY(QStringList menuItems READ menuItems NOTIFY menuItemsChanged)
    /// The race's settings aren't those that it was started with
    Q_PROPERTY(bool canRestart READ canRestart NOTIFY menuItemsChanged)
    Q_PROPERTY(bool raceChanges READ raceChanges NOTIFY menuItemsChanged)
    /// Driven for a career: CareerDrive::panel with {driven: true, restarts, left: mulligans, for a round};
    /// empty otherwise
    Q_PROPERTY(QVariantMap careerRound READ careerRound NOTIFY menuItemsChanged)
    /// CareerDrive::calibration
    Q_PROPERTY(QVariantMap calibration READ calibration NOTIFY calibrationChanged)
    Q_PROPERTY(int menuChoice READ menuChoice WRITE setMenuChoice NOTIFY menuChoiceChanged)
    /// The title screen is up: the standing car turns slowly behind it
    Q_PROPERTY(bool title READ title NOTIFY titleChanged)
    /// Whether the car has physics to be driven with
    Q_PROPERTY(bool canDrive READ canDrive NOTIFY contentChanged)
    /// The player's settings by their place in the file ("wheel.ffbGain"), and "camera" ("" for the car's own); a
    /// wheel's fields as the plugged-in base drives with them
    Q_PROPERTY(QVariantMap settingValues READ settingValues NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap settingDefaults READ settingDefaults NOTIFY settingsChanged)
    /// When a drive starts here, as `timesOfDay()` names it, and the circuit's own time if it has one ("" if
    /// not)
    Q_PROPERTY(QString timeOfDay READ timeOfDay NOTIFY conditionsChanged)
    Q_PROPERTY(QString circuitTime READ circuitTime NOTIFY conditionsChanged)
    /// The weather that drives start in, one of `kWeatherNames`
    Q_PROPERTY(QString weather READ weather NOTIFY conditionsChanged)
    /// The hour now, and whole °C: of the driven car's surroundings, or of a drive's start
    /// What the drive starts with is to bring, as moments through it: { sky, rain (%), air (°C) }
    Q_PROPERTY(QVariantList forecast READ forecast NOTIFY conditionsChanged)
    /// That is the player's own, from the settings file, not `weather`'s
    Q_PROPERTY(bool ownForecast READ ownForecast NOTIFY conditionsChanged)
    Q_PROPERTY(double hour READ hour NOTIFY conditionsChanged)
    Q_PROPERTY(double airTemperature READ airTemperature NOTIFY conditionsChanged)
    Q_PROPERTY(double roadTemperature READ roadTemperature NOTIFY conditionsChanged)
    /// How the racing line is, in a word: dry, damp, wet or flooded; and whether it rains
    Q_PROPERTY(QString roadSurface READ roadSurface NOTIFY conditionsChanged)
    Q_PROPERTY(bool raining READ raining NOTIFY conditionsChanged)
    Q_PROPERTY(bool rainingHard READ rainingHard NOTIFY conditionsChanged)
    Q_PROPERTY(bool timePasses READ timePasses NOTIFY conditionsChanged)
    /// On, or flashed
    Q_PROPERTY(bool headlights READ headlights NOTIFY headlightsChanged)
    /// By the flash's key or button
    Q_PROPERTY(bool headlightsFlash READ headlightsFlash NOTIFY headlightsChanged)
    /// How temperatures are shown
    Q_PROPERTY(bool fahrenheit READ fahrenheit NOTIFY settingsChanged)
    /// What the title screen says of the circuit and the car (title_content.hpp)
    Q_PROPERTY(QVariantMap content READ content NOTIFY contentChanged)
    /// The ids of the car and circuit driven ("" for one given by its file alone)
    Q_PROPERTY(QString carId READ carId NOTIFY contentChanged)
    Q_PROPERTY(QString trackId READ trackId NOTIFY contentChanged)
    /// The car and circuit browsers (BrowserModel)
    Q_PROPERTY(QObject* carBrowser READ carBrowser CONSTANT)
    Q_PROPERTY(QObject* circuitBrowser READ circuitBrowser CONSTANT)
    /// Another car or circuit is being loaded: the one shown stays until it is ready
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    /// Drive was chosen while something loads: it starts once that is shown
    Q_PROPERTY(bool driveWaits READ driveWaits NOTIFY loadingChanged)
    /// A race was started while something loads, such as its cars: it starts once they are there
    Q_PROPERTY(bool raceWaits READ raceWaits NOTIFY loadingChanged)
    /// The driven car is in a race
    Q_PROPERTY(bool racing READ racing NOTIFY liveChanged)
    /// The race as its screens show it (RaceModel), and its grid as the settings have it (`RaceModel::grid`)
    Q_PROPERTY(QObject* race READ race CONSTANT)
    /// RaceShow
    Q_PROPERTY(QObject* raceShow READ raceShow CONSTANT)
    /// ShowModel: before a career's round
    Q_PROPERTY(QObject* preRaceShow READ preRaceShow CONSTANT)
    Q_PROPERTY(QVariantList raceGrid READ raceGrid NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList recentRaces READ recentRaces NOTIFY recordChanged)
    Q_PROPERTY(QVariantList driverTotals READ driverTotals NOTIFY recordChanged)
    Q_PROPERTY(QObject* telemetry READ telemetry CONSTANT)
    Q_PROPERTY(QObject* mods READ modsPanel CONSTANT)
    Q_PROPERTY(QObject* room READ roomObject CONSTANT)
    /// The player sees a room's cars, without one of their own on the road
    Q_PROPERTY(bool watching READ watching NOTIFY watchingChanged)
    Q_PROPERTY(QObject* watch READ watchObject CONSTANT)
    Q_PROPERTY(QObject* music READ musicObject CONSTANT)
    Q_PROPERTY(QObject* careers READ careersObject CONSTANT)
    Q_PROPERTY(QVariantMap personalBest READ personalBest NOTIFY bestLapsChanged)
    /// What the ghost drives (`raceGhost`)
    Q_PROPERTY(QString ghostChoice READ ghostChoice NOTIFY ghostChanged)
    /// Why the last car or circuit chosen couldn't be loaded, or empty
    Q_PROPERTY(QString loadProblem READ loadProblem NOTIFY loadingChanged)
    /// The Garage (GarageModel): the car's setup
    Q_PROPERTY(QObject* garage READ garage CONSTANT)
    /// What each key and button does (ControlBindings)
    Q_PROPERTY(QObject* bindings READ bindingsObject CONSTANT)
    /// A screen (Settings, Garage) is open over the scene: its keys and pad are its own
    Q_PROPERTY(bool settingsOpen READ settingsOpen WRITE setSettingsOpen NOTIFY settingsOpenChanged)

public:
    using Seat = DrivingView;
    /// The pause menu's items, in order (the web's for a drive alone, as far as they are ported)
    enum class MenuItem {
        Resume,
        GridStart,
        Garage,
        Conditions,
        Multiplayer,
        Settings,
        MainMenu,
        RaceSettings,
        EndQualifying,
        Telemetry,
        Replay,
        LeaveRace,
    };

    /// @param track, car have to last as long as this
    /// @param recording a drive to play (RecordedDrive), read when it is first asked for
    /// @param data the car's physics. Without them it can't be driven.
    SceneControls(const Track& track, const CarRig& car, std::filesystem::path recording,
                  std::optional<CarData> data);
    ~SceneControls() override;

    /// What is driven now
    struct Content {
        const Track* track;
        /// What the car drives on, if the circuit's model has a ground; else that of its samples
        Ground* ground;
        /// Its barriers, met on that ground
        const Walls* walls;
        const StartLamps* startLamps;
        const FlagPanels* flagPanels;
        const TracksideStations* stations;
        const CarRig* car;
        const CarDash* dash;
        const CarWheels* wheels;
        /// Of a car whose model has no driver
        const StandInDriver* standIn;
        const CarMirrors* mirrors;
        const CarGlass* glass;
        const CarWipers* wipers;
        const CarExtras* extras;
        const CarDents* dents;
        const Headlamps* headlamps;
        /// "gt3", "road" and so on
        std::string carClass;
        std::optional<CarData> data;
        /// A recorded drive of this car on this circuit, if there is one
        std::filesystem::path recording;
        std::string carId;
        std::string trackId;
        QVariantMap shown;
        /// What the car sounds like while live; none for a silent car
        std::shared_ptr<const CarSoundFiles> sound;
        CarSoundSource soundSource;
        /// The cars about it, and how many
        std::vector<OtherCars::Kind> others = {};
        std::size_t otherCars = 0;
        /// Traffic::Wish::apart
        std::optional<double> othersApart{};
        std::optional<GhostCar::Body> ghost{};
    };
    /// The cars about the player's from now on. They have to last until the next call of this or `setContent`
    void setOthers(std::vector<OtherCars::Kind> kinds, std::size_t cars, std::optional<double> apart = {});
    /// Another car or circuit from now on, on the grid and standing; the last ones may go once this returns. The
    /// choice is kept in the settings, and in the recents.
    void setContent(Content content);
    QVariantMap content() const { return shown_; }
    QString carId() const { return QString::fromStdString(carId_); }
    QString trackId() const { return QString::fromStdString(trackId_); }
    /// The menus' car and circuit lists: the ids `chooseCar` and `chooseCircuit` take
    void setGameContent(std::shared_ptr<const GameContent> content);
    QObject* carBrowser() { return carBrowser_.get(); }
    QObject* circuitBrowser() { return circuitBrowser_.get(); }
    const GameContent* gameContent() const { return game_.get(); }
    /// Asks for this car (`loadAsked`), if it is listed and can be driven
    /// @returns whether it was asked for
    Q_INVOKABLE bool chooseCar(const QString& id);
    /// Asks for this circuit layout (`loadAsked`), if it is listed
    Q_INVOKABLE bool chooseCircuit(const QString& id);
    /// The next listed car that can be driven, and the next circuit layout, after the one shown: the test panel's
    /// until the browsers come
    Q_INVOKABLE void nextCar();
    Q_INVOKABLE void nextCircuit();
    bool loading() const { return loading_; }
    bool driveWaits() const { return driveWaits_; }
    bool raceWaits() const { return raceWaits_; }
    /// Pieces of paint in the pits in the last frame
    std::size_t pitPaint() const { return lineGuide_.pits().size(); }
    /// What the marshals show
    const PostFlags& postFlags() const { return postFlags_; }
    /// Not while the player still qualifies for it
    bool racing() const { return live_ != nullptr && ((race_.has_value() && !qualifying_) || roomRacing()); }
    /// The same in a room's race
    bool roomRacing() const { return online_ != nullptr && online_->desk().drives(); }
    /// Its race can be started anew: in a room only by the host
    bool canRestart() const;
    bool qualifying() const { return live_ != nullptr && qualifying_; }
    QObject* race() { return &raceModel_; }
    QObject* raceShow() { return &show_; }
    ShowModel* preRaceShow() { return &preRace_; }
    QVariantList raceGrid() const { return RaceModel::grid(settings_); }
    QString loadProblem() const { return loadProblem_; }
    /// The window's loading: under way, or over, with why it failed if it did
    void setLoading(bool loading, const QString& problem = {});
    /// The cars that `fieldAsked` asked for are there
    void raceReady();
    /// Nothing is left to load: Drive or a race starts now if it waited, unless the loading failed
    void loaded();

    /// Where the camera is around its subject
    struct View {
        double yaw;
        double pitch;
        double distance;
    };
    const View& view() const { return view_; }
    const Track& track() const { return *track_; }
    QObject* hud() { return &hud_; }
    QObject* mfd() { return mfd_.get(); }
    QObject* hudEditor() { return &hudEditor_; }

    bool spinning() const { return spinning_; }
    void setSpinning(bool spinning);
    /// Along the lap, from the start line
    bool flying() const { return flying_; }
    void setFlying(bool flying);
    /// The recorded lap, again and again
    bool driving() const { return driving_; }
    void setDriving(bool driving);
    bool canAutopilot() const { return data_.has_value(); }
    /// Packages have no recorded lap: the trace recorder makes them
    bool hasRecording() const { return !recordingFile_.empty(); }
    /// The car's own physics from the grid, driven by the player with the keys and a gamepad, or by the
    /// autopilot. While no pictures are drawn it waits.
    bool live() const { return live_ != nullptr; }
    void setLive(bool live);
    /// The computer's cars start anew from where the player is, as every run does by itself. Only while live
    void startOthers();
    /// Loads what a career's round or test day needs, and then begins it
    void askCareer(const std::string& id, CareerDrive::Mode mode);
    void beginCareer();
    /// It couldn't be driven after all
    void dropCareer();
    void leaveCareer();
    /// The race on the screen, if one is driven
    std::shared_ptr<const RaceState> raceNow() const;
    void followCareer();
    std::optional<career::Championship> championship();
    // As a career's round asks for them, or the player's settings
    RaceSetup raceWanted() const;
    double qualifyingWanted() const;
    RaceDrivers raceDrivers() const;
    PlayerSettings daySettings() const;
    /// Qualifying is over: its race has lined up
    void raceBegins(const RaceState& race);
    /// How many of them are on their way
    std::size_t othersMoving() const;
    /// The autopilot drives the live car, which starts it. Without it the player drives, and the player taking
    /// the controls stops it.
    bool autopilot() const { return live_ != nullptr && autopilot_; }
    void setAutopilot(bool drives);
    /// The live car's steering, from -1 left to 1
    std::optional<double> playerSteering() const;
    /// The gamepad and the wheel plugged in, if any: a wheel leaves the gamepad alone, unless the player
    /// chose what drives. A gamepad that doesn't still works the menus.
    void setGamepad(const std::optional<PadReading>& pad) { pad_ = pad; }
    void setWheel(const std::optional<WheelReading>& wheel);
    /// The buttons of wheels and of what is plugged in beside them
    void setDeviceButtons(const DeviceButtons& buttons) { deviceButtons_ = buttons; }
    /// Every key, as it goes down and up, whoever gets it then: what is held as a menu closes drives at once
    void noteKey(const QKeyEvent& event);
    /// The player drives, so the keys go straight to the car, past the interface
    bool takesKeys() const {
        return live() && (!waiting() || preRaceOn()) && !settingsOpen_ && !resultsOpen_;
    }
    /// The wheel pulls as the car does while the player drives the live car with it. Kept in the settings.
    bool forceFeedback() const { return forceFeedback_; }
    void setForceFeedback(bool on);
    /// For this run only, as from the command line
    void turnForceFeedback(bool on);
    /// Something else has the wheel's force for now, such as its test
    void setWheelBusy(bool busy) { wheelBusy_ = busy; }
    /// The live car stands still, and the wheel goes limp; the pause menu is up
    bool paused() const { return live_ != nullptr && livePaused_; }
    void setPaused(bool paused);
    /// In a race: the same one from its lights, everybody on the same place. Else the live car back on the
    /// grid, standing, the autopilot off and the lap times kept (the web's grid start in practice:
    /// `resetRun("restart")` and `resetToStartGrid(false)`), and on its way
    Q_INVOKABLE void restart();
    /// Has the car that can't go on towed, by the prompt's own button
    Q_INVOKABLE void askTow();
    /// Puts the driven car this far before its pit box (m), standing and called in. For trials
    void startInPits(double metres);
    /// Runs the car into a wall that isn't there, to look at damage: it breaks in full, whatever the settings
    /// @param side "front", "rear", "left" or "right"
    /// @param speed straight into it (m/s)
    void hitCar(std::string_view side, double speed);
    /// The podium takes this for the drive's own race, to look at the end of one without driving it; none for
    /// its own
    void pretendRace(std::shared_ptr<const RaceState> race) { pretended_ = std::move(race); }
    /// The same for the force of a steering wheel
    void pretendForce(const std::optional<ForceReading>& force) { pretendedForce_ = force; }
    /// The program closes (`quitAsked`)
    Q_INVOKABLE void quit() { emit quitAsked(); }
    /// It closes and starts again, for what the Mods panel changed
    Q_INVOKABLE void restartProgram() { emit programRestartAsked(); }
    /// The car waits while the player moves the seat in the cockpit or dash view (the web's SeatPanel.tsx):
    /// the camera key or button held opens it
    bool seatPanel() const { return seatPanel_; }
    /// What has been driven in this run is shown again, all the cars of it, while the drive waits
    bool replaying() const { return rerun_ != nullptr; }
    /// @param fromStart otherwise from a little before now
    /// @returns whether there is a replay to show: a second of one at least, and nothing else has the screen
    Q_INVOKABLE bool openReplay(bool fromStart = false, bool plays = false);
    bool canReplay() const;
    /// Whether enough is recorded for one
    Q_INVOKABLE bool hasReplay() const { return live_ && Rerun::canOpen(*live_); }
    /// How much of it is recorded (s)
    double replayLength() const { return live_ ? Rerun::recorded(*live_) : 0.0; }
    /// Back to the car, which drives on, or to the pause menu over it. The view is the driver's again
    Q_INVOKABLE void closeReplay();
    /// Whether the player may drive on from the replay's moment: in practice, and in a race while it is on
    bool canFlashback() const;
    /// Does so, the player at the wheel and with the lap lost
    Q_INVOKABLE void flashback();
    QObject* replayModel() { return &replayModel_; }
    QObject* clipModel() { return &clip_; }
    ClipModel& clip() { return clip_; }
    /// A picture of the clip that is being written was drawn
    void keepClipSound();
    /// Whether it was one of the replay's keys
    bool replayKey(const QKeyEvent& press);
    /// The free camera is flown now, in the drive or its replay: the keys that fly it, the mouse and the
    /// sticks are its own, and the car gets no steering and no pedals
    bool fliesCamera() const;
    /// Whether it was one of its keys
    bool flyKey(const QKeyEvent& press);
    const FreeCamera& freeCamera() const { return freeCamera_; }
    /// To the free camera or the cameras beside the track, or from them back to the view before. Kept
    /// nowhere: the next drive starts in the player's own view
    Q_INVOKABLE void toggleFreeCamera() { toggleCamera(Seat::Free); }
    Q_INVOKABLE void toggleTvCamera() { toggleCamera(Seat::Trackside); }
    /// Of the open one; nullptr without. After a jump in it `cutReplay`
    ReplayPlayer* replay() { return rerun_ ? &rerun_->player : nullptr; }
    /// The cameras and the sound start over, as after a cut
    void cutReplay();
    /// To look at it: it opens after so many seconds of the drive, at its start, or at its end for a speed
    /// below 0
    void replayAfter(double seconds, double speed) { replayAfter_ = {seconds, speed}; }
    Q_INVOKABLE void openSeatPanel();
    Q_INVOKABLE void closeSeatPanel();
    int seatRow() const { return seatRow_; }
    void setSeatRow(int row);
    QVariantMap seatShift() const;
    /// A row a step down (-1) or up (1)
    Q_INVOKABLE void stepSeat(int row, int by);
    /// A row back to the car's own
    Q_INVOKABLE void resetSeatRow(int row);
    Q_INVOKABLE void resetSeat() { moveSeat(std::nullopt); }
    /// Every car's
    Q_INVOKABLE void resetSeats();
    /// The strength that the force's meter suggests becomes the car's own
    Q_INVOKABLE void takeSuggestedForce();
    /// @param key "gain" or "minForce"; nothing for a car without its own
    Q_INVOKABLE void setCarForce(const QString& key, double value);
    /// Back to the wheel's: this car, or all of them
    Q_INVOKABLE void clearCarForce();
    Q_INVOKABLE void clearCarForces();
    QVariantMap carForce() const;
    int carForces() const { return static_cast<int>(settings_.wheel.carForces.size()); }
    bool seatsMoved() const { return !settings_.seats.empty(); }
    double carFieldOfView() const;
    QStringList menuItems() const;
    bool raceChanges() const;
    QVariantMap careerRound() const;
    QVariantMap calibration() const { return calibration_; }
    /// Its grid again, with the settings as they are now
    Q_INVOKABLE void restartRace();
    /// The item at this place of the pause menu
    Q_INVOKABLE void chooseAt(int place);
    int menuChoice() const { return menuChoice_; }
    void setMenuChoice(int choice);
    /// Does what the pause menu's item says
    Q_INVOKABLE void choose(int item);
    bool title() const { return title_; }
    /// Shows or leaves the title screen, as at the start (it is up unless asked otherwise)
    void setTitle(bool shown);
    /// The car as it stands when nobody drives it
    const CarPose& parked() const { return parked_; }
    /// From the title screen to the live car, driven by the player
    Q_INVOKABLE void drive();
    /// From the title screen to the grid, in a race as the settings have it: against cars like the player's
    /// (`fieldAsked`), which are loaded first
    Q_INVOKABLE void startRace();
    /// The live car stops and the title screen comes back
    Q_INVOKABLE void toTitle();
    /// Where the title screen leaves the scene clear for the car
    /// @param frameX that part's middle, from the window's, as a share of its width
    /// @param space that part's share of the window's width
    Q_INVOKABLE void frameTitle(double frameX, double space);
    bool canDrive() const { return data_.has_value(); }
    /// How the scene is shown
    struct Picture {
        /// The window's size in its own units
        double width = 1280.0;
        double height = 720.0;
        /// The screen's pixels for each of them
        double pixelRatio = 1.0;
        GraphicsChoice::Quality quality = GraphicsChoice::Quality::High;
    };
    void setPicture(const Picture& picture);
    /// What the driven car's tyres do besides what they do by themselves, to look at it (`--effects`)
    void forceEffects(const CarParticles::Forced& forced, bool flames) {
        particles_.force(forced);
        flames_ = flames;
        fumes_.force(flames);
    }
    /// The HUD's mirror, in the window's units; empty while it isn't there
    QRectF mirrorPlace() const { return mirrorPlace_; }
    /// Off for this run with H, as in the web
    bool hudShown() const { return hudShown_; }
    bool odometerShown() const { return odometerShown_; }
    void setOdometerShown(bool shown);
    /// Cameras flash in the stands at night
    void setCrowdFlashes(bool flash) { crowdFlashes_ = flash; }
    /// The marshals near the car show it, to be looked at
    void setShownFlag(std::optional<PostFlag> flag) {
        shownFlag_ = flag;
        postFlags_.showAlways(flag);
    }
    /// Which clouds there are from now on, whatever the weather starts; otherwise it is left to chance
    void setCloudSeed(std::uint32_t seed);
    bool usageShown() const { return usageShown_; }
    void setUsageShown(bool shown);
    QString usage() const { return usage_; }
    void setUsage(const QString& usage);
    QString speedUnit() const { return QString::fromStdString(settings_.speedUnit); }
    void setSpeedUnit(const QString& unit);
    /// Reads the player's settings from the file and keeps them there from now on: the view, force feedback, the
    /// speed's unit. Without a call nothing is read or written (pictures, the self-test).
    void useSettings(SettingsFile file);
    /// The engineer's garage setups kept there go on the car at each start. Without a call: the car's own.
    void useGarage(GarageFile file);
    /// Best laps are read from this folder and each practice lap is kept there. Without a call, or without a
    /// folder: none
    void useLaps(std::optional<LapFiles> files);
    /// A practice lap just driven: written to the folder, and compared with from now on if it is the best
    void keepLap(LapRecorder::Lap lap);
    /// Until the last lap is written
    void waitForLap();
    /// The player's races and totals are kept in this folder. Without a call, or without a folder: nowhere
    void useRecord(std::optional<DriverRecord> record);
    CareerModel& careers() { return careers_; }
    QObject* careersObject() { return &careers_; }
    /// Other cars and circuits in the places of the career's own, for trials (`career::Installed::standIn`)
    /// @return what can't be used of it, "" for nothing
    std::string standInCareers(std::string text);
    const std::optional<DriverRecord>& record() const { return record_; }
    /// Those shown by the result: [{date, circuit, place, out, field, gained, moved, best}], the newest first
    QVariantList recentRaces() const;
    /// The totals for Settings: [{label, value, wide}]
    QVariantList driverTotals() const;
    /// The lap telemetry page's, which `openTelemetry` fills with this car's laps on this circuit
    QObject* telemetry() { return &telemetry_; }
    /// The Mods panel's
    ModsModel& mods() { return mods_; }
    QObject* modsPanel() { return &mods_; }
    /// What the content server offers, and what is downloaded from it (C.6)
    ContentDownloads& downloads() { return downloads_; }
    /// Where downloads go: the catalogue kept there is offered in the browsers at once
    void setDownloadsFolder(const std::filesystem::path& folder);
    /// The content server is never asked of itself (the self-test): only `--download` asks it
    void keepOffline() { offline_ = true; }
    /// The Multiplayer page's
    RoomModel& room() { return *room_; }
    QObject* roomObject() { return room_.get(); }
    bool watching() const { return watching_; }
    QObject* watchObject() { return &watch_; }
    /// Who is seen: a driver, none for the camera's own choice, or the next one ahead or behind
    Q_INVOKABLE void watchDriver(const QString& peer);
    Q_INVOKABLE void watchNext(int places);
    /// The pause menu, and the room's page on it
    Q_INVOKABLE void openRoomPage();
    /// The watcher's keys, before the interface's
    bool watchKey(const QKeyEvent& press);
    /// A player without a name of their own gets one, which rooms ask about (the web's `randomDriverProfile`)
    void makeUpName();
    Soundtrack& music() { return music_; }
    QObject* musicObject() { return &music_; }
    /// Each frame, in the menus as well
    void followMusic();
    Q_INVOKABLE void openTelemetry();
    /// The driven car's best lap here: {time, older}, empty without one
    QVariantMap personalBest() const;
    /// Laps as files, in the web version's own form: the last one driven, to where downloads go
    Q_INVOKABLE void saveLap();
    /// Those for this circuit in the usual folders, for a list: { id (its path), label }
    Q_INVOKABLE QVariantList ghostFiles() const;
    /// The ghost drives this file's lap from now on, and is shown (the web's `handleImportGhost`); "" for the
    /// best lap again. What is wrong with the file goes to `problem`
    Q_INVOKABLE bool raceGhost(const QString& file);
    /// As `raceGhost` was asked; "" for the best
    QString ghostChoice() const { return ghostChoice_; }
    void setGhostFolders(GarageModel::Folders folders) { ghostFolders_ = std::move(folders); }
    /// Into a room, with the car and circuit that are shown, or out of it
    /// @throws std::runtime_error when this program was built without that
    void enterRoom(const OnlineSession::Wish& wish) { enterRoom(std::make_unique<OnlineSession>(wish)); }
    void enterRoom(std::unique_ptr<OnlineSession> room);
    void leaveRoom();
    /// Out of the room's race, for a drive alone
    void leaveRoomRace();
    /// For trials: `OnlineSession::raceBetween`, with this start
    void raceInRoom(std::size_t players, int laps, bool rolling, int qualifying, int computers = 0);
    OnlineSession* online() const { return online_.get(); }
    /// What the other players in it drive, by their places; none outside a room
    std::vector<net::SharedRoad::Look> onlineLooks() const;
    /// They are read: how each of them is drawn
    /// @param theirs whether it is that very car
    void setOnlineCars(std::vector<OtherCars::Kind> kinds, const std::vector<OtherCars::Worn>& cars,
                       std::vector<bool> theirs);
    void setGhostBody(const GhostCar::Body& body) { ghost_.setBody(body); }
    const GhostCar& ghostCar() const { return ghost_; }
    /// What a lap would be kept as now; for its class, and the car that it would be kept for
    LapConditions lapConditions() const;
    LapOwnerKey lapOwner() const;
    QObject* garage() { return garage_.get(); }
    QObject* bindingsObject() { return bindings_.get(); }
    ControlBindings& bindings() { return *bindings_; }
    /// The car's data as loaded, before any setup (none while nothing drives)
    const CarData* carData() const { return data_ ? &*data_ : nullptr; }
    /// Telemetry packets sent over UDP so far
    int telemetrySent() const { return udp_.sent(); }
    const PlayerSettings& settings() const { return settings_; }
    bool settingsOpen() const { return settingsOpen_; }
    bool resultsOpen() const { return resultsOpen_; }
    void setResultsOpen(bool open);
    /// Closed by a pad button: the game sees that press as held already (it reads the pad after the menus do), so
    /// B closing the screen does not resume the car too
    void setSettingsOpen(bool open);
    /// The driven car's newest state, if one is driven
    const DriverProfile& driverOf(std::size_t other) const { return live_->driverOf(other); }
    std::optional<DriveState> liveState() { return live_ ? std::optional(live_->state()) : std::nullopt; }
    /// The player's settings changed: each takes effect at once, while driving too, and they are saved
    void changeSettings(const PlayerSettings& settings);
    QVariantMap settingValues() const;
    QVariantMap settingDefaults() const;
    /// Changes settings by their place in the file, all at once, as `setSettingField` takes them. A wheel's first
    /// change takes the base's type for the rest of its settings, as the web's first-run wheel setup would.
    Q_INVOKABLE void setSettings(const QVariantMap& changes);
    /// Puts a livery on a car, both by id, at once (while driving too), and keeps it (the web's `setCarSkin`)
    /// @returns false for one it doesn't have, or wears already by the player's choice
    Q_INVOKABLE bool chooseSkin(const QString& carId, const QString& skin);
    QString timeOfDay() const;
    QString circuitTime() const;
    double hour() const { return shownDay_.hour; }
    double airTemperature() const { return shownDay_.air; }
    double roadTemperature() const { return shownDay_.road; }
    QString roadSurface() const { return QString::fromLatin1(shownDay_.surface); }
    bool raining() const { return shownDay_.raining; }
    bool rainingHard() const { return shownDay_.rainingHard; }
    bool headlights() const { return headlightsShown_; }
    bool headlightsFlash() const { return flashShown_; }
    bool timePasses() const { return settings_.timeScale > 0.0; }
    bool fahrenheit() const { return settings_.temperatureUnit == "f"; }
    QString weather() const;
    QVariantList forecast() const;
    bool ownForecast() const;
    /// The hour of a time of day, by its name
    Q_INVOKABLE double hourOfTime(const QString& id) const;
    /// Picks when drives start, by its name, kept in the settings; one under way goes on from there at once
    Q_INVOKABLE void chooseTimeOfDay(const QString& id);
    /// For this run only, as from the command line, until another time is picked
    void startAt(double hour);
    /// The same of the weather that drives start in, by its name
    Q_INVOKABLE void chooseWeather(const QString& name);
    void startIn(WeatherKind kind);
    /// What the live car sounds like: played while it is live. Without it the car is silent.
    void setCarSound(std::shared_ptr<const CarSoundFiles> files, CarSoundSource source);
    bool hasCarSound() const { return soundFiles_ != nullptr; }
    /// Whether it has played since the program started, and the gaps in it so far
    bool carSoundPlayed() const { return soundPlayed_; }
    int carSoundGaps() const { return soundGaps_ + (sound_ ? sound_->gaps() : 0); }
    /// The other cars as they were last heard, and as which model the player's
    const HeardCars& heardCars() const { return heardField_.heard(); }
    std::size_t heardAs() const { return heardAs_; }
    /// The spotter's last call
    std::optional<SpotterCall> spotterSaid() const { return spotterSaid_; }
    /// A made-up car so far to the player's left (m), for the spotter alone
    void pretendBeside(std::optional<double> left) { beside_ = left; }
    /// How the simulation keeps time, while the car is driven
    std::optional<DriveStats> driveStats() const;
    /// Speed, gear and lap time of the driven car, or empty
    QString instruments() const { return instruments_; }
    Seat seat() const { return seat_; }
    QString seatName() const;
    /// By a view's name, kept as the player's (Settings)
    void setSeatName(const QString& name);
    QStringList views() const;
    /// The next place to watch from
    Q_INVOKABLE void changeSeat();
    /// Why the recording doesn't play, or empty
    QString problem() const { return problem_; }
    QString status() const { return status_; }
    void setStatus(const QString& status);

    /// Whether only the scene should show
    bool forPictures() const { return forPictures_; }
    /// Stays still here, as in OrbitCamera, and hides the interface
    /// @param metres look at the road this far round the lap, with a yaw of 0 in front of cars that come by,
    /// rather than at the car
    /// @param braking the car's brake lamps are on
    /// @param dirt how dirty the car is, 0 to 1
    void takePictureFrom(double yaw, double pitch, double distance, std::optional<double> metres,
                         bool braking = false, double dirt = 0.0);
    /// Stays at this moment of the recorded drive, and hides the interface
    /// @returns whether there is a recording; otherwise problem() says why not
    bool takePictureAt(double seconds, Seat seat);

    /// The player's hands on the car, and its sound: each frame, one that isn't drawn too (the frame rate's
    /// cap)
    bool latchedBoost();
    void steer();
    /// `sounds_`, from the player's car and the others about it
    void gatherSounds();
    std::size_t soundOfOther(std::size_t other) const;
    /// Anew, the player heard as one of them
    void startSound(std::size_t as);
    /// What the spotter calls in this frame (s, by any clock)
    void followSpotter(double now);
    /// Nothing of the drive is heard
    bool hushed() const;
    const HeardCars& hearField(const Camera& camera);
    /// The scene now, steered as well. Moves by the clock, whatever the frame rate.
    SceneState state();
    /// The car's screens to be painted anew since it was last asked
    std::vector<CarDash::Change> takeScreens() { return std::exchange(screens_, {}); }
    /// Mouse and keyboard events that the interface didn't take
    void handle(QEvent* event);

signals:
    void spinningChanged();
    void flyingChanged();
    void drivingChanged();
    void liveChanged();
    void autopilotChanged();
    void instrumentsChanged();
    void seatChanged();
    void mirrorPlaceChanged();
    void problemChanged();
    void statusChanged();
    void forPicturesChanged();
    void forceFeedbackChanged();
    void pausedChanged();
    void seatPanelChanged();
    void replayingChanged();
    void watchingChanged();
    void viewsChanged();
    void hudShownChanged();
    void odometerShownChanged();
    void usageShownChanged();
    void usageChanged();
    void speedUnitChanged();
    void menuChoiceChanged();
    void menuItemsChanged();
    void calibrationChanged();
    void telemetryAsked();
    /// The pause menu's Restart race, and its Race settings
    void restartAsked();
    void raceSettingsAsked();
    void titleChanged();
    void settingsChanged();
    void carForceChanged();
    void settingsOpenChanged();
    void resultsOpenChanged();
    /// The pause menu's Settings: the interface opens its screen
    void settingsAsked();
    /// The pause menu's Garage
    void garageAsked();
    /// The pause menu's Conditions
    void conditionsAsked();
    void conditionsChanged();
    void headlightsChanged();
    /// The pause menu's Main menu: the interface asks first, as this ends the drive (`toTitle`)
    void titleAsked();
    /// Its Multiplayer: the room's page
    void multiplayerAsked();
    /// The player asked to close the program
    void quitAsked();
    void programRestartAsked();
    void contentChanged();
    void loadingChanged();
    /// A car or circuit was chosen: the window loads them, and calls setContent once they are ready
    /// @param carId, trackId the ones to drive, "" for those driven now
    void loadAsked(const QString& carId, const QString& trackId);
    /// A race is to start among so many: the window loads them, calls `setOthers`, and then `raceReady`
    void fieldAsked(int cars);
    /// The ghost's lap was driven in this listed car: it is to look like it. "" for the player's
    void ghostCarAsked(const QString& carId);
    void ghostChanged();
    void recordChanged();
    void bestLapsChanged();
    /// Something went well: to be said in a few words
    void done(const QString& what);
    /// The car browser was left with a car picked and "Choose car" not pressed: it is taken, and the player
    /// told
    void carChangedTo(const QString& title);

private:
    /// Where the Garage's setup files go and come from
    static GarageModel::Folders garageFolders();

    using Clock = std::chrono::steady_clock;
    /// What the camera looks at, and which way that faces
    struct Subject {
        Vec3 at;
        double heading;
    };

    Subject roadAt(double metres) const;
    /// A new run, repaired: from the grid, or a flying lap
    void startRun(bool flying);
    /// The crew's or the restart's tyres are the setup's from now on
    void takeFitted(const DriveState& car);
    /// The control that calls the tow, held
    bool towHeld(const ButtonActions::Frame& actions) const;
    bool towOffered() const;
    bool loadRecording();
    /// Starts watching a car that drives, or goes back to the standing one
    void watch(bool driven);
    /// @returns whether it is one of the keys to drive with
    /// @returns whether the pause menu took it
    bool menuKey(const QKeyEvent& press);
    /// The in-car menu takes presses: a car is driven, with the HUD on
    bool mfdListens() const {
        return live_ && !waiting() && !settingsOpen_ && !resultsOpen_ && !show_.takesScreen() && hudShown_;
    }
    /// Its dials' keys, which go on while they are held
    bool mfdKey(const QKeyEvent& press);
    /// The gamepad's buttons for the game, not the car: pause, restart, and the menu's
    /// The pause menu's keys and pad: along its items, and back to the drive
    void stepMenu(int by);
    void resumeByKey();
    /// The car stands still for the pause menu or the seat's panel
    std::vector<MenuItem> menu() const;
    bool stopped() const { return livePaused_ || seatPanel_ || rerun_; }
    /// Or for the show before a career's round
    /// Or as the player only watches the others
    bool waiting() const { return stopped() || preRace_.playing() || watching_; }
    /// That show runs, and has the keys and buttons
    bool preRaceOn() const { return preRace_.playing() && !stopped(); }
    /// Tells it what there is of the career's round or test day
    void armPreRace();
    void followPreRace(double seconds);
    /// What films it, where the cars stand
    void aimPreRace(const CarPose& car, const CarShape& shape, SceneState& state);
    /// A key or a button of it, or its end
    void leavePreRace();
    /// The live car, or in a replay the player's own then
    const DriveState& shownCar();
    /// The one that the picture and the sound follow: in a replay perhaps another
    const DriveState& watchedCar();
    std::optional<std::size_t> followedOther() const;
    /// The picture stands still; in a room that is only watched its cars go on
    bool stands() const { return watching_ ? stopped() : waiting(); }
    /// A room's race or its free driving, seen without a car of one's own
    void followWatching();
    /// The start's red ones, while it stands under them
    std::optional<int> lightsOut() const;
    void endWatching();
    const CarRig& watchedRig() const;
    /// Whether one of the others is the same model as the player's car
    bool sameModel(std::size_t other) const;
    void followReplay(double seconds);
    /// Closes it, and leaves the rest to who calls
    void dropReplay();
    /// Where the player watches from in a view on the car, with their own seat and field of view
    std::optional<CarEye> eyeOf(Seat seat) const;
    /// The shown view of this car a step on, or back to the car's own
    void moveSeat(const std::optional<SeatShift>& step);
    /// @returns whether the panel is open: every key is its own then
    bool seatPanelKey(const QKeyEvent& press);
    /// The seat's keys while driving: with Alt, and [ and ]
    bool seatKeys(const QKeyEvent& press);
    /// The camera key's and button's two uses: a tap changes the view, held they open the seat's panel
    void cameraHeld(bool buttonPressed, bool buttonDown);
    /// What a gamepad's or a wheel's buttons do besides driving
    void workButtons(const ButtonActions::Frame& actions);
    /// The menus' buttons held now, whatever they are bound to
    MenuButtons menuButtonsNow() const;
    ButtonActions::Frame readActions();
    /// Buttons held now are no presses: those that started the car or closed a menu
    void holdButtons();
    /// What an action does as its key or button is pressed
    void act(KeyAction action);
    /// Where the player looks with the right stick, while it has nothing else to do
    LookAngles looking() const;
    /// Writes the settings, if there is a file; a failure is shown as a problem
    void saveSettings();
    void readInstruments(const DriveState& car);
    /// Opens or closes the wheel's force, as it is wanted now
    void feel();
    void stopFeeling();
    /// The settings into the controls, and into the car and its force while it drives
    void applySettings();
    /// The garage's kept setup on the live car, as the web puts it on a new car: the tyres', then the chassis' in
    /// the car's sheet
    void putSetupOn();
    /// The setup kept for the car (and the player's own aid levels for it on the assist preset), into the Garage
    void loadSetup();
    /// What the car's dials show with the aids of the assist preset and the player's own dials
    GarageTuner shownTuner() const;
    /// The Garage's dial change: on the car, and the aid levels it touched kept
    void setDials(const GarageTuner& dials);
    /// Writes to the garage file; what goes wrong is told as the problem
    bool keepSetup(const std::function<void(GarageFile&)>& keep);
    /// The wheel's settings for the base plugged in
    /// What the wheel's force does; none where the player has no wheel that pushes back
    std::optional<ForceReading> forceReading();
    /// The force as the chosen car has it
    FfbSettings forceSettings() const;
    WheelSettings playerWheel() const;
    /// The recording's car as it is now
    CarPose drivenPose() const;
    /// The view the player keeps, or behind the car where this one hasn't it
    Seat keptSeat(const std::string& view) const;
    /// The view that the picture is from: from outside while the show films
    Seat shownSeat() const {
        return show_.films() || preRace_.playing() || (watching_ && !followedOther()) ||
                       (followedOther() && !hasView(seat_))
                   ? Seat::Chase
                   : seat_;
    }
    /// The same for the player's own car: from outside while another is followed
    Seat ownSeat() const { return followedOther() || watching_ ? Seat::Around : shownSeat(); }
    /// Whether the car that is watched has it
    bool hasView(Seat seat) const { return !traitsOf(seat).onCar || watchedRig().eye(seat) != nullptr; }
    /// The hour a drive starts at
    double startHour() const;
    Weather startWeather() const;
    /// The picture's own part of a new one
    void newSky();
    std::optional<std::string> circuitsOwnTime() const;
    /// The hour a drive starts at on the live car, if there is one: the day begins again
    void startDay();
    /// The hour, the temperatures and the sun as they are now
    void followDay(Clock::time_point now);
    /// The clouds go with the wind
    void driftClouds(double seconds);
    /// The camera of the view it is driven in
    void placeCamera(double seconds, const CarPose& car, const CarShape& shape, SceneState& state);
    /// Where the scene is seen from: a view of the driven car, the title screen's, or the one the player
    /// turns
    void aimCamera(double seconds, const CarPose& car, const CarShape& shape, SceneState& state);
    /// The rain on the glass before the driver
    void wetGlass(double seconds, const CarPose& car, const CarShape& shape, SceneState& state);
    /// Which mirrors show the road behind, once the camera is there
    /// The HUD's radar and the names over the others, seen by the scene's camera
    void nameOthers(const CarPose& car, const SceneState& state);
    void placeMirrors(const CarPose& car, const CarShape& shape, double nowMs, SceneState& state);
    /// Whether the title screen's own camera looks at the standing car
    bool titled() const { return title_ && !driving_ && !live_ && !forPictures_; }

    /// The headlights' button and the flash, each frame
    void workLights(Clock::time_point now);
    /// The car's lamps, and its cockpit's as far as they light by themselves
    CarSurroundings lampsAround() const;
    /// Out of its exhausts and off its brakes
    void giveOff(double seconds, const CarPose& car, const CarShape& shape, const CarReadings& readings,
                 SceneState& state);
    /// The smoke, the dust and the rest that the tyres leave
    void moveOthers(double seconds, const CarPose& car);
    /// The other cars about the player's where they are now: another player's, the computer's or a replay's.
    /// They point to what is gone when the drive is next asked for anything
    std::vector<std::optional<DriveThread::Other>> othersNow();
    /// The room goes on, once a picture, or often enough without one
    void followRoom(double seconds);
    /// What the room's race asks of this car, once it can be done
    void takeRoomOrders();
    /// The room begins on another circuit than this one, which is here
    void goToRoomsTrack();
    /// The host's weather and hour: told, or followed
    void shareWeather(Clock::time_point now);
    /// The player's own, with the room's rule over the racing line (the web's room-racing-line.ts)
    PlayerSettings lineSettings() const;
    void startRoomRace(const net::RaceDesk::Begins& begins);
    /// What every run begins with: nothing held, no page open
    void newRun();
    /// The road that is shared with the others in the room is this circuit, for this car
    void joinRoad();
    /// What the marshals show at their posts
    void judgePosts(double seconds, const CarPose& car);
    void throwUp(double seconds, const CarPose& car, SceneState& state);
    void lightLamps(double seconds, const CarPose& car, const CarShape& shape, const CarReadings& readings,
                    const CarSurroundings& around, SceneState& state);

    /// The car standing on the grid
    void park();
    /// Under what is drawn
    Ground& groundShown() { return ground_ != nullptr ? *ground_ : static_cast<Ground&>(*drawnGround_); }
    /// Its wheels as they are drawn: how far round, how blurred, and on the road
    SceneState drawn();
    void drawWheels(CarPose& car, const CarShape& shape, double seconds, SceneState& state);
    void toggleCamera(Seat seat);
    /// Back from one of those two
    void leaveCamera();
    FreeCamera::Stick flightStick() const;
    /// How the free camera is left, as its notice says it: {control}, or {button} for one of a gamepad's
    QVariantMap freeCameraKey() const;
    /// The view the settings ask for, as far as this car has it
    void seatAsKept();
    /// The browsers' lists after a change of the content, the library, the loading or the units
    void refreshBrowsers();
    std::string refreshCareers();
    /// The livery the car wears, into what the title and the Garage show
    void showWornLivery();
    /// Stars or unstars, and keeps it
    void toggleFavorite(LibraryKind kind, const std::vector<std::string>& ids);

    const Track* track_;
    Ground* ground_ = nullptr;
    const StartLamps* startLamps_ = nullptr;
    const FlagPanels* flagPanels_ = nullptr;
    PostFlags postFlags_;
    std::optional<PostFlag> shownFlag_;
    const Walls* walls_ = nullptr;
    const CarRig* rig_;
    CarDriver::Memory driver_;
    CarLamps::Memory lamps_;
    CarFumes fumes_;
    const CarDash* dash_ = nullptr;
    CarDash::Memory dashMemory_;
    const StandInDriver* standIn_ = nullptr;
    const CarMirrors* mirrors_ = nullptr;
    const CarGlass* glass_ = nullptr;
    const CarWipers* wipers_ = nullptr;
    /// The doors, bonnet and wings that a mod moves, and its switches
    const CarExtras* extras_ = nullptr;
    CarExtras::Memory extrasMoved_;
    const CarDents* dents_ = nullptr;
    CarDents::Memory dented_;
    ExtraSwitches extraSwitches_;
    WiperSwitch wiperSwitch_;
    WindscreenWater glassWater_;
    const Headlamps* headlamps_ = nullptr;
    HeadlightSwitch lights_;
    HeadlightButton lightsButton_;
    /// As the HUD tells it
    bool headlightsShown_ = false;
    bool flashShown_ = false;
    FlashTimer flash_;
    /// The flash's key
    bool flashing_ = false;
    hud::SeenMirrors seenMirrors_;
    QRectF mirrorPlace_;
    /// Of a car with a roof
    std::optional<CabinRoom> cabin_;
    /// Of the car (`ModCar::classId`): a race's rules go by it
    std::string carClass_ = "road";
    StandInDriver::Memory standInDrives_;
    CarWheels wheels_;
    DrawnSpin wheelSpin_;
    TyreSeating seating_;
    /// Under the wheels that are drawn, where the circuit's model has no ground: the simulation's thread has
    /// its own
    std::optional<TrackGround> drawnGround_;
    std::vector<CarDash::Change> screens_;
    std::string carId_;
    std::string trackId_;
    QVariantMap shown_;
    std::shared_ptr<const GameContent> game_;
    bool driveWaits_ = false;
    bool raceWaits_ = false;
    /// The race that the car drives in, and its chance
    struct RunningRace {
        RaceSetup setup;
        std::uint32_t seed = 0;
        /// What its grid is made of, after qualifying
        std::optional<Qualified> qualified{};
    };
    std::optional<RunningRace> race_;
    /// A career's round or test day that is loaded for, by the game's own names
    struct CareerAsked {
        std::string career;
        CareerDrive::Mode mode{};
        std::string car;
        std::string circuit;
    };
    std::optional<CareerAsked> careerAsked_;
    /// What is driven for a career
    std::unique_ptr<CareerDrive> careerDrive_;
    /// Loaded for a career, not chosen by the player: the settings keep the player's own
    std::string lentCar_;
    std::string lentTrack_;
    /// The player's own car, to come back after it
    std::string ownCar_;
    /// The screen of careers comes back with the title
    bool careerBack_ = false;
    QVariantMap calibration_;
    /// The player still qualifies for it
    bool qualifying_ = false;
    /// To start anew with other settings: without another qualifying, on the last one's grid
    std::optional<RunningRace> again_;
    RaceModel raceModel_;
    RaceShow show_;
    ShowModel preRace_;
    /// The test day's, as the show was told
    std::optional<double> shownAim_;
    std::shared_ptr<const RaceState> pretended_;
    std::optional<ForceReading> pretendedForce_;
    /// The race's result is on the screen, under a menu too
    bool resultShown_ = false;
    /// The last frame's picture was the show's
    bool filmed_ = false;
    bool loading_ = false;
    QString loadProblem_;
    /// The circuit last asked for while loading
    std::string loadingTrack_;
    std::unique_ptr<BrowserModel> carBrowser_;
    std::unique_ptr<BrowserModel> circuitBrowser_;
    /// On the grid
    CarPose parked_;
    CarShape parkedShape_;
    std::filesystem::path recordingFile_;
    std::optional<RecordedDrive> recording_;
    bool driving_ = false;
    std::optional<CarData> data_;
    HudModel hud_;
    /// The drive's telemetry over UDP, when the player switched it on (13.1)
    TelemetrySender udp_;
    HudEditorModel hudEditor_;
    hud::ShiftBeep shiftBeep_;
    std::unique_ptr<MfdModel> mfd_;
    MfdRepeat mfdWays_;
    MfdButton mfdButton_;
    bool hudShown_ = true;
    /// The key that gives and takes the autopilot, or empty
    QString autopilotKey_;
    bool odometerShown_ = false;
    bool crowdFlashes_ = false;
    std::optional<std::uint32_t> cloudSeed_;
    /// Picked when the weather starts
    std::optional<ShownClouds> clouds_;
    bool usageShown_ = false;
    QString usage_;
    /// Bumped by each restart, as the web's `runId`: the delta's trace starts over
    std::uint64_t runId_ = 0;
    std::optional<SettingsFile> settingsFile_;
    std::optional<GarageFile> garageFile_;
    std::optional<LapFiles> laps_;
    /// Of the best lap that the HUD compares with, "" before one was looked for; and its time (ms)
    std::string lapClass_;
    std::optional<double> keptBest_;
    /// The last lap being written, on a thread of its own: what went wrong, or ""
    struct Written {
        std::string wrong;
        /// All the best laps, if they could be read
        std::vector<BestLap> bests;
    };
    std::future<Written> lapWritten_;
    std::vector<BestLap> bests_;
    /// Of this car on this circuit since they were loaded, the newest first
    std::vector<SessionLap> sessionLaps_;
    TelemetryModel telemetry_;
    CareerModel careers_;
    std::string careerStandIns_;
    ModsModel mods_;
    ContentDownloads downloads_;
    bool offline_ = false;
    /// The content with what the server offers, for the browsers: made anew when either changes
    std::shared_ptr<const GameContent> browsing_;
    /// When the catalogue was last asked for
    std::optional<std::chrono::steady_clock::time_point> askedServer_;
    /// The browsers follow a download's progress a few times a second, not at each piece
    QTimer downloadsShown_;
    /// Asks the server for its catalogue, when a browser opens and it wasn't asked lately
    void askServer();
    /// Takes in what has been written, if it has
    void followLaps();
    std::optional<DriverRecord> record_;
    /// Driving, and not paused, since then, and in what
    struct Stint {
        Clock::time_point since;
        std::string carId;
        std::string trackId;
    };
    std::optional<Stint> stint_;
    void followStint();
    /// The race under way as it was last kept, once the player has a result
    std::optional<RaceRecord> raceKept_;
    bool raceFastest_ = false;
    void keepRace(const RaceState* race);
    void saveRecord();
    /// As the list has it, or the id of one that is gone
    QString circuitName(const std::string& id) const;
    /// Reads the best lap of the class now driven, when that has changed
    void followLapClass();
    std::unique_ptr<GarageModel> garage_;
    std::unique_ptr<ControlBindings> bindings_;
    /// The car's setup as the Garage has it, and the dials the player set (the others the assist preset's)
    SetupState setup_;
    /// A tyre setup was kept or changed: it goes on the car at its start
    bool tyresSet_ = false;
    // Kept from car to car while the program runs, as in the web version
    CompoundSlot compound_ = CompoundSlot::Soft;
    /// The car is out, and its new run has been asked for
    bool wreckSeen_ = false;
    /// The crew's stops in this run that `compound_` knows of
    int stopsSeen_ = 0;
    /// The pad's Restart went down while a tow was offered: held it tows, let go it restarts
    bool restartHeld_ = false;
    AeroPackage aeroPackage_ = AeroPackage::Balanced;
    bool boostLatched_ = false;
    /// All of the throttle was given since
    bool latchSawFull_ = false;
    GarageTuner dials_{};
    PlayerSettings settings_;
    bool settingsOpen_ = false;
    bool resultsOpen_ = false;

    int menuChoice_ = 0;
    bool title_ = true;
    TitleCamera titleCamera_;
    Picture picture_;
    /// Last frame's, for their presses
    MenuButtons menuBefore_{};
    std::shared_ptr<const CarSoundFiles> soundFiles_;
    CarSoundSource soundSource_;
    /// Of the models that drive, the player's first; none before the drive
    std::vector<ModelSound> sounds_;
    /// Which of them the player's car is heard as: the followed one's in a replay
    std::size_t heardAs_ = 0;
    HeardField heardField_;
    Spotter spotter_;
    bool spotterTalks_ = false;
    std::optional<SpotterCall> spotterSaid_;
    std::vector<Vector3> spotterCars_;
    std::optional<double> beside_;
    std::unique_ptr<CarSoundPlayer> sound_;
    bool soundPlayed_ = false;
    /// Of the players gone
    int soundGaps_ = 0;
    /// Outlives `live_`, which uses it
    std::unique_ptr<ForceFeedback> feel_;
    std::unique_ptr<DriveThread> live_;
    /// The open replay of its drive
    std::unique_ptr<Rerun> rerun_;
    ReplayModel replayModel_;
    ClipModel clip_;
    Soundtrack music_;
    /// The pause menu has it
    bool menuReplays_ = false;
    bool replayPicks_ = false;
    /// The driver's view before it, and as the settings had it
    struct SeatBefore {
        Seat seat;
        std::optional<std::string> kept;
    };
    std::optional<SeatBefore> seatBefore_;
    /// Seconds until it opens by itself, and how fast it plays then
    std::optional<std::pair<double, double>> replayAfter_;
    bool forceFeedback_ = false;
    bool wheelBusy_ = false;
    bool livePaused_ = false;
    bool seatPanel_ = false;
    int seatRow_ = 0;
    /// Since when the camera key and the pad's button are down, until they have done their work
    std::optional<Clock::time_point> cameraKeyDown_;
    std::optional<Clock::time_point> cameraButtonDown_;
    /// When the pad's held left or right moves the seat again
    Clock::time_point seatRepeats_;
    std::uint32_t feelDevice_ = 0;
    bool autopilot_ = false;
    DrivingControls controls_;
    KeysDown keys_;
    /// What each key does
    std::map<std::string, KeyAction> keyActions_ = keyLookup(keyLayout(KeyLayout::Wasd));
    ButtonActions buttons_;
    /// Held now
    ActionSet actionsHeld_;
    DeviceButtons deviceButtons_;
    KeyPresses pressed_;
    std::optional<PadReading> pad_;
    /// It steers and works the pedals
    bool padDrives() const;
    std::optional<WheelReading> wheel_;
    QString instruments_;
    /// Of the drive, when `instruments_` was last written
    std::uint64_t instrumentsAt_ = 0;
    /// Seconds into the recording
    double driven_ = 0.0;
    bool paused_ = false;
    Seat seat_ = Seat::Chase;
    /// The view to go back to from the free camera or the trackside ones, when a key brought them
    std::optional<Seat> backTo_;
    FreeCamera freeCamera_;
    DrivingCamera camera_;
    /// What the car has gathered since it left the grid
    CarGrime grime_;
    CarParticles particles_{chance()};
    TyreSpray spray_{chance()};
    OtherCars others_;
    std::unique_ptr<OnlineSession> online_;
    std::vector<bool> onlineTheirs_;
    std::unique_ptr<RoomModel> room_;
    WatchModel watch_;
    bool watching_ = false;
    /// The one that was watched in the last picture, by their place on the road
    std::optional<std::size_t> watchedBefore_;
    /// The race that was gone to for that
    std::string watchedRace_;
    QTimer roomTimer_;
    /// It waits until this player drives
    std::optional<net::RaceDesk::Begins> roomStart_;
    /// The host's: its drive's weather, as the drive's own thread tells it
    struct ToldWeather {
        std::mutex guard;
        std::optional<Weather::Told> last;
    };
    std::shared_ptr<ToldWeather> toldWeather_ = std::make_shared<ToldWeather>();
    Clock::time_point weatherTold_{};
    /// A guest's: what the host's began as, and the last that was heard of it
    std::optional<Weather::Told> roomWeather_;
    /// The host's drive has the room's weather, not the player's own
    bool hostedWeather_ = false;
    /// The room's circuit was asked for
    std::string trackAsked_;
    /// The room's qualifying is on the screen
    bool usualLapAsked_ = false;
    bool roomQualifies_ = false;
    /// For trials: the autopilot drives the room's races too
    bool roomPilot_ = false;
    DriveThread::Clock::time_point roomSeen_{};
    GhostCar ghost_;
    /// The lap it drives was chosen, and stays when a better one is driven; else it is the best (the web's
    /// `ghostSourceRef`)
    bool ghostChosen_ = false;
    QString ghostChoice_;
    GarageModel::Folders ghostFolders_ = garageFolders();
    /// The lap that the HUD's card tells of
    std::optional<LapRecording> lastLap_;
    /// The best lap of now, as the ghost, unless another was chosen
    void ghostOfBest(const LapRecording* best);
    /// Moved onto this circuit if it is of another version of it
    void setGhostLap(const LapRecording& lap);
    void showGhost(double seconds, Clock::time_point now, const CarPose& car, SceneState& state);
    /// Where the camera was in the last frame
    Vector3 lastEye_;
    Camera listener_{};
    LineGuide lineGuide_;
    /// What it paints in the pits, the start's lamps and the marshals' panels
    std::vector<LinePiece> marks_;
    /// The exhausts always spit
    bool flames_ = false;
    QString problem_;
    bool spinning_ = true;
    bool flying_ = false;
    bool forPictures_ = false;
    bool picturedBraking_ = false;
    QString status_;
    View view_;
    /// Around the standing car, while flying or driving
    View before_{};
    /// Metres round the lap
    double flown_ = 0.0;
    /// Where on the lap a picture is taken, if it isn't of the car
    std::optional<double> still_;
    Clock::time_point since_ = Clock::now();
    Clock::time_point steered_ = since_;
    bool dragging_ = false;
    QPointF dragFrom_;
    /// Given for this run
    std::optional<double> givenHour_;
    std::optional<WeatherKind> givenWeather_;
    /// On the circuit now, driven or not
    WeatherNow weather_;
    /// As the menus show it
    struct ShownDay {
        double hour = 0.0;
        double air = 0.0;
        double road = 0.0;
        const char* surface = "dry";
        bool raining = false;
        bool rainingHard = false;

        bool operator==(const ShownDay&) const = default;
    };
    ShownDay shownDay_;
    SkyMoment sky_;
    Clock::time_point skyAt_{};
};

} // namespace lcd
