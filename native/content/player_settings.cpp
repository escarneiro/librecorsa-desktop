#include "content/player_settings.hpp"

#include "content/driver_name.hpp"
#include "content/json_numbers.hpp"
#include "content/locale_text.hpp"
#include "content/mod_manifest.hpp"
#include "core/jsmath.hpp"
#include "sim/day_clock.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace lcd {

namespace {

using Json = nlohmann::ordered_json;

/// The web's `CameraMode`s (types/f1.ts) but "free", which is never saved
constexpr std::array kWebsViews{"chase_close",      "chase",   "chase_far", "chase_low", "tv_pod",
                                "cockpit_shoulder", "cockpit", "dash",      "nose",      "helicopter",
                                "tv_side"};

/// The web's views and the port's own
bool isCameraKept(const std::string& mode) {
    return mode == "hood" || isDrivingCameraMode(mode);
}

/// Not a document of fields: null, a number, a list... (`isObj`)
bool isObject(const Json& v) { return v.is_object(); }

const Json* field(const Json& object, const char* key) {
    if (!isObject(object))
        return nullptr;
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

/// A field's place in the document, from the top
using Path = std::initializer_list<const char*>;

const Json* at(const Json& doc, Path path) {
    const Json* here = &doc;
    for (const char* key : path)
        if (here = field(*here, key); here == nullptr)
            return nullptr;
    return here;
}

/// The member `key` of `object` as an object, made one if it is missing or something else
Json& objectAt(Json& object, const char* key) {
    Json& member = object[key];
    if (!member.is_object())
        member = Json::object();
    return member;
}

/// Where a field is written: its parents made objects on the way
Json& placeOf(Json& doc, Path path) {
    Json* here = &doc;
    const char* const* key = path.begin();
    for (; key + 1 != path.end(); ++key)
        here = &objectAt(*here, *key);
    return (*here)[*key];
}

/// An id `parseIdList` keeps: printable, at most 64 characters of `[\w.-]`, and here ":" and "/" too
bool isLibraryId(const std::string& id) {
    return !id.empty() && id.size() <= 64 && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
               c == '-' || c == ':' || c == '/';
    });
}

/// A car's or livery's id as the web keeps them (car-skins.ts): the game's own, or a mod's
bool isCarOrSkinId(const std::string& id) {
    const bool own = !id.empty() && id.size() <= 60 && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
    return own || isModContentId(id);
}

bool isWholeWithin(double x, double lo, double hi) {
    return x >= lo && x <= hi && x == std::floor(x);
}

/// The web's HUD layouts, by its names
constexpr std::initializer_list<const char*> kHudLayouts{
    "blade",  "trackside", "pit-wall",  "endurance",  "racing-line", "bare",  "touring", "formula",
    "gt-sim", "tinypedal", "irdashies", "racevision", "h2h",         "retro", "blocks",  "grand-prix"};

/// Every field this program keeps, each with the web's rule: `number` clamps a finite number into its range,
/// `rounded` to a whole one too, `whole` takes only whole ones in the range, `boolean` takes true or false,
/// `choice` one of its words, `oneOf` one of its numbers, `autoOr` "auto" or one of its numbers (kept as a
/// word); anything else, or nothing, leaves the default. `text` is whatever its function makes of a text
std::string plainText(std::string_view text) {
    // Not through the middle of a character, which a file can't keep
    std::size_t end = std::min<std::size_t>(text.size(), 256);
    while (end > 0 && end < text.size() && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
        end--;
    std::string out(text.substr(0, end));
    std::erase_if(out, [](char c) { return static_cast<unsigned char>(c) < ' ' || c == 0x7f; });
    return out;
}

/// The web version's for none
std::string serverOf(std::string_view text) {
    std::string out = plainText(text);
    std::erase(out, ' ');
    return out.empty() ? kRoomServer : out;
}

/// An http(s) address as typed or pasted, without a `/` at its end; else the usual one
std::string contentServerOf(std::string_view text) {
    std::string out = plainText(text);
    std::erase(out, ' ');
    while (out.ends_with('/'))
        out.pop_back();
    const bool web =
        (out.starts_with("https://") && out.size() > 8) || (out.starts_with("http://") && out.size() > 7);
    return web ? out : kContentServer;
}

/// "turn:" or "turns:" and an address, else nothing
std::string relayOf(std::string_view text) {
    const std::string kept = plainText(text);
    return kept.starts_with("turn:") || kept.starts_with("turns:") ? kept : std::string();
}

template <class Visit> void eachField(PlayerSettings& s, Visit&& visit) {
    visit.wholeOrNone({"cockpitFovDeg"}, s.cockpitFieldOfView, kNarrowestView, kWidestView);
    visit.seats({"cameraNudges"}, s.seats);
    visit.choice({"hud", "headMovement"}, s.headMovement, {"natural", "static"});
    visit.boolean({"hud", "helmetCam"}, s.helmetCamera);
    visit.number({"hud", "helmetCamStrength"}, s.helmetStrength, 0.1, 1.5);
    visit.choice({"assistPreset"}, s.assistPreset, {"pro", "semi_pro", "assisted"});
    visit.choice({"practiceDamage"}, s.practiceDamage, {"off", "reduced", "full"});
    RacePlan& race = s.race;
    visit.choice({"race", "length"}, race.length, {"laps", "time"});
    visit.rounded({"race", "laps"}, race.laps, 1.0, RaceSetup::kMostLaps);
    visit.whole({"race", "minutes"}, race.minutes, 5.0, 90.0);
    visit.rounded({"race", "opponents"}, race.opponents, 1.0, RaceSetup::kMostOpponents);
    visit.choice({"race", "grid"}, race.grid, {"back", "middle", "front", "random"});
    visit.choice({"race", "aiGrid"}, race.aiGrid, {"pace", "qualifying", "reversed"});
    visit.oneOf({"race", "qualifying"}, race.qualifying, {0.0, 5.0, 10.0, 15.0});
    visit.choice({"race", "damage"}, race.damage, {"off", "reduced", "full"});
    visit.choice({"race", "aggression"}, race.aggression, {"clean", "normal", "hard"});
    visit.choice({"race", "startMode"}, race.start, {"auto", "standing", "rolling"});
    visit.choice({"race", "launch"}, race.launch, {"assisted", "manual"});
    visit.choice({"race", "rulePreset"}, race.rulePreset, {"auto", "open_wheel", "endurance_sprint"});
    visit.choice({"race", "trackLimits"}, race.trackLimits, {"auto", "off"});
    visit.rounded({"race", "pitStops"}, race.pitStops, 0.0, RaceSetup::kMostStops);
    visit.boolean({"race", "fuelUse"}, race.fuelUse);
    visit.rounded({"aiSkill"}, s.aiSkill, 0.0, 100.0);
    visit.boolean({"gamepadAssist"}, s.gamepadAssist);
    visit.boolean({"autoGearbox"}, s.autoGearbox);
    visit.boolean({"autoClutch"}, s.autoClutch);
    visit.boolean({"autoOvertake"}, s.autoOvertake);
    visit.choice({"padSensitivity"}, s.padSensitivity, {"smooth", "default", "sharp"});

    visit.boolean({"pitGuide"}, s.pitGuide);
    visit.boolean({"racingLine"}, s.racingLine);
    visit.boolean({"ghost"}, s.ghost);
    RacingLineSettings& line = s.line;
    visit.choice({"racingLineStyle", "shows"}, line.shows, {"full", "zones"});
    visit.boolean({"racingLineStyle", "followsGrip"}, line.followsGrip);
    visit.choice({"racingLineStyle", "length"}, line.length, {"short", "medium", "long", "lap"});
    visit.number({"racingLineStyle", "opacity"}, line.opacity, 0.25, 1.0);
    visit.choice({"racingLineStyle", "colour"}, line.colour, {"braking", "single"});
    visit.choice({"racingLineStyle", "shape"}, line.shape, {"dashes", "chevrons", "ribbon"});
    visit.choice({"racingLineStyle", "warning"}, line.warning, {"early", "normal", "late"});
    visit.boolean({"racingLineStyle", "edges"}, line.edges);
    visit.choice({"racingLineStyle", "edgeColour"}, line.edgeColour, {"white", "braking"});

    const auto assist = [&visit](const char* group, AssistSliders& a) {
        visit.number({group, "selfSteerStrength"}, a.selfSteerStrength, 0.0, 1.0);
        visit.number({group, "dampingStrength"}, a.dampingStrength, 0.0, 1.0);
        visit.number({group, "speedSensitivity"}, a.speedSensitivity, 0.0, 1.0);
        visit.number({group, "slipLimitMargin"}, a.slipLimitMargin, -0.25, 0.03);
        visit.number({group, "maxSelfSteerAngleDeg"}, a.maxSelfSteerAngleDeg, 5.0, 30.0);
    };
    visit.keys(s.keys);
    visit.keyNames({"desktop", "keyNames"}, s.keyNames);
    visit.padButtons({"padButtons"}, s.padButtons);
    KeyboardSettings& k = s.keyboard;
    visit.number({"keyboardTuning", "throttleRiseS"}, k.throttleRiseS, 0.0, 1.0);
    visit.number({"keyboardTuning", "brakeRiseS"}, k.brakeRiseS, 0.0, 1.0);
    visit.number({"keyboardTuning", "steerRiseS"}, k.steerRiseS, 0.05, 1.0);
    visit.number({"keyboardTuning", "steerReturnS"}, k.steerReturnS, 0.05, 1.0);
    visit.number({"keyboardTuning", "steerSensitivity"}, k.steerSensitivity, 0.5, 1.5);
    visit.number({"keyboardTuning", "halfThrottle"}, k.halfThrottle, 0.2, 0.9);
    visit.number({"keyboardTuning", "halfBrake"}, k.halfBrake, 0.2, 0.9);
    visit.boolean({"keyboardTuning", "exitAssist"}, k.exitAssist);
    visit.boolean({"keyboardTuning", "brakeAssist"}, k.brakeAssist);
    visit.number({"keyboardTuning", "pedalAssistStrength"}, k.pedalAssistStrength, 0.0, 1.0);
    assist("keyboardTuning", k.assist);

    PadSettings& p = s.pad;
    visit.number({"padTuning", "steeringRate"}, p.steeringRate, 0.1, 1.5);
    visit.number({"padTuning", "deadzone"}, p.deadzone, 0.0, 0.3);
    visit.number({"padTuning", "outerDeadzone"}, p.outerDeadzone, 0.0, 0.3);
    visit.number({"padTuning", "linearity"}, p.linearity, 0.5, 3.0);
    visit.number({"padTuning", "throttleGamma"}, p.throttleGamma, 0.5, 3.0);
    visit.number({"padTuning", "brakeGamma"}, p.brakeGamma, 0.5, 3.0);
    visit.number({"padTuning", "stickPedalDeadzone"}, p.stickPedalDeadzone, 0.0, 0.3);
    visit.steerStick(p);
    visit.boolean({"padTuning", "freeLook"}, p.freeLook);
    visit.number({"padTuning", "freeLookRange"}, p.freeLookRange, 0.5, 1.5);
    visit.boolean({"padTuning", "freeLookInvertY"}, p.freeLookInvertY);
    assist("padTuning", p.assist);

    WheelSettings& w = s.wheel;
    visit.wheelType(w);
    visit.number({"wheel", "rotationDeg"}, w.rotationDeg, 180.0, 2520.0);
    visit.number({"wheel", "brakeGamma"}, w.brakeGamma, 0.5, 3.0);
    visit.number({"wheel", "steerDeadzone"}, w.steerDeadzone, 0.0, 0.2);
    visit.number({"wheel", "steerSmoothingS"}, w.steerSmoothingS, 0.0, 0.2);
    visit.boolean({"wheel", "ffbEnabled"}, w.ffbEnabled);
    visit.number({"wheel", "ffbGain"}, w.ffbGain, 0.0, 2.0);
    visit.number({"wheel", "ffbMinForce"}, w.ffbMinForce, 0.0, 0.2);
    visit.number({"wheel", "ffbCurve"}, w.ffbCurve, 0.5, 2.0);
    visit.number({"wheel", "ffbKerb"}, w.ffbKerb, 0.0, 1.0);
    visit.number({"wheel", "ffbAbs"}, w.ffbAbs, 0.0, 1.0);
    visit.number({"wheel", "ffbSlip"}, w.ffbSlip, 0.0, 1.0);
    visit.number({"wheel", "ffbShift"}, w.ffbShift, 0.0, 1.0);
    visit.boolean({"wheel", "ffbInvert"}, w.ffbInvert);
    visit.number({"wheel", "ffbDamping"}, w.ffbDamping, 0.0, 1.0);
    visit.number({"wheel", "ffbFilterS"}, w.ffbFilterS, 0.0, 0.05);
    visit.number({"wheel", "ffbDownforceComp"}, w.ffbDownforceComp, 0.0, 1.0);
    visit.boolean({"wheel", "ffbCollisionGuard"}, w.ffbCollisionGuard);
    visit.boolean({"wheel", "telemetryOut"}, w.telemetryOut);
    visit.port({"wheel", "telemetryPort"}, w.telemetryPort);
    visit.carForces({"wheel", "ffbPerCar"}, w.carForces);
    visit.wheelButtons({"desktop", "wheelButtons"}, w.buttons);
    visit.wheelRim({"desktop", "wheelSteer"}, w.axes.steer);
    visit.wheelAxis({"desktop", "wheelThrottle"}, w.axes.throttle);
    visit.wheelAxis({"desktop", "wheelBrake"}, w.axes.brake);
    visit.wheelAxis({"desktop", "wheelClutch"}, w.axes.clutch);
    visit.wheelAxis({"desktop", "wheelHandbrake"}, w.axes.handbrake);

    visit.number({"audio", "volume"}, s.audio.volume, 0.0, 1.0);
    visit.number({"audio", "kerbs"}, s.audio.kerbs, 0.0, 1.5);
    visit.boolean({"audio", "muted"}, s.audio.muted);
    visit.boolean({"audio", "uiSound"}, s.audio.uiSound);
    visit.choice({"audio", "uiSoundSet"}, s.audio.uiSoundSet, {"felt", "desk", "marimba"});
    visit.number({"audio", "uiSoundVolume"}, s.audio.uiSoundVolume, 0.0, 1.0);
    visit.boolean({"audio", "spotter"}, s.audio.spotter);
    visit.number({"audio", "spotterVolume"}, s.audio.spotterVolume, 0.0, 1.0);
    visit.choice({"audio", "spotterVoice"}, s.audio.spotterVoice, {"jim", "clare", "geoffrey"});
    visit.boolean({"audio", "spotterRadio"}, s.audio.spotterRadio);
    visit.number({"audio", "menuMusic"}, s.audio.menuMusic, 0.0, 1.0);
    visit.number({"audio", "raceMusic"}, s.audio.raceMusic, 0.0, 1.0);
    visit.number({"audio", "replayMusic"}, s.audio.replayMusic, 0.0, 1.0);
    visit.boolean({"audio", "raceMusicOn"}, s.audio.raceMusicOn);
    visit.names({"audio", "musicOff"}, s.audio.musicOff);
    visit.boolean({"audio", "musicMuted"}, s.audio.musicMuted);
    visit.choice({"ui", "units", "speed"}, s.speedUnit, {"kmh", "mph"});
    visit.number({"hud", "scale"}, s.hudScale, 0.75, 1.5);
    visit.boolean({"hud", "radar"}, s.radar);
    visit.boolean({"hud", "showPlayerNames"}, s.carNames);
    visit.boolean({"hud", "splitGaps"}, s.splitGaps);
    visit.boolean({"hud", "deltaBar"}, s.deltaBar);
    visit.boolean({"hud", "lapSummary"}, s.lapSummary);
    visit.boolean({"hud", "engineeringTelemetry"}, s.suspensionCard);
    visit.boolean({"hud", "inputTrace"}, s.inputTrace);
    visit.boolean({"hud", "replayHud"}, s.replayHud);
    visit.boolean({"hud", "showFps"}, s.showFps);
    visit.boolean({"hud", "shiftBeep"}, s.shiftBeep);
    visit.choice({"hud", "mapMode"}, s.mapMode, {"full", "local"});
    visit.choice({"hud", "virtualMirror"}, s.virtualMirror, {"auto", "always", "off"});
    visit.choice({"hud", "preset"}, s.hudLayout, kHudLayouts);
    visit.hudParts({"hud", "parts"}, s.hudParts);
    visit.choice({"hud", "noticeSize"}, s.noticeSize, {"full", "compact"});
    visit.choice({"hud", "towerGaps"}, s.towerGaps, {"interval", "leader"});
    visit.choice({"hud", "raceMessages"}, s.raceMessages, {"all", "penalties"});
    visit.boolean({"hud", "raceEventCards"}, s.raceCards);
    visit.boolean({"hud", "preRaceShow"}, s.preRaceShow);
    visit.boolean({"hud", "fullPodium"}, s.fullPodium);
    visit.boolean({"hud", "gtLike", "startCamera"}, s.startCamera);
    visit.boolean({"hud", "gtLike", "order"}, s.gtLike.order);
    visit.boolean({"hud", "gtLike", "timer"}, s.gtLike.timer);
    visit.boolean({"hud", "gtLike", "chimes"}, s.gtLike.chimes);
    visit.boolean({"hud", "gtLike", "map"}, s.gtLike.map);
    visit.boolean({"hud", "gtLike", "lapList"}, s.gtLike.lapList);
    visit.boolean({"hud", "gtLike", "cluster"}, s.gtLike.cluster);
    visit.boolean({"hud", "gtLike", "pedals"}, s.gtLike.pedals);
    visit.boolean({"hud", "gtLike", "tyres"}, s.gtLike.tyres);
    visit.boolean({"hud", "gtLike", "tyrePressure"}, s.gtLike.tyrePressure);
    visit.boolean({"hud", "gtLike", "aids"}, s.gtLike.aids);
    visit.boolean({"hud", "gtLike", "blindSpot"}, s.gtLike.blindSpot);
    visit.boolean({"hud", "gtLike", "mfdRadar"}, s.gtLike.mfdRadar);
    visit.boolean({"hud", "gtLike", "overtake"}, s.gtLike.overtake);
    visit.boolean({"hud", "gtLike", "countdown"}, s.gtLike.countdown);
    visit.boolean({"hud", "gtLike", "countdownBeeps"}, s.gtLike.countdownBeeps);
    visit.boolean({"hud", "gtLike", "pitPanel"}, s.gtLike.pitPanel);
    visit.boolean({"hud", "gtLike", "session"}, s.gtLike.session);
    visit.boolean({"hud", "gtLike", "brakeCue"}, s.gtLike.brakeCue);
    visit.choice({"hud", "gtLike", "revCounter"}, s.gtLike.revCounter, {"auto", "digital", "analog"});
    visit.choice({"hud", "gtLike", "damage"}, s.gtLike.damage, {"auto", "always", "off"});
    visit.boolean({"hud", "gtSim", "show", "timing"}, s.accLike.timing);
    visit.boolean({"hud", "gtSim", "show", "session"}, s.accLike.session);
    visit.boolean({"hud", "gtSim", "show", "banner"}, s.accLike.banner);
    visit.boolean({"hud", "gtSim", "show", "relative"}, s.accLike.relative);
    visit.boolean({"hud", "gtSim", "show", "radar"}, s.accLike.radar);
    visit.boolean({"hud", "gtSim", "show", "cluster"}, s.accLike.cluster);
    visit.boolean({"hud", "gtSim", "show", "tyres"}, s.accLike.tyres);
    visit.boolean({"hud", "gtSim", "show", "damage"}, s.accLike.damage);
    visit.boolean({"hud", "gtSim", "show", "pit"}, s.accLike.pit);
    visit.choice({"hud", "gtSim", "list"}, s.accLike.list, {"relative", "standings"});
    visit.choice({"hud", "gtSim", "radarSize"}, s.accLike.radarSize, {"small", "medium", "large"});
    visit.boolean({"hud", "tinyPedal", "show", "session"}, s.tinyPedal.session);
    visit.boolean({"hud", "tinyPedal", "show", "timing"}, s.tinyPedal.timing);
    visit.boolean({"hud", "tinyPedal", "show", "deltabest"}, s.tinyPedal.deltabest);
    visit.boolean({"hud", "tinyPedal", "show", "flag"}, s.tinyPedal.flag);
    visit.boolean({"hud", "tinyPedal", "show", "gear"}, s.tinyPedal.gear);
    visit.boolean({"hud", "tinyPedal", "show", "rpmLed"}, s.tinyPedal.rpmLed);
    visit.boolean({"hud", "tinyPedal", "show", "trailing"}, s.tinyPedal.trailing);
    visit.boolean({"hud", "tinyPedal", "show", "pedal"}, s.tinyPedal.pedal);
    visit.boolean({"hud", "tinyPedal", "show", "steeringWheel"}, s.tinyPedal.steeringWheel);
    visit.boolean({"hud", "tinyPedal", "show", "onboard"}, s.tinyPedal.onboard);
    visit.boolean({"hud", "tinyPedal", "show", "fuel"}, s.tinyPedal.fuel);
    visit.boolean({"hud", "tinyPedal", "show", "tyreTemp"}, s.tinyPedal.tyreTemp);
    visit.boolean({"hud", "tinyPedal", "show", "tyreWear"}, s.tinyPedal.tyreWear);
    visit.boolean({"hud", "tinyPedal", "show", "brakeTemp"}, s.tinyPedal.brakeTemp);
    visit.boolean({"hud", "tinyPedal", "show", "trackMap"}, s.tinyPedal.trackMap);
    visit.boolean({"hud", "tinyPedal", "show", "weather"}, s.tinyPedal.weather);
    visit.boolean({"hud", "tinyPedal", "show", "radar"}, s.tinyPedal.radar);
    visit.boolean({"hud", "tinyPedal", "show", "damage"}, s.tinyPedal.damage);
    visit.boolean({"hud", "tinyPedal", "show", "frictionCircle"}, s.tinyPedal.frictionCircle);
    visit.boolean({"hud", "tinyPedal", "show", "tyrePressure"}, s.tinyPedal.tyrePressure);
    visit.boolean({"hud", "tinyPedal", "show", "brakePressure"}, s.tinyPedal.brakePressure);
    visit.boolean({"hud", "tinyPedal", "show", "steeringMeter"}, s.tinyPedal.steeringMeter);
    visit.boolean({"hud", "tinyPedal", "show", "wheelTelemetry"}, s.tinyPedal.wheelTelemetry);
    visit.boolean({"hud", "tinyPedal", "show", "suspension"}, s.tinyPedal.suspension);
    visit.boolean({"hud", "tinyPedal", "show", "pitEstimate"}, s.tinyPedal.pitEstimate);
    visit.boolean({"hud", "tinyPedal", "show", "navigation"}, s.tinyPedal.navigation);
    visit.choice({"hud", "tinyPedal", "list"}, s.tinyPedal.list, {"relative", "standings", "both", "off"});
    visit.choice({"hud", "tinyPedal", "radarSize"}, s.tinyPedal.radarSize, {"small", "medium", "large"});
    visit.boolean({"hud", "mfdAutoCollapse"}, s.mfdFolds);
    visit.choice({"desktop", "mfdTab"}, s.mfdTab, {"car", "pit", "info"});
    visit.choice({"desktop", "mfdSheet"}, s.mfdSheet, {"rel", "stnd", "tyre", "radar"});
    visit.choice({"desktop", "racingLinePage"}, s.racingLinePage, {"tyres", "fuel", "car", "order"});
    visit.choice({"desktop", "endurancePage"}, s.endurancePage, {"tyres", "relative", "laps"});
    visit.pitPlans({"desktop", "pitPlans"}, s.pitPlans);
    visit.presets({"tunerPresets"}, s.tunerPresets);
    visit.choice({"graphics", "quality"}, s.quality, {"low", "medium", "high"});
    visit.number({"graphics", "renderScale"}, s.renderScale, 0.5, 1.5);
    visit.boolean({"graphics", "sharpLow"}, s.sharpLow);
    visit.boolean({"graphics", "sharpen"}, s.sharpen);
    visit.oneOf({"graphics", "fpsCap"}, s.fpsCap, {0.0, 30.0, 60.0, 90.0, 120.0});
    visit.boolean({"graphics", "driverBody"}, s.driverBody);
    visit.byPreset({"graphics", "carMirrors"}, s.carMirrors, s.quality != "low");
    visit.boolean({"graphics", "roadDetailBlur"}, s.roadBlur);
    visit.autoOr({"graphics", "maxVisibleCars"}, s.mostCars, {0, 20, 12, 8, 4});
    visit.text({"profile", "name"}, s.driverName, driverNameOf);
    visit.boolean({"profile", "generated"}, s.driverNameMadeUp);
    visit.boolean({"desktop", "nameAsked"}, s.driverNameAsked);
    visit.text({"desktop", "roomServer"}, s.roomServer, serverOf);
    visit.text({"desktop", "relay"}, s.relay, relayOf);
    visit.text({"desktop", "relayUser"}, s.relayUser, plainText);
    visit.text({"desktop", "relayPassword"}, s.relayPassword, plainText);
    visit.boolean({"desktop", "hideRoomCode"}, s.hideRoomCode);
    visit.text({"desktop", "contentServer"}, s.contentServer, contentServerOf);
    visit.boolean({"desktop", "downloads"}, s.downloads);
    visit.text({"profile", "code"}, s.driverCode, driverCodeOf);
    visit.text({"profile", "color"}, s.driverColour, driverColourOf);
    visit.number({"cameraFeel", "speedFov"}, s.cameraFeel.widening, 0.0, 1.0);
    visit.number({"cameraFeel", "vignette"}, s.cameraFeel.darkening, 0.0, 1.0);
    visit.number({"cameraFeel", "radialBlur"}, s.cameraFeel.blur, 0.0, 1.0);
    visit.number({"cameraFeel", "shake"}, s.cameraFeel.shake, 0.0, 1.0);
    visit.boolean({"cameraFeel", "outside"}, s.cameraFeel.outside);
    visit.choice({"conditions", "timeOfDay"}, s.timeOfDay,
                 {"dawn", "morning", "noon", "midday", "afternoon", "golden_hour", "dusk", "night"});
    visit.number({"conditions", "timeScale"}, s.timeScale, 0.0, 120.0);
    visit.choice({"conditions", "weather"}, s.weather,
                 {"clear", "overcast", "light_rain", "heavy_rain", "drying", "dynamic"});
    visit.number({"conditions", "seed"}, s.weatherSeed, 0.0, 1e6);
    visit.forecast({"conditions", "weatherNodes"}, s.forecast);
    visit.number({"conditions", "weatherDurationS"}, s.forecastSeconds, 300.0, 86400.0);
    visit.choice({"conditions", "surfacePreset"}, s.grip,
                 {"green", "light", "medium", "natural", "heavy", "saturated"});
    visit.oneOf({"conditions", "surfaceTimeScale"}, s.gripPace, {0.0, 0.5, 1.0, 2.0, 5.0});
    visit.choice({"realism"}, s.realism, {"casual", "standard", "full"});
    visit.boolean({"timeOfDayChosen"}, s.timeOfDayChosen);
    visit.choice({"ui", "units", "temperature"}, s.temperatureUnit, {"c", "f"});
    visit.choice({"ui", "units", "pressure"}, s.pressureUnit, {"bar", "psi"});
    visit.choice({"ui", "detail"}, s.detail, {"simple", "advanced"});
    visit.choice({"desktop", "windowMode"}, s.windowMode, {"windowed", "fullscreen"});
    visit.choice({"desktop", "physics"}, s.physics, {"v3", "v4"});
    visit.choice({"desktop", "activeDevice"}, s.activeDevice, {"auto", "keyboard", "controller", "wheel"});
    visit.id({"desktop", "car"}, s.car);
    visit.id({"desktop", "track"}, s.track);
    visit.carSkins({"desktop", "carSkins"}, s.carSkins);
    visit.modsOff({"desktop", "modsOff"}, s.modsOff);
    visit.path({"desktop", "modFolder"}, s.modFolder);
    visit.idList({"library", "favorites", "cars"}, s.library.favoriteCars, kLibraryFavoritesMost);
    visit.idList({"library", "favorites", "circuits"}, s.library.favoriteCircuits, kLibraryFavoritesMost);
    visit.idList({"library", "recent", "cars"}, s.library.recentCars, kLibraryRecentMost);
    visit.idList({"library", "recent", "circuits"}, s.library.recentCircuits, kLibraryRecentMost);
}

/// A seat's part of the file (the web's `parseNudge`), or one that isn't moved
SeatShift shiftIn(const Json* raw) {
    if (raw == nullptr || !raw->is_object())
        return {};
    const auto part = [raw](const char* key) {
        const Json* v = field(*raw, key);
        const double x = v && v->is_number() ? v->get<double>() : 0.0;
        return std::isfinite(x) ? x : 0.0;
    };
    return keptShift({.forwards = part("fwd"),
                      .up = part("up"),
                      .right = part("right"),
                      .tilt = part("tiltDeg"),
                      .wider = part("fovDeg")});
}

Json jsonOf(const SeatShift& shift) {
    return {{"fwd", shift.forwards},
            {"up", shift.up},
            {"right", shift.right},
            {"tiltDeg", shift.tilt},
            {"fovDeg", shift.wider}};
}

/// A whole number from 0 up to but not including `end` (the web's `index`)
std::optional<int> indexIn(const Json* v, int end) {
    if (v == nullptr || !v->is_number())
        return std::nullopt;
    const double x = v->get<double>();
    return x >= 0.0 && x < end && x == std::floor(x) ? std::optional(static_cast<int>(x)) : std::nullopt;
}

constexpr int kMostButtons = 128;
constexpr int kMostAxes = 64;
constexpr std::size_t kMostKeys = 4;

/// A pedal's place (the web's `parsePedalSource`): nothing for one that is none, and of that nothing for null
std::optional<std::optional<PedalSource>> pedalSourceIn(const Json* v) {
    if (v == nullptr)
        return std::nullopt;
    if (v->is_null())
        return std::optional<PedalSource>();
    const Json* kind = field(*v, "kind");
    if (kind == nullptr)
        return std::nullopt;
    if (*kind == "button") {
        if (const auto button = indexIn(field(*v, "button"), kMostAxes))
            return PedalSource{false, *button, 0};
    } else if (*kind == "axis") {
        const Json* sign = field(*v, "sign");
        const auto axis = indexIn(field(*v, "axis"), kMostAxes);
        if (axis && sign != nullptr && sign->is_number() && std::abs(sign->get<double>()) == 1.0)
            return PedalSource{true, *axis, sign->get<double>() < 0.0 ? -1 : 1};
    }
    return std::nullopt;
}

Json jsonOf(const std::optional<PedalSource>& source) {
    if (!source)
        return nullptr;
    if (source->axis)
        return {{"kind", "axis"}, {"axis", source->number}, {"sign", source->sign}};
    return {{"kind", "button"}, {"button", source->number}};
}

constexpr std::array<std::pair<const char*, PadPedal>, 3> kPedals{
    {{"throttle", PadPedal::Throttle}, {"brake", PadPedal::Brake}, {"clutch", PadPedal::Clutch}}};

/// The web's `parsePedalSources`
PedalSources pedalSourcesIn(const Json* v, bool steersRight) {
    PedalSources out = defaultPedals();
    if (v != nullptr && v->is_object())
        for (const auto& [name, pedal] : kPedals)
            // A throttle or a brake can't be nowhere
            if (const auto source = pedalSourceIn(field(*v, name));
                source && (*source || pedal == PadPedal::Clutch))
                out.of(pedal) = *source;
    // Steering on the left they stay as they were saved, even on that stick
    if (steersRight)
        out = pedalsOffSteeringStick(out, true);
    if (out.clutch && (out.clutch == out.throttle || out.clutch == out.brake))
        out.clutch.reset();
    return out;
}

std::string deviceIn(const Json& v) {
    const Json* device = field(v, "device");
    return device != nullptr && device->is_string() ? device->get<std::string>() : "";
}

std::optional<WheelButton> wheelButtonIn(const Json* v) {
    if (v == nullptr || deviceIn(*v).empty())
        return std::nullopt;
    if (const auto button = indexIn(field(*v, "button"), kMostButtons))
        return WheelButton{deviceIn(*v), *button, -1, 0};
    const auto hat = indexIn(field(*v, "hat"), kMostAxes);
    const auto direction = indexIn(field(*v, "direction"), 9);
    if (hat && direction && (*direction == 1 || *direction == 2 || *direction == 4 || *direction == 8))
        return WheelButton{deviceIn(*v), -1, *hat, *direction};
    return std::nullopt;
}

// The scales that a preset's TC and ABS levels are on now (`TC_SCALE`, `ABS_SCALE`)
constexpr double kTractionScale = 2.0;
constexpr double kAbsScale = 2.0;

/// One preset (the web's `sanitizeLiveTunerPresets`)
TunerPreset presetIn(const Json& raw, const TunerPreset& usual) {
    if (!raw.is_object())
        return usual;
    const auto text = [&raw](const char* key, const std::string& other, int most, bool capitals) {
        const Json* v = field(raw, key);
        return v && v->is_string() && !isBlank(v->get<std::string>())
                   ? shortened(v->get<std::string>(), most, capitals)
                   : other;
    };
    const auto number = [](const Json* v) { return v && v->is_number() ? v->get<double>() : NAN; };
    TunerPreset out;
    out.id = usual.id;
    out.name = text("name", usual.name, 20, false);
    out.shortLabel = text("shortLabel", usual.shortLabel, 4, true);
    const Json* patch = field(raw, "patch");
    if (patch != nullptr && patch->is_object()) {
        for (std::size_t i = 0; i < kNumberDials; i++)
            out.dials[i] = keptDial(static_cast<TunerDial>(i),
                                    number(field(*patch, std::string(kTunerDialNames[i]).c_str())));
        if (const Json* mode = field(*patch, "ersMode"); mode && mode->is_string())
            for (std::size_t i = 0; i < kEnergyModes; i++)
                if (shortened(mode->get<std::string>(), 8, true) == kEnergyModeNames[i])
                    out.dials[static_cast<std::size_t>(TunerDial::EnergyMode)] =
                        energyOnDial(static_cast<EnergyMode>(i));
        if (const double mode = number(field(*patch, "driveMode")); std::isfinite(mode))
            out.driveMode = js::round(clamp(mode, 0.0, 7.0));
    }
    // From before every car's levels were on one scale
    if (number(field(raw, "tcScale")) != kTractionScale)
        out.dials[static_cast<std::size_t>(TunerDial::TractionLevel)].reset();
    if (number(field(raw, "absScale")) != kAbsScale)
        out.dials[static_cast<std::size_t>(TunerDial::AbsLevel)].reset();
    if (out.dials == GarageTuner{} && !out.driveMode) {
        out.dials = usual.dials;
        out.driveMode = usual.driveMode;
    }
    return out;
}

Json jsonOf(const TunerPreset& preset) {
    Json patch = Json::object();
    for (std::size_t i = 0; i < kNumberDials; i++)
        if (preset.dials[i])
            patch[std::string(kTunerDialNames[i])] = *preset.dials[i];
    if (const auto& mode = preset.dials[static_cast<std::size_t>(TunerDial::EnergyMode)])
        patch["ersMode"] = kEnergyModeNames[static_cast<std::size_t>(energyAt(*mode))];
    if (preset.driveMode)
        patch["driveMode"] = *preset.driveMode;
    return {{"id", preset.id}, {"name", preset.name},       {"shortLabel", preset.shortLabel},
            {"patch", patch},  {"tcScale", kTractionScale}, {"absScale", kAbsScale}};
}

/// A moment of a forecast, with the usual for what it doesn't say (the web's `sanitizeWeatherNode`)
ForecastNode forecastNodeIn(const Json& raw) {
    ForecastNode out;
    if (const Json* sky = field(raw, "sky"); sky && sky->is_string())
        out.sky = skyCoverOf(sky->get<std::string>()).value_or(0);
    const auto number = [&raw](const char* key, double other) {
        const Json* v = field(raw, key);
        const double x = v && v->is_number() ? v->get<double>() : NAN;
        return std::isfinite(x) ? x : other;
    };
    out.rainChance = clamp(js::round(number("rainChance", kSkyCovers[out.sky].rainChance)), 0.0, 100.0);
    out.air = clamp(number("temperatureC", out.air), -5.0, 50.0);
    out.humidity = clamp(js::round(number("humidityPct", kSkyCovers[out.sky].humidity)), 0.0, 100.0);
    out.wind = clamp(number("windSpeedKmh", out.wind), 0.0, 100.0);
    const double from = std::fmod(js::round(number("windDirectionOctant", out.windFrom)), 8.0);
    out.windFrom = static_cast<int>(from < 0.0 ? from + 8.0 : from);
    return out;
}

/// Reads each field from a document, as `parsePlayerSettings` does
struct Reader {
    const Json& doc;

    void number(Path path, double& value, double lo, double hi) const {
        // isNum: a finite number; JSON.parse makes every number a double
        if (const Json* v = at(doc, path); v && v->is_number()) {
            const double x = v->get<double>();
            if (std::isfinite(x))
                value = std::min(hi, std::max(lo, x));
        }
    }
    void rounded(Path path, double& value, double lo, double hi) const {
        number(path, value, lo, hi);
        value = js::round(value);
    }
    /// The telemetry's port: 20777, the default once, is the F1 games' port, so a saved one moves to the
    /// default
    void port(Path path, double& value) const {
        if (const Json* v = at(doc, path); v && v->is_number() && v->get<double>() == 20777.0)
            return;
        rounded(path, value, 1024.0, 65535.0);
    }
    void whole(Path path, double& value, double lo, double hi) const {
        if (const Json* v = at(doc, path); v && v->is_number())
            if (const double x = v->get<double>(); isWholeWithin(x, lo, hi))
                value = x;
    }
    void wholeOrNone(Path path, std::optional<double>& value, double lo, double hi) const {
        const Json* v = at(doc, path);
        const double x = v && v->is_number() ? v->get<double>() : NAN;
        value = std::isfinite(x) ? std::optional(js::round(clamp(x, lo, hi))) : std::nullopt;
    }
    void seats(Path path, std::map<std::string, CarSeat>& seats) const {
        seats.clear();
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_object())
            return;
        for (const auto& [car, views] : v->items()) {
            if (!views.is_object())
                continue;
            const CarSeat seat{shiftIn(field(views, "cockpit")), shiftIn(field(views, "dash"))};
            if (seat != CarSeat{})
                seats[car] = seat;
        }
    }
    void boolean(Path path, bool& value) const {
        if (const Json* v = at(doc, path); v && v->is_boolean())
            value = v->get<bool>();
    }
    void byPreset(Path path, std::optional<bool>& value, bool) const {
        const Json* v = at(doc, path);
        value = v && v->is_boolean() ? std::optional(v->get<bool>()) : std::nullopt;
    }
    void choice(Path path, std::string& value, std::initializer_list<const char*> words) const {
        if (const Json* v = at(doc, path); v && v->is_string())
            for (const char* word : words)
                if (*v == word)
                    value = word;
    }
    void oneOf(Path path, double& value, std::initializer_list<double> numbers) const {
        if (const Json* v = at(doc, path); v && v->is_number())
            for (const double number : numbers)
                if (v->get<double>() == number)
                    value = number;
    }
    void autoOr(Path path, std::string& value, std::initializer_list<int> numbers) const {
        const Json* v = at(doc, path);
        if (v == nullptr)
            return;
        if (*v == "auto")
            value = "auto";
        for (const int number : numbers)
            if (v->is_number() && v->get<double>() == number)
                value = std::to_string(number);
    }
    void text(Path path, std::string& value, std::string (*kept)(std::string_view)) const {
        if (const Json* v = at(doc, path); v && v->is_string())
            value = kept(v->get<std::string>());
    }
    /// The web's `parseIdList`, under `parseLibrary`'s rule that a group that isn't an object reads as empty
    void idList(Path path, std::vector<std::string>& list, std::size_t most) const {
        list.clear();
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_array())
            return;
        for (const Json& id : *v) {
            if (list.size() >= most)
                break;
            if (!id.is_string() || !isLibraryId(id.get<std::string>()) || std::ranges::find(list, id.get<std::string>()) != list.end())
                continue;
            list.push_back(id.get<std::string>());
        }
    }
    /// A content id, by the library's rule
    void id(Path path, std::optional<std::string>& value) const {
        if (const Json* v = at(doc, path); v && v->is_string() && isLibraryId(v->get<std::string>()))
            value = v->get<std::string>();
    }
    void modsOff(Path path, std::vector<std::string>& ids) const { idList(path, ids, kModsOffMost); }
    /// Files' names among them, so in any letters
    void names(Path path, std::vector<std::string>& list) const {
        list.clear();
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_array())
            return;
        for (const Json& name : *v)
            if (name.is_string() && !name.get<std::string>().empty() && list.size() < kModsOffMost &&
                std::ranges::find(list, name.get<std::string>()) == list.end())
                list.push_back(name.get<std::string>());
    }
    void path(Path path, std::optional<std::string>& value) const {
        if (const Json* v = at(doc, path); v && v->is_string() && !v->get<std::string>().empty())
            value = v->get<std::string>();
    }
    void carSkins(Path path, std::map<std::string, std::string>& skins) const {
        skins.clear();
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_object())
            return;
        for (const auto& [car, skin] : v->items())
            if (skin.is_string() && isCarOrSkinId(car) && isCarOrSkinId(skin.get<std::string>()))
                skins[car] = skin.get<std::string>();
    }
    /// The web's `parseKeys`: the player's own first; an action the file doesn't have gets its usual keys,
    /// but for those the player uses for something else
    void keys(KeyBindings& keys) const {
        std::array<bool, kKeyActions> saved{};
        std::vector<std::string> claimed;
        const Json* web = at(doc, {"keys"});
        const Json* own = at(doc, {"desktop", "keys"});
        for (std::size_t i = 0; i < kKeyActions; i++) {
            const Json* from = i < kWebKeyActions ? web : own;
            const Json* codes = from ? field(*from, idOf(static_cast<KeyAction>(i))) : nullptr;
            if (codes == nullptr || !codes->is_array())
                continue;
            keys[i].clear();
            for (const Json& code : *codes)
                if (keys[i].size() < kMostKeys && code.is_string() && !isReservedKey(code.get<std::string>()))
                    keys[i].push_back(code.get<std::string>());
            claimed.insert(claimed.end(), keys[i].begin(), keys[i].end());
            saved[i] = true;
        }
        const bool before = web != nullptr && web->is_object();
        for (std::size_t i = 0; i < kKeyActions; i++) {
            if (saved[i])
                continue;
            // Before they were bindings the MFD's dials had these keys, shared or not
            const char* dial = originalDialKey(static_cast<KeyAction>(i));
            if (dial != nullptr && before)
                keys[i] = {dial};
            else
                std::erase_if(keys[i], [&](const std::string& code) {
                    return std::ranges::find(claimed, code) != claimed.end();
                });
        }
    }
    void keyNames(Path path, std::map<std::string, std::string>& names) const {
        names.clear();
        if (const Json* v = at(doc, path); v && v->is_object())
            for (const auto& [code, name] : v->items())
                if (name.is_string() && !name.get<std::string>().empty() &&
                    name.get<std::string>().size() <= 8)
                    names[code] = name.get<std::string>();
    }
    /// The web's `parsePadButtons`: a file's map was made from its "bumper" layout, so what it lacks is that
    /// one's
    void padButtons(Path path, PadButtons& buttons) const {
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_object())
            return;
        buttons = bumperButtons();
        std::array<bool, kPadActions> saved{};
        std::array<bool, kMostAxes> claimed{};
        for (std::size_t i = 0; i < kPadActions; i++) {
            const Json* button = field(*v, idOf(static_cast<PadAction>(i)));
            const std::optional<int> number = indexIn(button, kMostAxes);
            if (button == nullptr || (!button->is_null() && !number))
                continue;
            buttons[i] = number;
            saved[i] = true;
            if (number)
                claimed[static_cast<std::size_t>(*number)] = true;
        }
        for (std::size_t i = 0; i < kPadActions; i++)
            if (!saved[i] && buttons[i] && claimed[static_cast<std::size_t>(*buttons[i])])
                buttons[i].reset();
        buttons = withoutRetired(buttons);
    }
    void steerStick(PadSettings& pad) const {
        choice({"padTuning", "steerStick"}, pad.steerStick, {"left", "right"});
        pad.pedals = pedalSourcesIn(at(doc, {"padTuning", "pedalSources"}), pad.steerStick == "right");
    }
    void carForces(Path path, std::map<std::string, CarForce>& forces) const {
        forces.clear();
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_object())
            return;
        const auto numberIn = [](const Json& own, const char* key) {
            const Json* x = field(own, key);
            return x && x->is_number() ? x->get<double>() : NAN;
        };
        for (const auto& [car, own] : v->items()) {
            const double gain = numberIn(own, "gain");
            const double least = numberIn(own, "minForce");
            if (std::isfinite(gain) && std::isfinite(least))
                forces[car] = {clamp(gain, 0.0, 2.0), clamp(least, 0.0, 0.2)};
        }
    }
    void wheelButtons(Path path, WheelButtons& buttons) const {
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_object())
            return;
        for (std::size_t i = 0; i < kPadActions; i++)
            buttons[i] = wheelButtonIn(field(*v, idOf(static_cast<PadAction>(i))));
    }
    void wheelAxis(Path path, std::optional<WheelAxis>& axis) const {
        axis.reset();
        const Json* v = at(doc, path);
        if (v == nullptr || deviceIn(*v).empty())
            return;
        const auto end = [v](const char* key) {
            const Json* x = field(*v, key);
            return x && x->is_number() ? x->get<double>() : NAN;
        };
        const auto number = indexIn(field(*v, "axis"), kMostAxes);
        if (number && std::isfinite(end("idle")) && std::isfinite(end("full")))
            axis = WheelAxis{deviceIn(*v), *number, clamp(end("idle"), -1.0, 1.0),
                             clamp(end("full"), -1.0, 1.0)};
    }
    void wheelRim(Path path, std::optional<WheelRim>& rim) const {
        rim.reset();
        const Json* v = at(doc, path);
        if (v == nullptr || deviceIn(*v).empty())
            return;
        const auto number = indexIn(field(*v, "axis"), kMostAxes);
        const Json* center = field(*v, "center");
        const Json* invert = field(*v, "invert");
        if (number && center && center->is_number() && std::isfinite(center->get<double>()))
            rim = WheelRim{deviceIn(*v), *number, clamp(center->get<double>(), -1.0, 1.0),
                           invert && invert->is_boolean() && invert->get<bool>()};
    }
    void pitPlans(Path path, PitPlans& plans) const {
        const Json* v = at(doc, path);
        for (std::size_t i = 0; i < kPitPlans; i++) {
            plans[i] = kUsualPitPlans[i];
            if (!v || !v->is_array() || i >= v->size() || !(*v)[i].is_object())
                continue;
            const Json& plan = (*v)[i];
            const auto compound = plan.find("compound");
            const auto repair = plan.find("repair");
            if (compound != plan.end() && compound->is_string())
                if (const auto slot = std::ranges::find(kCompoundSlotNames, compound->get<std::string>());
                    slot != kCompoundSlotNames.end())
                    plans[i].compound = static_cast<CompoundSlot>(slot - kCompoundSlotNames.begin());
            plans[i].repair = repair != plan.end() && repair->is_boolean() && repair->get<bool>();
        }
    }
    void forecast(Path path, Forecast& nodes) const {
        const Json* v = at(doc, path);
        nodes.clear();
        if (!v || !v->is_array() || v->size() > kMostForecastNodes)
            return;
        for (const Json& node : *v)
            if (node.is_object() || node.is_array())
                nodes.push_back(forecastNodeIn(node));
        if (nodes.size() < 2)
            nodes.clear();
    }
    void hudParts(Path path, HudParts& parts) const {
        parts.clear();
        const Json* v = at(doc, path);
        if (v == nullptr || !v->is_object())
            return;
        for (const auto& [layout, saved] : v->items()) {
            if (!isHudLayoutKey(layout) || !saved.is_object())
                continue;
            HudLayoutParts kept;
            for (const auto& [id, raw] : saved.items()) {
                if (!isHudPart(id) || !raw.is_object())
                    continue;
                const auto number = [&raw](const char* key) {
                    const Json* n = field(raw, key);
                    return n && n->is_number() ? n->get<double>() : NAN;
                };
                const Json* hidden = field(raw, "hidden");
                if (const auto part = keptHudPart({number("x"), number("y"), number("scale"),
                                                   hidden && hidden->is_boolean() && hidden->get<bool>()}))
                    kept.emplace(id, *part);
            }
            if (!kept.empty())
                parts.emplace(layout, std::move(kept));
        }
    }
    void presets(Path path, TunerPresets& presets) const {
        const Json* v = at(doc, path);
        for (std::size_t i = 0; i < kTunerPresets; i++)
            presets[i] = v && v->is_array() && i < v->size() ? presetIn((*v)[i], usualTunerPresets()[i])
                                                             : usualTunerPresets()[i];
    }
    void wheelType(WheelSettings& wheel) const {
        std::string type;
        choice({"wheel", "type"}, type, {"direct_drive", "belt_gear"});
        if (!type.empty()) {
            wheel.type = type;
            wheel.typeChosen = true;
        }
    }
};

/// Writes each field into a document, keeping the rest of it
struct Writer {
    Json& doc;

    void number(Path path, const double& value, double, double) const { placeOf(doc, path) = value; }
    void rounded(Path path, const double& value, double, double) const { placeOf(doc, path) = value; }
    void port(Path path, const double& value) const { placeOf(doc, path) = value; }
    void whole(Path path, const double& value, double, double) const { placeOf(doc, path) = value; }
    void wholeOrNone(Path path, const std::optional<double>& value, double, double) const {
        placeOf(doc, path) = value ? Json(*value) : Json(nullptr);
    }
    void seats(Path path, const std::map<std::string, CarSeat>& seats) const {
        Json out = Json::object();
        for (const auto& [car, seat] : seats) {
            if (seat.cockpit != SeatShift{})
                out[car]["cockpit"] = jsonOf(seat.cockpit);
            if (seat.dash != SeatShift{})
                out[car]["dash"] = jsonOf(seat.dash);
        }
        placeOf(doc, path) = out;
    }
    void boolean(Path path, const bool& value) const { placeOf(doc, path) = value; }
    void byPreset(Path path, const std::optional<bool>& value, bool) const {
        placeOf(doc, path) = value ? Json(*value) : Json(nullptr);
    }
    void choice(Path path, const std::string& value, std::initializer_list<const char*>) const {
        placeOf(doc, path) = value;
    }
    void oneOf(Path path, const double& value, std::initializer_list<double>) const {
        placeOf(doc, path) = value;
    }
    void autoOr(Path path, const std::string& value, std::initializer_list<int>) const {
        placeOf(doc, path) = value == "auto" ? Json(value) : Json(std::stoi(value));
    }
    void text(Path path, const std::string& value, std::string (*)(std::string_view)) const {
        placeOf(doc, path) = value;
    }
    void idList(Path path, const std::vector<std::string>& list, std::size_t) const { placeOf(doc, path) = list; }
    void id(Path path, const std::optional<std::string>& value) const {
        if (value)
            placeOf(doc, path) = *value;
    }
    void names(Path path, const std::vector<std::string>& list) const { placeOf(doc, path) = list; }
    void modsOff(Path path, const std::vector<std::string>& ids) const {
        if (!ids.empty() || at(doc, path) != nullptr)
            placeOf(doc, path) = ids;
    }
    void path(Path path, const std::optional<std::string>& value) const {
        if (value || at(doc, path) != nullptr)
            placeOf(doc, path) = value ? Json(*value) : Json(nullptr);
    }
    void carSkins(Path path, const std::map<std::string, std::string>& skins) const {
        if (!skins.empty() || at(doc, path) != nullptr)
            placeOf(doc, path) = skins;
    }
    void keys(const KeyBindings& keys) const {
        for (std::size_t i = 0; i < kKeyActions; i++) {
            const char* id = idOf(static_cast<KeyAction>(i));
            (i < kWebKeyActions ? placeOf(doc, {"keys", id}) : placeOf(doc, {"desktop", "keys", id})) =
                keys[i];
        }
    }
    void keyNames(Path path, const std::map<std::string, std::string>& names) const {
        if (!names.empty() || at(doc, path) != nullptr)
            placeOf(doc, path) = names;
    }
    void padButtons(Path path, const PadButtons& buttons) const {
        Json& out = placeOf(doc, path);
        if (!out.is_object())
            out = Json::object();
        for (std::size_t i = 0; i < kPadActions; i++)
            out[idOf(static_cast<PadAction>(i))] = buttons[i] ? Json(*buttons[i]) : Json(nullptr);
    }
    void steerStick(const PadSettings& pad) const {
        placeOf(doc, {"padTuning", "steerStick"}) = pad.steerStick;
        for (const auto& [name, pedal] : kPedals)
            placeOf(doc, {"padTuning", "pedalSources", name}) = jsonOf(pad.pedals.of(pedal));
    }
    void wheelButtons(Path path, const WheelButtons& buttons) const {
        Json out = Json::object();
        for (std::size_t i = 0; i < kPadActions; i++) {
            Json& place = out[idOf(static_cast<PadAction>(i))];
            if (const auto& b = buttons[i])
                place = b->button >= 0
                            ? Json{{"device", b->device}, {"button", b->button}}
                            : Json{{"device", b->device}, {"hat", b->hat}, {"direction", b->direction}};
        }
        placeOf(doc, path) = out;
    }
    void wheelAxis(Path path, const std::optional<WheelAxis>& axis) const {
        placeOf(doc, path) = axis ? Json{{"device", axis->device},
                                         {"axis", axis->axis},
                                         {"idle", axis->idle},
                                         {"full", axis->full}}
                                  : Json(nullptr);
    }
    void wheelRim(Path path, const std::optional<WheelRim>& rim) const {
        placeOf(doc, path) = rim ? Json{{"device", rim->device},
                                        {"axis", rim->axis},
                                        {"center", rim->center},
                                        {"invert", rim->invert}}
                                 : Json(nullptr);
    }
    void pitPlans(Path path, const PitPlans& plans) const {
        Json out = Json::array();
        for (const PitPlan& plan : plans)
            out.push_back({{"compound", kCompoundSlotNames[static_cast<std::size_t>(plan.compound)]},
                           {"repair", plan.repair}});
        placeOf(doc, path) = out;
    }
    /// Left out for none, as in the web
    void forecast(Path path, const Forecast& nodes) const {
        if (nodes.empty()) {
            if (const auto group = doc.find(*path.begin()); group != doc.end() && group->is_object())
                group->erase(*(path.begin() + 1));
            return;
        }
        Json out = Json::array();
        for (const ForecastNode& node : nodes)
            out.push_back({{"sky", kSkyCovers[node.sky].id},
                           {"rainChance", node.rainChance},
                           {"temperatureC", node.air},
                           {"humidityPct", node.humidity},
                           {"windSpeedKmh", node.wind},
                           {"windDirectionOctant", node.windFrom}});
        placeOf(doc, path) = out;
    }
    void hudParts(Path path, const HudParts& parts) const {
        Json out = Json::object();
        for (const auto& [layout, moved] : parts)
            for (const auto& [id, part] : moved) {
                Json& one = out[layout][id] = {{"x", part.x}, {"y", part.y}, {"scale", part.scale}};
                if (part.hidden)
                    one["hidden"] = true;
            }
        placeOf(doc, path) = out;
    }
    void presets(Path path, const TunerPresets& presets) const {
        Json out = Json::array();
        for (const TunerPreset& preset : presets)
            out.push_back(jsonOf(preset));
        placeOf(doc, path) = out;
    }
    void carForces(Path path, const std::map<std::string, CarForce>& forces) const {
        Json out = Json::object();
        for (const auto& [car, own] : forces)
            out[car] = {{"gain", own.gain}, {"minForce", own.minForce}};
        placeOf(doc, path) = out;
    }
    void wheelType(const WheelSettings& wheel) const {
        // A type the player never chose stays unsaved, as the web's first-run setup would still ask for it
        if (wheel.typeChosen)
            placeOf(doc, {"wheel", "type"}) = wheel.type;
    }
};

std::string nameOf(Path path) {
    std::string out;
    for (const char* key : path)
        out += (out.empty() ? "" : ".") + std::string(key);
    return out;
}

/// Lists each field by its name
struct Lister {
    std::vector<std::pair<std::string, SettingValue>>& out;

    void number(Path path, const double& value, double, double) const { out.emplace_back(nameOf(path), value); }
    void rounded(Path path, const double& value, double lo, double hi) const { number(path, value, lo, hi); }
    void port(Path path, const double& value) const { number(path, value, 1024.0, 65535.0); }
    void whole(Path path, const double& value, double lo, double hi) const { number(path, value, lo, hi); }
    /// 0 for none
    void wholeOrNone(Path path, const std::optional<double>& value, double, double) const {
        out.emplace_back(nameOf(path), value.value_or(0.0));
    }
    void seats(Path, const std::map<std::string, CarSeat>&) const {}
    void boolean(Path path, const bool& value) const { out.emplace_back(nameOf(path), value); }
    /// As it is now
    void byPreset(Path path, const std::optional<bool>& value, bool presets) const {
        out.emplace_back(nameOf(path), value.value_or(presets));
    }
    void choice(Path path, const std::string& value, std::initializer_list<const char*>) const {
        out.emplace_back(nameOf(path), value);
    }
    void oneOf(Path path, const double& value, std::initializer_list<double>) const {
        out.emplace_back(nameOf(path), value);
    }
    void autoOr(Path path, const std::string& value, std::initializer_list<int>) const {
        out.emplace_back(nameOf(path), value);
    }
    void text(Path path, const std::string& value, std::string (*)(std::string_view)) const {
        out.emplace_back(nameOf(path), value);
    }
    void idList(Path, const std::vector<std::string>&, std::size_t) const {}
    void id(Path, const std::optional<std::string>&) const {}
    void modsOff(Path, const std::vector<std::string>&) const {}
    void names(Path, const std::vector<std::string>&) const {}
    void path(Path, const std::optional<std::string>&) const {}
    void carSkins(Path, const std::map<std::string, std::string>&) const {}
    // The bindings have a model of their own (app/control_bindings.hpp)
    void keys(const KeyBindings&) const {}
    void keyNames(Path, const std::map<std::string, std::string>&) const {}
    void padButtons(Path, const PadButtons&) const {}
    void steerStick(const PadSettings& pad) const {
        out.emplace_back("padTuning.steerStick", pad.steerStick);
    }
    void carForces(Path, const std::map<std::string, CarForce>&) const {}
    void wheelButtons(Path, const WheelButtons&) const {}
    void wheelAxis(Path, const std::optional<WheelAxis>&) const {}
    void wheelRim(Path, const std::optional<WheelRim>&) const {}
    void pitPlans(Path, const PitPlans&) const {}
    // The editor has a model of its own (app/hud_editor_model.hpp)
    void hudParts(Path, const HudParts&) const {}
    void presets(Path, const TunerPresets&) const {}
    void forecast(Path, const Forecast&) const {}
    void wheelType(const WheelSettings& wheel) const { out.emplace_back("wheel.type", wheel.type); }
};

/// Sets the field of one name, as the reader would read it
struct Setter {
    const std::string& key;
    const SettingValue& value;
    bool& done;

    void number(Path path, double& field, double lo, double hi) const {
        if (const double* v = std::get_if<double>(&value); v && nameOf(path) == key && std::isfinite(*v)) {
            field = std::min(hi, std::max(lo, *v));
            done = true;
        }
    }
    void rounded(Path path, double& field, double lo, double hi) const {
        number(path, field, lo, hi);
        field = js::round(field);
    }
    /// Typed as the web's field takes it, 20777 too: only a file read again moves that one to the default
    void port(Path path, double& field) const { rounded(path, field, 1024.0, 65535.0); }
    void whole(Path path, double& field, double lo, double hi) const {
        if (const double* v = std::get_if<double>(&value);
            v && nameOf(path) == key && isWholeWithin(*v, lo, hi)) {
            field = *v;
            done = true;
        }
    }
    void wholeOrNone(Path path, std::optional<double>& field, double lo, double hi) const {
        if (const double* v = std::get_if<double>(&value); v && nameOf(path) == key && std::isfinite(*v)) {
            field = *v == 0.0 ? std::nullopt : std::optional(js::round(clamp(*v, lo, hi)));
            done = true;
        }
    }
    void seats(Path, std::map<std::string, CarSeat>&) const {}
    void boolean(Path path, bool& field) const {
        if (const bool* v = std::get_if<bool>(&value); v && nameOf(path) == key) {
            field = *v;
            done = true;
        }
    }
    /// The preset's own is no choice, and changes with it (the web's `withCarMirrors`)
    void byPreset(Path path, std::optional<bool>& field, bool presets) const {
        if (const bool* v = std::get_if<bool>(&value); v && nameOf(path) == key) {
            field = *v == presets ? std::nullopt : std::optional(*v);
            done = true;
        }
    }
    void choice(Path path, std::string& field, std::initializer_list<const char*> words) const {
        if (const std::string* v = std::get_if<std::string>(&value); v && nameOf(path) == key)
            for (const char* word : words)
                if (*v == word) {
                    field = word;
                    done = true;
                }
    }
    void oneOf(Path path, double& field, std::initializer_list<double> numbers) const {
        if (const double* v = std::get_if<double>(&value); v && nameOf(path) == key)
            for (const double number : numbers)
                if (*v == number) {
                    field = number;
                    done = true;
                }
    }
    void autoOr(Path path, std::string& field, std::initializer_list<int> numbers) const {
        const std::string* v = std::get_if<std::string>(&value);
        if (v == nullptr || nameOf(path) != key)
            return;
        done = *v == "auto" || std::ranges::any_of(numbers, [v](int n) { return *v == std::to_string(n); });
        if (done)
            field = *v;
    }
    void text(Path path, std::string& field, std::string (*kept)(std::string_view)) const {
        if (const std::string* v = std::get_if<std::string>(&value); v && nameOf(path) == key) {
            field = kept(*v);
            done = true;
        }
    }
    void idList(Path, std::vector<std::string>&, std::size_t) const {}
    void id(Path, std::optional<std::string>&) const {}
    void modsOff(Path, std::vector<std::string>&) const {}
    void names(Path, std::vector<std::string>&) const {}
    void path(Path, std::optional<std::string>&) const {}
    void carSkins(Path, std::map<std::string, std::string>&) const {}
    void keys(KeyBindings&) const {}
    void keyNames(Path, std::map<std::string, std::string>&) const {}
    void padButtons(Path, PadButtons&) const {}
    void steerStick(PadSettings& pad) const {
        const std::string before = pad.steerStick;
        choice({"padTuning", "steerStick"}, pad.steerStick, {"left", "right"});
        // The pedals make way for it
        if (pad.steerStick != before)
            pad.pedals = pedalsOffSteeringStick(pad.pedals, pad.steerStick == "right");
    }
    void carForces(Path, std::map<std::string, CarForce>&) const {}
    void wheelButtons(Path, WheelButtons&) const {}
    void wheelAxis(Path, std::optional<WheelAxis>&) const {}
    void wheelRim(Path, std::optional<WheelRim>&) const {}
    void pitPlans(Path, PitPlans&) const {}
    void hudParts(Path, HudParts&) const {}
    void presets(Path, TunerPresets&) const {}
    void forecast(Path, Forecast&) const {}
    void wheelType(WheelSettings& wheel) const {
        const std::string* v = std::get_if<std::string>(&value);
        if (key == "wheel.type" && v && (*v == "direct_drive" || *v == "belt_gear")) {
            wheel = withWheelType(wheel, *v);
            done = true;
        }
    }
};

/// The web's `PAD_SENSITIVITY`: a stick's rate and dead zone for a file from before `padTuning`
void padFromSensitivity(PadSettings& pad, const std::string& sensitivity) {
    if (sensitivity == "smooth") {
        pad.steeringRate = 0.35;
        pad.deadzone = 0.07;
    } else if (sensitivity == "sharp") {
        pad.steeringRate = 0.75;
        pad.deadzone = 0.04;
    } else {
        pad.steeringRate = 0.5;
        pad.deadzone = 0.05;
    }
}

PlayerSettings parsed(const Json& raw) {
    PlayerSettings settings;
    if (!isObject(raw))
        return settings;
    if (const Json* camera = field(raw, "camera"); camera && camera->is_string() &&
                                                    isCameraKept(camera->get<std::string>()))
        settings.camera = camera->get<std::string>();
    // Where older files have it
    if (const Json* start = at(raw, {"race", "start"}); start && *start == "rolling")
        settings.race.start = "rolling";
    eachField(settings, Reader{raw});
    // The web's rule for a save that doesn't say: any other than the default of that time was the player's
    // pick. (A file with no conditions at all is this program's own from before it had them: nothing was
    // picked.)
    if (const Json* chosen = field(raw, "timeOfDayChosen"); chosen == nullptr || !chosen->is_boolean())
        settings.timeOfDayChosen = field(raw, "conditions") != nullptr && settings.timeOfDay != "golden_hour";
    if (!settings.timeOfDayChosen)
        settings.timeOfDay = PlayerSettings{}.timeOfDay;
    // Older saves only have the preset: the tuning starts from it
    if (const Json* pad = field(raw, "padTuning"); pad == nullptr || !isObject(*pad))
        padFromSensitivity(settings.pad, settings.padSensitivity);
    return settings;
}


/// The file's document, null when there is none
Json read(const std::filesystem::path& path, std::string& problem) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return nullptr;
    std::stringstream text;
    text << in.rdbuf();
    try {
        return Json::parse(jsonWithoutInfinities(text.str()));
    } catch (const Json::parse_error& e) {
        problem = path.string() + " isn't JSON (" + e.what() + "): the settings are the defaults";
        return nullptr;
    }
}

} // namespace

bool isHudLayoutKey(std::string_view id) {
    return id == "phone" || std::ranges::find(kHudLayouts, id) != kHudLayouts.end();
}

bool isDrivingCameraMode(const std::string& mode) {
    for (const char* view : kWebsViews)
        if (mode == view)
            return true;
    return false;
}

PlayerSettings parsePlayerSettings(const std::string& text) {
    try {
        return parsed(Json::parse(jsonWithoutInfinities(text)));
    } catch (const Json::parse_error&) {
        return {};
    }
}

RealismLevel realismOf(std::string_view level) {
    if (level == "casual")
        return {{.tyreWear = 0.0, .tyreHeat = 0.25, .wet = 0.5}, false};
    if (level == "standard")
        return {{.tyreWear = 1.0, .tyreHeat = 0.5, .wet = 0.75}, false};
    return {{.tyreWear = 1.0, .tyreHeat = 1.0, .wet = 1.0}, true};
}

RaceSetup raceSetup(const PlayerSettings& settings, std::string_view carClass) {
    const RacePlan& plan = settings.race;
    RaceSetup out;
    out.length = plan.length == "time" ? RaceSetup::Length::Time : RaceSetup::Length::Laps;
    out.laps = static_cast<int>(plan.laps);
    out.minutes = static_cast<int>(plan.minutes);
    out.opponents = static_cast<int>(plan.opponents);
    out.place = plan.grid == "front"    ? RaceSetup::Place::Front
                : plan.grid == "middle" ? RaceSetup::Place::Middle
                : plan.grid == "random" ? RaceSetup::Place::Random
                                        : RaceSetup::Place::Back;
    out.order = plan.aiGrid == "pace"       ? RaceSetup::Order::Pace
                : plan.aiGrid == "reversed" ? RaceSetup::Order::Reversed
                                            : RaceSetup::Order::Qualifying;
    out.manners = plan.aggression == "clean"  ? RaceSetup::Manners::Clean
                  : plan.aggression == "hard" ? RaceSetup::Manners::Hard
                                              : RaceSetup::Manners::Normal;
    out.damage = damageLevelNamed(plan.damage);
    out.skill = settings.aiSkill;
    out.start = plan.start == "rolling" ? RaceSetup::Start::Rolling : RaceSetup::Start::Standing;
    out.byHand = plan.launch == "manual" && !settings.autoGearbox;
    out.limits = limitsRules(carClass, plan.rulePreset, plan.trackLimits);
    out.stops = static_cast<int>(plan.pitStops);
    out.twoCompounds = openWheelRules(carClass, plan.rulePreset);
    out.fuel = plan.fuelUse;
    return out;
}

std::string timeOfDayOn(const PlayerSettings& settings, const std::optional<std::string>& circuits) {
    return settings.timeOfDayChosen ? settings.timeOfDay : circuits.value_or(settings.timeOfDay);
}

PlayerSettings withTimeOfDay(const PlayerSettings& settings, const std::string& picked,
                             const std::optional<std::string>& circuits) {
    PlayerSettings out = settings;
    if (!hourOf(picked) || picked == timeOfDayOn(settings, circuits))
        return out;
    const std::string usual = PlayerSettings{}.timeOfDay;
    out.timeOfDayChosen = picked != circuits.value_or(usual);
    out.timeOfDay = out.timeOfDayChosen ? picked : usual;
    return out;
}

bool carMirrorsOn(const PlayerSettings& settings) {
    return settings.carMirrors.value_or(settings.quality != "low");
}

std::vector<std::pair<std::string, SettingValue>> settingFields(const PlayerSettings& settings) {
    std::vector<std::pair<std::string, SettingValue>> out;
    out.emplace_back("camera", settings.camera.value_or(""));
    PlayerSettings copy = settings;
    eachField(copy, Lister{out});
    return out;
}

bool setSettingField(PlayerSettings& settings, const std::string& key, const SettingValue& value) {
    if (key == "camera") {
        const std::string* v = std::get_if<std::string>(&value);
        if (v == nullptr || (!v->empty() && !isCameraKept(*v)))
            return false;
        settings.camera = v->empty() ? std::nullopt : std::optional(*v);
        return true;
    }
    bool done = false;
    eachField(settings, Setter{key, value, done});
    return done;
}

namespace {

std::vector<std::string>& favoritesOf(ContentLibrary& library, LibraryKind kind) {
    return kind == LibraryKind::Cars ? library.favoriteCars : library.favoriteCircuits;
}

std::vector<std::string>& recentOf(ContentLibrary& library, LibraryKind kind) {
    return kind == LibraryKind::Cars ? library.recentCars : library.recentCircuits;
}

bool holds(const std::vector<std::string>& list, const std::string& id) { return std::ranges::find(list, id) != list.end(); }

} // namespace

ContentLibrary toggledFavorite(const ContentLibrary& library, LibraryKind kind, const std::vector<std::string>& ids) {
    if (ids.empty())
        return library;
    ContentLibrary out = library;
    std::vector<std::string>& list = favoritesOf(out, kind);
    if (std::ranges::any_of(ids, [&](const std::string& id) { return holds(list, id); })) {
        std::erase_if(list, [&](const std::string& id) { return holds(ids, id); });
    } else {
        list.push_back(ids.front());
        if (list.size() > kLibraryFavoritesMost)
            list.erase(list.begin(), list.end() - static_cast<std::ptrdiff_t>(kLibraryFavoritesMost));
    }
    return out;
}

ContentLibrary withRecent(const ContentLibrary& library, LibraryKind kind, const std::string& id) {
    ContentLibrary out = library;
    std::vector<std::string>& list = recentOf(out, kind);
    std::erase(list, id);
    list.insert(list.begin(), id);
    if (list.size() > kLibraryRecentMost)
        list.resize(kLibraryRecentMost);
    return out;
}

WheelSettings withWheelType(const WheelSettings& wheel, const std::string& type) {
    // WHEEL_TYPE_DEFAULTS and WHEEL_TYPE_MIN_FORCE
    struct Defaults {
        double deadzone, smoothing, rotation, minForce;
    };
    const auto of = [](const std::string& t) {
        return t == "belt_gear" ? Defaults{0.01, 0.025, 900.0, 0.05} : Defaults{0.0, 0.0, 1080.0, 0.0};
    };
    const Defaults now = of(wheel.type);
    const Defaults next = of(type);
    WheelSettings out = wheel;
    out.type = type == "belt_gear" ? "belt_gear" : "direct_drive";
    out.typeChosen = true;
    out.steerDeadzone = next.deadzone;
    out.steerSmoothingS = next.smoothing;
    if (wheel.rotationDeg == now.rotation)
        out.rotationDeg = next.rotation;
    if (std::abs(wheel.ffbMinForce - now.minForce) <= 1e-9)
        out.ffbMinForce = next.minForce;
    return out;
}

PlayerSettings SettingsFile::load() {
    problem_.clear();
    const Json doc = read(path_, problem_);
    PlayerSettings out = parsed(doc);
    const Json* const said = at(doc, {"profile", "generated"});
    nameless_ = out.driverName == PlayerSettings{}.driverName && (said == nullptr || !said->is_boolean());
    return out;
}

void SettingsFile::save(const PlayerSettings& settings) {
    std::string unreadable;
    Json doc = read(path_, unreadable);
    std::error_code error;
    if (!unreadable.empty()) {
        // Not ours to throw away: the player may want what was in it
        std::filesystem::rename(path_, std::filesystem::path(path_) += ".unreadable", error);
        if (error)
            throw std::runtime_error("Can't move the unreadable " + path_.string() + " aside: " + error.message());
    }
    if (!doc.is_object())
        doc = Json::object();
    if (settings.camera)
        doc["camera"] = *settings.camera;
    else
        doc["camera"] = nullptr;
    PlayerSettings copy = settings;
    eachField(copy, Writer{doc});

    std::filesystem::create_directories(path_.parent_path(), error);
    if (error)
        throw std::runtime_error("Can't make " + path_.parent_path().string() + ": " + error.message());
    const std::filesystem::path next = std::filesystem::path(path_) += ".new";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << doc.dump(2) << '\n';
        out.flush();
        if (!out)
            throw std::runtime_error("Can't write " + next.string());
    }
    std::filesystem::rename(next, path_, error);
    if (error)
        throw std::runtime_error("Can't replace " + path_.string() + ": " + error.message());
}

std::string driverCodeOf(std::string_view text) {
    std::string out;
    for (const char c : text)
        if (out.size() < 3 && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
            out += static_cast<char>(c >= 'a' ? c - 'a' + 'A' : c);
    return (out + PlayerSettings{}.driverCode).substr(0, 3);
}

std::string driverColourOf(std::string_view text) {
    const auto hex = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
    };
    if (text.size() != 7 || text[0] != '#' || !std::ranges::all_of(text.substr(1), hex))
        return PlayerSettings{}.driverColour;
    std::string out(text);
    for (char& c : out)
        if (c >= 'a')
            c = static_cast<char>(c - 'a' + 'A');
    return out;
}

} // namespace lcd
