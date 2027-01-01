#pragma once

#include "sim/dice.hpp"

#include <limits>
#include <optional>
#include <span>

/// What a racing driver makes of the cars around (the web's `ai-racecraft.ts`, and what `ai-opponents.ts` and
/// `flags.ts` add to it): who is alongside and whose corner it is, whether a pass can work, how to cover the
/// inside once, how to get round a car that stands there, how close to follow. Places along the lap are in
/// metres, places across the road in metres right of its middle, and sides 1 for the right and -1 for the
/// left. `TrafficPlan` puts them together.
namespace lcd {

/// How large every car on the road is taken to be (m)
inline constexpr double kRacerLength = 5.0;
inline constexpr double kRacerWidth = 1.95;

/// @param before the last answer, so that it doesn't flicker
/// @param ahead, right from one car to the other
bool alongside(bool before, double ahead, double right);

/// The corner belongs to the car on its inside with its nose at least at the other's middle
/// @param ahead of me the other is
/// @param inside of the corner: 0 for none
bool ownsCorner(double ahead, double mine, double other, double inside);

/// At so many m/s², from a speed to another (m)
double brakingDistance(double from, double to, double braking);

struct PassChance {
    /// Between the middles of both cars
    double gap = 0.0;
    double closing = 0.0;
    double speed = 0.0;
    /// To the next corner: infinite without one in sight
    double corner = 0.0;
    /// How long the braking for it is, and how much shorter than the other car's
    double braking = 0.0;
    double gained = 0.0;
    /// Of what is gained on the brakes, how much counts
    double share = 0.5;
};
/// It draws alongside before the corner. Otherwise it is a lunge
bool canPass(const PassChance& of);

/// So slow that the others take it for something in the way
/// @param own what the car should do there (`OwnPace::eased`)
bool crawls(double speed, double own);

/// Half of the road's width that a car in the way takes up, standing at this angle to the road (rad)
double blockedHalf(double heading);
struct Blocked {
    double at = 0.0;
    double half = 0.0;
};
struct FreeRoad {
    /// Where to go through
    double lateral = 0.0;
    double width = 0.0;
};
/// The widest way past cars that stand abreast. None if it isn't wide enough for a car
/// @param line stays there if that is clear
std::optional<FreeRoad> wayPast(std::span<const Blocked> cars, double halfRoad, double line);

/// Metres made in some seconds. Braking ends at a stop
double travelled(double speed, double gaining, double seconds);

struct AttackChoice {
    double roomLeft = 0.0;
    double roomRight = 0.0;
    /// Between the middles of both cars side by side
    double spacing = 0.0;
    double inside = 0.0;
    double corner = 0.0;
    double braking = 0.0;
    /// To the right from the car ahead to this one
    double offset = 0.0;
};
double attackSide(const AttackChoice& of);

/// For the one move across that a driver may make to hold a place
struct Cover {
    double line = 0.0;
    double mine = 0.0;
    double attacker = 0.0;
    double halfRoad = 0.0;
    double inside = 0.0;
    /// 0 to 1
    double strength = 0.0;
    /// Still in its lane from the start
    bool inStartLane = false;
};
double coverAt(const Cover& of);
/// Far enough before the attacker, which closes so fast
bool canStillCover(double gap, double closing);

/// What a driver does with a hybrid's battery in a race
enum class BatteryUse { Saves, Even, Attacks };
struct BatteryChoice {
    /// 0 to 1
    double charge = 1.0;
    /// To pass the car ahead, or to keep one behind
    bool fights = false;
    /// Nobody is near
    bool alone = false;
    bool flagged = false;
    BatteryUse before = BatteryUse::Even;
    /// Since it last changed (s)
    double since = 0.0;
};
BatteryUse batteryUse(const BatteryChoice& of);

/// Of a rival behind on the same lap, 0 to 1
double pressureFrom(double gap, double closing);

/// A driver's visible error under pressure
struct Slip {
    enum class Kind { Lockup, MissedApex, ExitSnap };
    Kind kind = Kind::Lockup;
    double from = 0.0;
    double seconds = 1.0;
    /// 0 to 1
    double severity = 0.0;
    /// Of the corner
    double inside = 1.0;

    struct Now {
        double pace = 1.0;
        double right = 0.0;
    };
    /// None once it is over
    std::optional<Now> at(double now) const;
};
struct UnderPressure {
    double pressure = 0.0;
    /// How alike the driver's laps are, 0 to 1
    double steadiness = 0.0;
    double skill = 0.0;
    double speed = 0.0;
    double inside = 0.0;
    bool inCorner = false;
    bool cornerNear = false;
    bool braking = false;
    bool leavingCorner = false;
    /// How much an error costs: less with a Formula 1 car's downforce
    double costs = 1.0;
};
/// Whether the driver slips in these seconds
std::optional<Slip> slipUnder(const UnderPressure& of, double seconds, double now, Dice& dice);

/// How little room for two there is where the road is narrow and slow, 0 to 1
/// @param bend 1/m, either way
double tightness(double halfRoad, double bend, double speed);

/// Accidents make the whole field more careful for some minutes
class IncidentHeat {
public:
    void note(double weight);
    void cool(double seconds);
    /// Added to everybody's caution
    double caution() const;

private:
    double heat_ = 0.0;
};

/// From the outside of a corner to its inside, under a car that holds the inside on the way in
struct CutBack {
    /// Going wide for it, or already on the way back
    bool wide = true;
    double lateral = 0.0;
    /// Times the pace
    double pace = 1.0;
};
struct CutBackChance {
    double inside = 0.0;
    double corner = 0.0;
    double braking = 0.0;
    double cornerSpeed = 0.0;
    double insideRoom = 0.0;
    double outsideRoom = 0.0;
    double spacing = 0.0;
    double gap = 0.0;
    double skill = 0.0;
    double liking = 0.0;
};
bool startsCutBack(const CutBackChance& of);
struct CutBackPlace {
    bool wide = true;
    double inside = 0.0;
    double halfRoad = 0.0;
    double ahead = 0.0;
    double gap = 0.0;
    double spacing = 0.0;
    bool inCorner = false;
    double corner = 0.0;
};
CutBack cutBack(const CutBackPlace& of);

/// Brakes that a driver counts on behind others (m/s²)
struct FollowBrakes {
    double dry = 16.0;
    /// On this road
    double now = 16.0;
    /// What the other car's air takes from them
    double lostToTow = 0.0;
};
/// As fast as it may go towards the car ahead, and still stop behind it if that brakes
/// @param speed, gaining of the car ahead (m/s, m/s²)
/// @param gap between its tail and this nose
double followingSpeed(double speed, double gaining, double gap, const FollowBrakes& brakes);

/// For a car that is a lap or more ahead
struct GiveWay {
    double lateral = 0.0;
    double pace = 1.0;
    double cap = std::numeric_limits<double>::infinity();
};
struct Lapper {
    double line = 0.0;
    double halfRoad = 0.0;
    double inside = 0.0;
    double mine = 0.0;
    double lateral = 0.0;
    double gap = 0.0;
    double speed = 0.0;
};
GiveWay giveWay(const Lapper& to);

} // namespace lcd
