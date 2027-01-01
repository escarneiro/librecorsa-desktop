#pragma once

#include "content/bindings.hpp"
#include "content/hud_parts.hpp"
#include "content/tuner_presets.hpp"
#include "sim/camera_feel.hpp"
#include "sim/driver_seat.hpp"
#include "sim/forecast.hpp"
#include "sim/pit_plans.hpp"
#include "sim/race_setup.hpp"
#include "sim/vehicle.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// The player's settings, kept between runs in a file of the web version's own layout (its `PlayerSettings`, which
/// the browser keeps under `bugesera.settings.v1`): the fields this program has so far, read with the web's rules
/// (`parsePlayerSettings`), and every other field of the file left as it is. Names and defaults are the web's.

namespace lcd {

/// The steering assist's sliders, the same for the keys and a gamepad (the web's `DeviceAssistTuning`)
struct AssistSliders {
    double selfSteerStrength = 0.5;
    double dampingStrength = 0.5;
    double speedSensitivity = 0.5;
    double slipLimitMargin = 0.0;
    double maxSelfSteerAngleDeg = 25.0;

    bool operator==(const AssistSliders&) const = default;
};

/// `keyboardTuning`
struct KeyboardSettings {
    double throttleRiseS = 0.25;
    double brakeRiseS = 0.17;
    double steerRiseS = 0.22;
    double steerReturnS = 0.14;
    /// How quickly a held key steers in, times the car's own curve
    double steerSensitivity = 1.0;
    double halfThrottle = 0.5;
    double halfBrake = 0.5;
    bool exitAssist = true;
    bool brakeAssist = true;
    double pedalAssistStrength = 0.5;
    AssistSliders assist;

    bool operator==(const KeyboardSettings&) const = default;
};

/// `padTuning`: the stick, its pedals, looking around and the steering assist (rumble is left alone)
struct PadSettings {
    double steeringRate = 0.5;
    double deadzone = 0.05;
    double outerDeadzone = 0.02;
    double linearity = 1.0;
    double throttleGamma = 1.0;
    double brakeGamma = 1.8;
    double stickPedalDeadzone = 0.1;
    /// "left" or "right": the stick that steers; the stick pedals are on the other
    std::string steerStick = "left";
    /// Where each pedal is (`pedalSources`): the web's start on the triggers, the port's on the right stick
    PedalSources pedals = defaultPedals();
    /// The right stick turns the driver's head, where it has no other job (`freeLook`)
    bool freeLook = true;
    /// How far, times the usual
    double freeLookRange = 1.0;
    bool freeLookInvertY = false;
    AssistSliders assist;

    bool operator==(const PadSettings&) const = default;
};

/// A car's own force, in the place of the wheel's
struct CarForce {
    double gain = 1.0;
    double minForce = 0.0;

    bool operator==(const CarForce&) const = default;
};

/// `wheel`: the base, its pedals and its force (telemetry is left alone, and the bindings, which go by the
/// browser's numbers)
struct WheelSettings {
    /// "direct_drive" or "belt_gear"
    std::string type = "direct_drive";
    /// The file names a type: the player chose one, here or in the web version's wheel setup
    bool typeChosen = false;
    double rotationDeg = 1080.0;
    double brakeGamma = 2.4;
    double steerDeadzone = 0.0;
    double steerSmoothingS = 0.0;
    bool ffbEnabled = false;
    double ffbGain = 1.0;
    double ffbMinForce = 0.0;
    /// By car, as its garage goes (`CarData::garageKey`): `ffbPerCar`
    std::map<std::string, CarForce> carForces;
    double ffbCurve = 1.0;
    double ffbKerb = 0.35;
    double ffbAbs = 0.2;
    double ffbSlip = 1.0;
    double ffbShift = 0.0;
    bool ffbInvert = false;
    double ffbDamping = 0.1;
    double ffbFilterS = 0.0;
    double ffbDownforceComp = 0.0;
    bool ffbCollisionGuard = true;
    /// Telemetry sent over UDP to a local bridge, 60 packets a second (the web's `telemetry-out.ts`), and its
    /// port
    bool telemetryOut = false;
    double telemetryPort = 20790.0;
    /// What its buttons do, and those of other devices beside it (`desktop.wheelButtons`)
    WheelButtons buttons = defaultWheelButtons();
    /// The rim, the pedals and a handbrake lever as the player calibrated them (`desktop.wheelSteer`,
    /// `desktop.wheelThrottle` and so on)
    WheelAxes axes;

    bool operator==(const WheelSettings&) const = default;
};

/// `racingLineStyle`: how the racing line is drawn, and the lines along the road's edges
struct RacingLineSettings {
    /// "full" or "zones"
    std::string shows = "full";
    /// The braking points move with the car's grip and weight
    bool followsGrip = true;
    /// "short", "medium", "long" or "lap"
    std::string length = "lap";
    double opacity = 0.88;
    /// "braking" or "single"
    std::string colour = "braking";
    /// "dashes", "chevrons" or "ribbon"
    std::string shape = "dashes";
    /// "early", "normal" or "late"
    std::string warning = "normal";
    bool edges = false;
    /// "white" or "braking"
    std::string edgeColour = "white";

    bool operator==(const RacingLineSettings&) const = default;
};

/// `audio`: what this program plays so far
struct AudioSettings {
    double volume = 1.0;
    /// The kerbs' roar and rumble, 0 to 1.5
    double kerbs = 1.0;
    bool muted = false;
    /// The menus' sounds: off unless turned on, as in the web version
    bool uiSound = false;
    /// "felt", "desk" or "marimba" (the web's fourth, "synth", is read as the default)
    std::string uiSoundSet = "felt";
    double uiSoundVolume = 0.6;
    /// The voice that calls the cars alongside, its own volume and which of `kSpotterVoices`
    bool spotter = false;
    double spotterVolume = 1.0;
    std::string spotterVoice = "jim";
    /// As a team's radio sounds
    bool spotterRadio = true;
    /// The music's level in the menus, in a race and over its result and replays, 0 to 1
    double menuMusic = 0.8;
    double raceMusic = 0.2;
    double replayMusic = 0.8;
    /// Music while driving
    bool raceMusicOn = false;
    /// The pieces switched off: the web's ids, and those of the player's own ("menu/My song")
    std::vector<std::string> musicOff;
    /// The music alone is off
    bool musicMuted = false;

    bool operator==(const AudioSettings&) const = default;
};

/// Starred and recently chosen cars and circuits (the web's `ContentLibrary`, `library` in the file): car ids and
/// circuit layout ids, kept even when their content is gone
struct ContentLibrary {
    std::vector<std::string> favoriteCars;
    std::vector<std::string> favoriteCircuits;
    /// Most recent first
    std::vector<std::string> recentCars;
    std::vector<std::string> recentCircuits;

    bool operator==(const ContentLibrary&) const = default;
};

/// The web's `LIBRARY_FAVORITES_MAX` and `LIBRARY_RECENT_MAX`
inline constexpr std::size_t kLibraryFavoritesMost = 256;
inline constexpr std::size_t kLibraryRecentMost = 12;

/// More packages than anyone switches off
inline constexpr std::size_t kModsOffMost = 1024;

enum class LibraryKind { Cars, Circuits };

/// Stars or unstars (the web's `toggleLibraryFavorite`): `ids` are the entry's (a venue gives every layout's, the one
/// shown first). Starring adds the first; unstarring takes them all off.
ContentLibrary toggledFavorite(const ContentLibrary& library, LibraryKind kind, const std::vector<std::string>& ids);

/// The id moved to the front of the recents (the web's `pushLibraryRecent`)
ContentLibrary withRecent(const ContentLibrary& library, LibraryKind kind, const std::string& id);

/// A race as the settings keep it, in the web's words (`race`): what `raceSetup` makes a `RaceSetup` of
struct RacePlan {
    /// "laps" or "time"
    std::string length = "laps";
    double laps = 5.0;
    double minutes = 15.0;
    double opponents = 5.0;
    /// The player's place on the grid: "back", "middle", "front" or "random"
    std::string grid = "back";
    /// The others': "pace", "qualifying" or "reversed"
    std::string aiGrid = "qualifying";
    /// Minutes of qualifying before it, which makes the grid; 0 for none
    double qualifying = 0.0;
    /// "off", "reduced" or "full"
    std::string damage = "reduced";
    /// "clean", "normal" or "hard"
    std::string aggression = "normal";
    /// "auto" (from a stand), "standing" or "rolling"
    std::string start = "auto";
    /// "assisted", or "manual": the player lets the clutch out, or holds a rolling start's speed
    std::string launch = "assisted";
    /// Which rules: "open_wheel", "endurance_sprint", or "auto", by the player's car
    std::string rulePreset = "auto";
    /// "auto", by those rules, or "off"
    std::string trackLimits = "auto";
    /// Every car has to make so many
    double pitStops = 0.0;
    /// The cars burn fuel
    bool fuelUse = false;

    bool operator==(const RacePlan&) const = default;
};

/// The parts of the HUD's GT-Like layout and what only it has (`hud.gtLike`)
struct GtLikeSettings {
    bool order = true;
    bool timer = true;
    /// A sound for a sector or a lap that is a best one
    bool chimes = true;
    bool map = true;
    bool lapList = true;
    bool cluster = true;
    /// "auto" (round in road cars), "digital" or "analog"
    std::string revCounter = "auto";
    bool pedals = true;
    bool tyres = true;
    bool tyrePressure = false;
    /// "auto" (while there is some), "always" or "off"
    std::string damage = "auto";
    /// The lamps of the aids and the warnings
    bool aids = true;
    bool blindSpot = true;
    /// A sheet of its own in the in-car menu
    bool mfdRadar = true;
    bool overtake = true;
    bool countdown = true;
    bool countdownBeeps = true;
    bool pitPanel = true;
    bool session = true;
    bool brakeCue = false;

    bool operator==(const GtLikeSettings&) const = default;
};

/// The parts of the ACC-Like one (`hud.gtSim`)
struct AccLikeSettings {
    bool timing = true;
    bool session = true;
    /// Race control's calls and the pit stop are then its own; else the usual notices have them
    bool banner = true;
    bool relative = true;
    bool radar = true;
    bool cluster = true;
    bool tyres = true;
    bool damage = true;
    bool pit = true;
    /// "relative" (near on the road) or "standings"
    std::string list = "relative";
    /// "small", "medium" or "large"
    std::string radarSize = "medium";

    /// Of its usual size
    double radarScale() const { return radarSize == "small" ? 0.8 : radarSize == "large" ? 1.25 : 1.0; }
    bool operator==(const AccLikeSettings&) const = default;
};

/// The parts of the TinyPedal one (`hud.tinyPedal`)
struct TinyPedalSettings {
    bool session = true;
    bool timing = true;
    bool deltabest = true;
    bool flag = true;
    bool gear = true;
    bool rpmLed = true;
    bool trailing = true;
    bool pedal = true;
    bool steeringWheel = true;
    bool onboard = true;
    bool fuel = true;
    bool tyreTemp = true;
    bool tyreWear = true;
    bool brakeTemp = true;
    bool trackMap = true;
    bool weather = true;
    bool radar = true;
    bool damage = true;
    // Off until asked for
    bool frictionCircle = false;
    bool tyrePressure = false;
    bool brakePressure = false;
    bool steeringMeter = false;
    bool wheelTelemetry = false;
    bool suspension = false;
    bool pitEstimate = false;
    bool navigation = false;
    /// "relative" (near on the road), "standings", "both" or "off"
    std::string list = "relative";
    /// "small", "medium" or "large"
    std::string radarSize = "medium";

    bool operator==(const TinyPedalSettings&) const = default;
};

/// LibreCorsa's own room server
inline constexpr const char* kRoomServer = "wss://librecorsa.org/api";
/// Where the cars and circuits that don't come with the game are downloaded from
/// (native/packaging/content-server). If it ever moves, this address redirects to the new one (the user,
/// 2027-01-01)
inline constexpr const char* kContentServer = "https://librecorsa-content.edercarneiru1.workers.dev";

struct PlayerSettings {
    /// The driving view (`camera`): one of the web's `CameraMode`s but "free", the port's own "hood" (which the web
    /// reads as none), or none for the car's own
    std::optional<std::string> camera;
    /// The vertical field of view from the driver's eye (degrees), which moves the other views on the car
    /// along; none for each car's own (`cockpitFovDeg`)
    std::optional<double> cockpitFieldOfView;
    /// Where the player sits in each car, by its id (`cameraNudges`): none for a car's own seat
    std::map<std::string, CarSeat> seats;
    /// The driver's head: on its neck, "natural", or fixed to the car, "static" (`hud.headMovement`)
    std::string headMovement = "static";
    /// The forces move a head on its neck (`hud.helmetCam`, `hud.helmetCamStrength`)
    bool helmetCamera = false;
    double helmetStrength = 1.0;
    /// "pro", "semi_pro" or "assisted": the car's own TC and ABS levels for each
    std::string assistPreset = "semi_pro";
    /// What barriers break on the car when it is driven alone: "off", "reduced" or "full"
    std::string practiceDamage = "off";
    /// A race against the computer's drivers (`race`)
    RacePlan race;
    /// How well they drive, 0 to 100 (`aiSkill`)
    double aiSkill = kUsualSkill;
    /// The stick steers through the steering assist
    bool gamepadAssist = true;
    bool autoGearbox = true;
    bool autoClutch = true;
    /// A 2026 car uses its overtake mode by itself where that helps most
    bool autoOvertake = true;
    /// "smooth", "default" or "sharp": where the file has no `padTuning`, its stick rate and dead zone
    std::string padSensitivity = "default";
    /// The racing line on the road (`racingLine`)
    bool racingLine = true;
    RacingLineSettings line;
    /// A best lap's ghost drives along in practice (`ghost`)
    bool ghost = true;
    /// The way into the pit box on the road, once called in (`pitGuide`)
    bool pitGuide = true;
    /// What each key does (`keys`; the port's own actions in `desktop.keys`), and each of a gamepad's buttons
    /// (`padButtons`)
    KeyBindings keys = keyLayout(KeyLayout::Wasd);
    PadButtons padButtons = defaultPadButtons();
    /// What the player's keyboard prints on keys that an American one prints otherwise, as they are pressed
    /// (`desktop.keyNames`): the settings call them so
    std::map<std::string, std::string> keyNames;
    KeyboardSettings keyboard;
    PadSettings pad;
    WheelSettings wheel;
    AudioSettings audio;
    /// "kmh" or "mph" (`ui.units.speed`)
    std::string speedUnit = "kmh";
    /// The HUD's circuit map: the whole lap, "full", or zoomed round the car, "local" (`hud.mapMode`)
    std::string mapMode = "full";
    /// Times the HUD's usual size (`hud.scale`)
    double hudScale = 1.0;
    /// The cars close by, round the player's in the middle of the screen (`hud.radar`)
    bool radar = true;
    /// Names over the other cars (`hud.showPlayerNames`)
    bool carNames = true;
    /// The gaps to those next in a race's order (`hud.splitGaps`)
    bool splitGaps = true;
    /// The bar beside the delta to the best lap (`hud.deltaBar`)
    bool deltaBar = true;
    /// What the last lap was like, once it is over, in practice (`hud.lapSummary`)
    bool lapSummary = true;
    /// How the tyres, the suspension and the air work (`hud.engineeringTelemetry`)
    bool suspensionCard = false;
    /// The trace of the pedals and the steering beside a wheel's force meter too (`hud.inputTrace`)
    bool inputTrace = false;
    /// The followed car's speed, gear, place and inputs in a replay (`hud.replayHud`)
    bool replayHud = true;
    /// Frames a second in the corner (`hud.showFps`)
    bool showFps = false;
    /// A tone just under the limiter, to change up at (`hud.shiftBeep`)
    bool shiftBeep = false;
    /// The mirror at the top of the screen: "auto", "always" or "off" (`hud.virtualMirror`)
    std::string virtualMirror = "auto";
    /// Which HUD it is (`hud.preset`, by the web's names); one that isn't here yet shows as Blade
    std::string hudLayout = "blade";
    /// Where its groups were moved to, for each layout (`hud.parts`)
    HudParts hudParts;
    /// The HUD's warnings: "full", or "compact", one slim line each (`hud.noticeSize`)
    std::string noticeSize = "full";
    /// The gaps of the HUD's order: to the car ahead ("interval": the Blade's are then to the player) or
    /// "leader"
    /// (`hud.towerGaps`)
    std::string towerGaps = "interval";
    /// Which of race control's notices show: "all", or "penalties", without what only informs
    /// (`hud.raceMessages`)
    std::string raceMessages = "all";
    /// A card for each of a race's events: a stop, a new leader, the fastest lap (`hud.raceEventCards`)
    bool raceCards = true;
    /// The show before a career's round (`hud.preRaceShow`)
    bool preRaceShow = true;
    /// The podium over the whole screen after a race (`hud.fullPodium`)
    bool fullPodium = true;
    /// A camera round the car while the grid waits for the lights (`hud.gtLike.startCamera`: the web has it
    /// with its GT-Like HUD only)
    bool startCamera = true;
    GtLikeSettings gtLike;
    AccLikeSettings accLike;
    TinyPedalSettings tinyPedal;
    /// The in-car menu closes by itself 3.5 s after the last press, where a press opened it
    /// (`hud.mfdAutoCollapse`)
    bool mfdFolds = false;
    /// The tab and sheet it last had open, "car", "pit" or "info", and "rel", "stnd", "tyre" or "radar"
    /// (`desktop.mfdTab`, `desktop.mfdSheet`: the web keeps them in the browser's storage)
    std::string mfdTab = "info";
    std::string mfdSheet = "rel";
    /// The page that the Racing line and Endurance layouts of the HUD last had open (kept there by the web
    /// too)
    std::string racingLinePage = "tyres";
    std::string endurancePage = "tyres";
    /// The plans for a stop (`desktop.pitPlans`: in the browser's storage too)
    PitPlans pitPlans = kUsualPitPlans;
    /// `tunerPresets`
    TunerPresets tunerPresets = usualTunerPresets();
    /// "low", "medium" or "high" (`graphics.quality`); the web's "ultra" needs its other renderer
    std::string quality = "high";
    /// Of the preset's own resolution, per side (`graphics.renderScale`)
    double renderScale = 1.0;
    /// Low at the resolution of the others (`graphics.sharpLow`)
    bool sharpLow = false;
    /// `graphics.sharpen`
    bool sharpen = false;
    /// Frames drawn a second at most: 30, 60, 90 or 120, or 0 for as many as the screen shows
    /// (`graphics.fpsCap`)
    double fpsCap = 0.0;
    /// The driver's suit and gloves show in the views from inside the car (`graphics.driverBody`)
    bool driverBody = false;
    /// The car's own mirrors show the road behind (`graphics.carMirrors`); none where the player leaves it to
    /// the quality (`carMirrorsOn`)
    std::optional<bool> carMirrors;
    /// The road's detail is blurred along the way at speed (`graphics.roadDetailBlur`)
    bool roadBlur = false;
    /// How many cars of a field are drawn, the nearest: "auto" (`usualMostCars`), "0" for all of them, "20",
    /// "12", "8" or "4" (`graphics.maxVisibleCars`, a number there)
    std::string mostCars = "auto";
    /// What others see of the player (`profile.name`), whether the program made it up (`generated`), and
    /// whether they were asked for one before a room (`desktop.nameAsked`)
    std::string driverName = "Driver";
    bool driverNameMadeUp = false;
    bool driverNameAsked = false;
    /// Where rooms are opened (`desktop.roomServer`): by default the web version's, with its owner's leave.
    /// As typed (`net::socketBase`); "" for none
    std::string roomServer = kRoomServer;
    /// A relay of the player's own for networks that let nobody through (`desktop.relay`): "turn:..." or ""
    std::string relay;
    std::string relayUser;
    std::string relayPassword;
    /// A room's code isn't shown (`desktop.hideRoomCode`)
    bool hideRoomCode = false;
    /// Where cars and circuits are downloaded from (`desktop.contentServer`): an http(s) address, no `/` at
    /// its end; the usual one for anything else
    std::string contentServer = kContentServer;
    /// Whether the game may ask it at all (`desktop.downloads`)
    bool downloads = true;
    /// The driver in the race's tables (`profile`): three capitals, and "#RRGGBB"
    std::string driverCode = "DRV";
    std::string driverColour = "#E10600";
    /// `cameraFeel`
    CameraFeel cameraFeel;
    /// When a drive starts: one of `timesOfDay()` (`conditions.timeOfDay`), and whether the player picked it
    /// (`timeOfDayChosen`). Until then a circuit with a time of its own, as for a night race, starts at that
    /// (`timeOfDayOn`).
    std::string timeOfDay = "midday";
    bool timeOfDayChosen = false;
    /// Hours that pass on the circuit for each real one; 0 for a time that stays (`conditions.timeScale`)
    double timeScale = 0.0;
    /// One of `kWeatherNames` (`conditions.weather`), and what dynamic weather follows (`conditions.seed`)
    std::string weather = "clear";
    double weatherSeed = 1.0;
    /// The player's own weather in place of that (`conditions.weatherNodes`), empty for none, and how long it takes
    /// (s, `conditions.weatherDurationS`)
    Forecast forecast;
    double forecastSeconds = kForecastSeconds;
    /// The rubber on the road, one of `kRubberStarts` (`conditions.surfacePreset`), and how fast that changes, 0 for not
    /// at all (`conditions.surfaceTimeScale`)
    std::string grip = "natural";
    double gripPace = 1.0;
    /// How strict tyres and rain are: "casual", "standard" or "full"
    std::string realism = "full";
    /// "c" or "f" (`ui.units.temperature`)
    std::string temperatureUnit = "c";
    /// "bar" or "psi" (`ui.units.pressure`): the garage's tyre pressures
    std::string pressureUnit = "bar";
    /// How many settings the screen shows, "simple" or "advanced" (`ui.detail`)
    std::string detail = "simple";
    /// "windowed" or "fullscreen" (`desktop.windowMode`): the desktop version's own, which the web leaves to the
    /// browser; its rules never read a `desktop` key, so the web version leaves it alone
    std::string windowMode = "windowed";
    /// "v3" or "v4" (`desktop.physics`): which physics the cars drive on, from the next drive. The desktop
    /// version's own: the web's pages are all on V4 now
    std::string physics = "v3";
    /// What drives (`desktop.activeDevice`): "auto", "keyboard", "controller" or "wheel". The desktop
    /// version's own again: the web's `device` says only what its pages speak of, and its wheel drives
    /// whenever it is plugged in
    std::string activeDevice = "auto";
    /// The car and circuit to drive (`desktop.car`, `desktop.track`): the web keeps them apart from its settings
    /// (`bugesera.vehicle`, `bugesera.track` in the browser's storage); none for the defaults
    std::optional<std::string> car;
    std::optional<std::string> track;
    /// The livery chosen for each car, by their ids (`desktop.carSkins`): the web's `librecorsa.carSkins`, which it
    /// too keeps apart from its settings
    std::map<std::string, std::string> carSkins;
    /// The mod packages switched off, by id (`desktop.modsOff`): the web's `librecorsa.mods.disabled`, kept
    /// apart too
    std::vector<std::string> modsOff;
    /// The player's own folder of mod packages (`desktop.modFolder`); none for the usual one
    std::optional<std::string> modFolder;
    /// Favourites and recents (`library`). Read as the web reads them, but for ids with ":" and "/" (a mod's
    /// `mod:author.name/id`), which the web's reader drops, so that its favourite mods are gone on the next start
    ContentLibrary library;

    bool operator==(const PlayerSettings&) const = default;
};

/// Three capitals of any text, filled up with the usual ones (the web's `sanitizeDriverCode`; letters with
/// accents have to come without them)
std::string driverCodeOf(std::string_view text);
/// "#RRGGBB" in capitals, or the usual colour (`sanitizeColor`)
std::string driverColourOf(std::string_view text);

/// A setting's value: a number, true or false, or a word
using SettingValue = std::variant<double, bool, std::string>;

/// The race that the settings ask for
/// @param carClass of the player's car (`ModCar::classId`), for its rules
RaceSetup raceSetup(const PlayerSettings& settings, std::string_view carClass = "road");

/// What one of the web's `SIM_REALISM_LEVELS` asks of a car
struct RealismLevel {
    Realism physics;
    /// Out of the garage on cold tyres and brakes, for a car that races without tyre blankets
    bool coldStarts = true;
};
RealismLevel realismOf(std::string_view level);

/// When a drive starts on a circuit (the web's `resolveTimeOfDay`)
/// @param circuits the circuit's own time of day, if it has one
std::string timeOfDayOn(const PlayerSettings& settings, const std::optional<std::string>& circuits);
/// Another time of day picked on that circuit (the web's `applyConditionsChoice`): the one it would start at
/// anyway goes back to following the circuits. No change for a name that is none, or the one shown.
PlayerSettings withTimeOfDay(const PlayerSettings& settings, const std::string& picked,
                             const std::optional<std::string>& circuits);

/// Whether the car's own mirrors are live: the player's choice, else not on Low
bool carMirrorsOn(const PlayerSettings& settings);

/// Each kept field by its place in the file, "wheel.ffbGain" or "ui.units.speed", and "camera" ("" for none)
std::vector<std::pair<std::string, SettingValue>> settingFields(const PlayerSettings& settings);

/// Sets a field by its place, by the reader's rules: a number clamped into its range, a word only one of its own. The
/// wheel's type as `withWheelType` sets it.
/// @returns false for no such field, or a value of another kind (nothing changes)
bool setSettingField(PlayerSettings& settings, const std::string& key, const SettingValue& value);

/// The settings in a file's text: the web's defaults for whatever is missing or not of its kind
PlayerSettings parsePlayerSettings(const std::string& text);

/// The web's driving views, those `camera` may name (`isDrivingCameraMode`)
bool isDrivingCameraMode(const std::string& mode);

/// A wheel set to `type` (the web's `wheelTypePatch`): the type's own dead zone and filter, and its rotation and
/// minimum force unless the player set others (anything but the current type's own)
WheelSettings withWheelType(const WheelSettings& wheel, const std::string& type);

/// The settings file
class SettingsFile {
public:
    explicit SettingsFile(std::filesystem::path path) : path_(std::move(path)) {}

    /// What it holds, the defaults where there is no file or it can't be read (no exception)
    PlayerSettings load();
    /// Writes them into the file, keeping its other fields. Whole or not at all: through a file beside it, then
    /// renamed. A file that wasn't JSON is first moved aside, to `settings.json.unreadable`.
    /// @throws std::runtime_error when it can't be written
    void save(const PlayerSettings& settings);

    const std::filesystem::path& path() const { return path_; }
    /// What went wrong on the last load, if anything (to tell the player)
    const std::string& problem() const { return problem_; }
    /// The player hasn't been given a name of their own yet, nor kept the usual one (`makeUpDriver`)
    bool nameless() const { return nameless_; }

private:
    std::filesystem::path path_;
    bool nameless_ = false;
    std::string problem_;
};

} // namespace lcd
