#pragma once

#include "content/js_json.hpp"
#include "sim/forecast.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// What a room's computers tell each other besides their cars' states: who is there, the host's settings, the
/// start, the result, race control's calls. JSON, in the web version's form (`wire.ts`); whatever comes in is
/// checked here, and what isn't as it should be is left out, or the whole message when it can't do without
namespace lcd::net {

/// The longest message taken (UTF-16 units), as the web has it between players; its room server takes half of
/// it
inline constexpr std::size_t kLongestMessage = 64 * 1024;
/// A lap faster than this is no lap (ms)
inline constexpr double kLeastQualifyingLap = 10'000.0;

// The web's words for each, in the order of their values

enum class Collisions : std::uint8_t { On, GhostFirstLap, Off, Protected };
inline constexpr std::array<std::string_view, 4> kCollisionWords{"on", "ghost_lap1", "off", "protected"};
enum class StartKind : std::uint8_t { Standing, Rolling };
inline constexpr std::array<std::string_view, 2> kStartWords{"standing", "rolling"};
enum class GridOrder : std::uint8_t { Qualifying, Reverse, Random };
inline constexpr std::array<std::string_view, 3> kGridWords{"qualifying", "reverse", "random"};
enum class RoomPhase : std::uint8_t { Lobby, Qualifying, Racing };
inline constexpr std::array<std::string_view, 3> kPhaseWords{"lobby", "qualifying", "racing"};
enum class RoomKind : std::uint8_t { Private, Public };
inline constexpr std::array<std::string_view, 2> kRoomKindWords{"private", "public"};
enum class LineRule : std::uint8_t { Player, Off, Zones };
inline constexpr std::array<std::string_view, 3> kLineWords{"player", "off", "zones"};
enum class RaceFlagKind : std::uint8_t { Green, FullCourseYellow, VirtualSafetyCar, Red, Chequered };
inline constexpr std::array<std::string_view, 5> kRaceFlagWords{"green", "fcy", "vsc", "red", "chequered"};
enum class CallKind : std::uint8_t {
    Investigation,
    NoAction,
    Warning,
    TimePenalty,
    Disqualified,
    ToPits,
    Removed,
    Ghost,
    DriveThrough,
    StopGo,
    Served,
    Cleared,
    Message
};
inline constexpr std::array<std::string_view, 13> kCallWords{
    "investigation", "nfa",           "warning", "time_penalty", "dq",      "pits",   "removed",
    "ghost",         "drive_through", "stop_go", "served",       "cleared", "message"};
enum class CallReason : std::uint8_t {
    Collision,
    Punt,
    Contact,
    WrongWay,
    Blocking,
    Weaving,
    BrakeTest,
    IncidentLimit,
    BlueFlag,
    RaceDirector,
    FullCourseYellow,
    VirtualSafetyCar,
    RedFlag,
    NeutralPass,
    Unserved,
    MandatoryStop
};
inline constexpr std::array<std::string_view, 16> kReasonWords{
    "collision",  "punt",           "contact",   "wrong_way",     "blocking", "weaving",
    "brake_test", "incident_limit", "blue_flag", "race_director", "fcy",      "vsc",
    "red_flag",   "neutral_pass",   "unserved",  "mandatory_stop"};

/// The classes a room may keep to ("any" first)
inline constexpr std::array<std::string_view, 9> kClassWords{"any",   "f1",      "gt3",  "hypercar", "proto",
                                                             "stock", "classic", "road", "fs"};
inline constexpr std::array<std::string_view, 4> kRuleWords{"classic", "auto", "open_wheel",
                                                            "endurance_sprint"};
inline constexpr std::array<std::string_view, 3> kDamageWords{"off", "reduced", "full"};
inline constexpr std::array<std::string_view, 8> kDayWords{"dawn",      "morning",     "noon", "midday",
                                                           "afternoon", "golden_hour", "dusk", "night"};

/// The most computer drivers in a room; their ids begin with "bot_", which no guest's may
inline constexpr int kMostRoomDrivers = 6;
bool isComputerId(std::string_view peer);

struct RoomRules {
    /// Of `kRuleWords`
    std::string preset = "classic";
    bool trackLimits = true;
    bool penalties = true;
    /// Of `kDamageWords`
    std::string damage = "off";
    bool stewards = false;
    std::optional<LineRule> racingLine;
    /// Those each car has to make
    int pitStops = 0;
};

/// The package a circuit comes from
struct ModReference {
    std::string package;
    std::string name;
    std::string version;
    std::string hash;
};

/// What the host settles for a room. What is optional isn't in an older host's
struct RoomSettings {
    std::string track;
    int laps = 5;
    /// A race over a time (min): `laps` is then an estimate
    std::optional<int> raceMinutes;
    Collisions collisions = Collisions::On;
    /// Of `kClassWords`
    std::string carClass = "any";
    /// Everybody drives this one
    std::optional<std::string> vehicle;
    /// Of `kWeatherNames` and `kDayWords`
    std::optional<std::string> weather;
    std::optional<std::string> timeOfDay;
    std::optional<double> timePace;
    std::optional<StartKind> start;
    /// By the driver's own clutch
    std::optional<bool> manualStart;
    std::optional<GridOrder> grid;
    std::optional<RoomRules> rules;
    std::optional<int> qualifyingMinutes;
    std::optional<ModReference> trackMod;
    std::optional<int> computerDrivers;
    std::optional<int> computerSkill;
    /// Those who watch see it so much later (s)
    std::optional<int> watchDelay;
};

/// A driver's best clean lap (ms); none without one
struct QualifyingTime {
    std::string peer;
    std::optional<double> lap;
};

struct RoomSession {
    RoomPhase phase = RoomPhase::Lobby;
    std::string id;
    std::optional<int> minutes;
    /// On the host's clock (ms)
    std::optional<double> endsAt;
    /// The quickest first
    std::optional<std::vector<QualifyingTime>> times;
};

struct RoomPlayer {
    std::string peer;
    std::string name;
    std::string code;
    std::string colour;
    std::optional<std::string> vehicle;
    std::optional<std::string> track;
    bool ready = false;
    bool host = false;
    /// From 0 to 100, from a race server
    std::optional<double> safetyRating;
    bool spectator = false;
    bool director = false;
    /// As the host's entry list has it: one to three digits
    std::optional<std::string> number;
    std::optional<std::string> team;
};

struct RoomDriver {
    std::string id;
    std::string name;
    std::string code;
    std::string colour;
    std::optional<std::string> vehicle;
    std::optional<std::string> livery;
    /// No more in the race
    bool out = false;
};

/// The flag a race director last showed
struct RaceFlagShown {
    std::string race{};
    RaceFlagKind kind = RaceFlagKind::Green;
    /// Goes up with each
    int number = 1;
    /// Of the race's time (s)
    double at = 0.0;
    std::optional<int> limitKmh{};
    std::optional<int> laps{};
    std::optional<double> greenAt{};
};

struct RaceStart {
    std::string id;
    /// When the first red light comes on, on the host's clock (ms)
    double lightsAt = 0.0;
    /// From the fifth to lights out (ms)
    double hold = 0.0;
    int laps = 5;
    std::optional<int> raceMinutes;
    Collisions collisions = Collisions::On;
    std::string carClass = "any";
    std::string track;
    /// Drivers' ids, the first on pole
    std::vector<std::string> grid;
    std::optional<std::string> vehicle;
    std::optional<std::string> weather;
    std::optional<std::string> timeOfDay;
    std::optional<double> timePace;
    std::optional<StartKind> start;
    std::optional<bool> manualStart;
    std::optional<GridOrder> gridOrder;
    std::optional<RoomRules> rules;
    std::optional<std::vector<QualifyingTime>> qualifying;
    /// Cars the others drive through all race long, and which of them because their driver is new
    std::vector<std::string> ghosted;
    std::vector<std::string> onProbation;
};

/// The host's weather and hour, for the guests' to follow
struct RoomWeather {
    std::string weather = "clear";
    std::string timeOfDay = "midday";
    double timePace = 0.0;
    double seed = 1.0;
    Forecast forecast;
    std::optional<double> forecastSeconds;
    std::optional<std::string> rubber;
    std::optional<double> rubberPace;
    double hour = 0.0;
    double seconds = 0.0;
    double cloud = 0.0;
    double rain = 0.0;
    double water = 0.0;
    double trackTemperature = 0.0;
    /// What is left of it on the racing line, in 64 stretches of the lap; empty if not said
    std::vector<double> lineWater;
};

struct Lobby {
    std::string host;
    std::optional<RoomWeather> weather;
    std::optional<int> protocol;
    std::optional<int> physics;
    RoomSettings settings;
    std::vector<RoomPlayer> players;
    /// That is on
    std::optional<RaceStart> race;
    std::optional<RoomKind> kind;
    std::optional<RoomSession> session;
    std::optional<int> split;
    std::optional<int> seats;
    std::optional<RaceFlagShown> flag;
    /// (ms)
    std::optional<double> startingIn;
    std::vector<RoomDriver> computerDrivers;
};

struct ResultRow {
    std::string peer;
    int position = 1;
    /// With the penalties (s); none for one that hasn't finished
    std::optional<double> time{};
    double penalty = 0.0;
    int laps = 0;
    /// (ms)
    std::optional<double> bestLap{};
    bool notFinished = false;
    bool disqualified = false;
    int grid = 1;
};

struct Call {
    /// In its race: a repeat of a number is the same call
    int number = 1;
    CallKind kind = CallKind::Warning;
    CallReason reason = CallReason::Contact;
    std::string peer{};
    /// Of the race's time (s)
    double at = 0.0;
    std::optional<std::string> other{};
    std::optional<double> seconds{};
    /// How long, and until when, the others drive through it (s)
    std::optional<double> ghostFor{};
    std::optional<double> ghostUntil{};
    /// What follows a warning (`ToPits` or `Removed`), and in how long (s)
    std::optional<CallKind> next{};
    std::optional<double> nextIn{};
    std::optional<int> withinLaps{};
    /// The number of the call it settles
    std::optional<int> settles{};
    std::optional<std::string> text{};
    bool toAll = false;
};

/// What a race director orders: `Warning`, `DriveThrough`, `ToPits`, `Disqualified`, `TimePenalty` or
/// `StopGo` with its seconds, `Cleared` with the number of a call or for all, `Message`
struct DirectorOrder {
    CallKind kind = CallKind::Warning;
    int seconds = 0;
    std::optional<int> number{};
    std::string text{};
    bool toAll = false;
};

struct FlagOrder {
    RaceFlagKind kind = RaceFlagKind::Green;
    /// Of a full-course yellow
    int limitKmh = 80;
};

/// Where a car had got to that comes back into its race
struct RejoinRecord {
    double distance = 0.0;
    /// (ms); none for one the host never heard of
    std::vector<std::optional<double>> laps;
    std::optional<double> best;
    double penalty = 0.0;
    struct ToServe {
        int call = 1;
        int laps = 0;
    };
    std::vector<ToServe> toServe;
    int stops = 0;
};

// ---- The messages ----

struct Hello {
    std::string name;
    std::string code;
    std::string colour;
    std::optional<std::string> vehicle;
    std::optional<std::string> track;
    std::optional<int> protocol;
    std::optional<int> physics;
    bool knowsComputerDrivers = false;
    std::optional<int> mostComputerDrivers;
    bool knowsTimedRaces = false;
    bool watches = false;
};
struct Refused {
    enum class Why : std::uint8_t { Version, CarClass, Kicked } why = Why::Version;
    std::optional<std::string> carClass;
    std::optional<std::string> vehicle;
};
struct Ping {
    double sent = 0.0;
};
struct Pong {
    double sent = 0.0;
    double now = 0.0;
};
struct Ready {
    bool ready = false;
};
struct Abort {
    std::string race;
};
struct Finished {
    std::string race;
    double time = 0.0;
    double penalty = 0.0;
    int laps = 0;
    std::optional<double> bestLap{};
    bool disqualified = false;
    int trackLimits = 0;
};
struct Result {
    std::string race;
    bool final = false;
    std::vector<ResultRow> rows;
};
struct Identify {
    std::string driverKey;
};
struct QualifyingLap {
    std::string session;
    double lap = 0.0;
};
struct Touched {
    std::string race;
    std::string other;
    /// On the host's clock (ms)
    double at = 0.0;
    /// (m/s)
    double closing = 0.0;
};
struct Called {
    std::string race;
    Call call;
    /// Made before the receiver came
    bool replay = false;
};
struct Directed {
    std::string race;
    std::string peer;
    DirectorOrder order;
};
struct FlagAsked {
    std::string race;
    FlagOrder flag;
};
struct FlagBroken {
    std::string race{};
    int flag = 1;
    /// "fcy", "vsc", "red" or "pass"
    std::string why{};
};
struct Rejoin {
    std::string race;
};
struct Resume {
    std::string race;
    std::optional<RejoinRecord> car;
};

using Message =
    std::variant<Hello, Refused, Ping, Pong, Lobby, Ready, RaceStart, Abort, Finished, Result, Identify,
                 QualifyingLap, Touched, Called, Directed, FlagAsked, FlagBroken, Rejoin, Resume>;

struct Envelope {
    Message message;
    std::string from;
    /// Everybody if none
    std::optional<std::string> to;
};

/// A message of a kind that is known; nothing for what isn't one
std::optional<Message> readMessage(std::string_view json);
std::string writeMessage(const Message& message);
std::optional<Envelope> readEnvelope(std::string_view json);
std::string writeEnvelope(const Envelope& envelope);

/// A room's settings from a file of the player's or another computer
RoomSettings readSettings(std::string_view json, std::optional<RoomKind> kind);
RoomSettings settingsFrom(const js::Value& from);
std::string writeSettings(const RoomSettings& settings);

/// A race director's words as they may be shown: on one line, at most 80 characters
std::string directorWords(std::string_view text);
/// One to three digits, a "#" before them left out
std::optional<std::string> carNumber(std::string_view text);
std::optional<std::string> teamName(std::string_view text);

} // namespace lcd::net
