#pragma once

#include "sim/car_damage.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

/// Who is where in a race, and its result (the web's `race-order.ts`, `race-length.ts`, and `classify` in
/// `race-session.ts`)
namespace lcd {

/// How far a car is in its race
struct Racer {
    /// Its place in the field, by which it is known
    std::size_t car = 0;
    bool player = false;
    /// Metres since the line at the start, and m/s
    double distance = 0.0;
    double speed = 0.0;
    /// When it took the flag (seconds since the start), and after how many laps
    std::optional<double> finishedAt{};
    int finishLaps = 0;
    // Whole milliseconds
    std::optional<double> best{};
    std::optional<double> last{};
    /// To be added to its time (s)
    double penalty = 0.0;
    /// Where it started from, 0 for the front
    std::size_t grid = 0;
    /// It drives no more
    bool out = false;
    bool disqualified = false;
    std::optional<OutReason> why{};

    /// With its penalties; none before the flag
    std::optional<double> time() const {
        return finishedAt ? std::optional(*finishedAt + penalty) : std::nullopt;
    }
};

/// Puts them in the order of the race: those who took the flag by their laps, then their time; those still on
/// the road where their distance puts them among them; those who are out behind all, then the disqualified
void putInOrder(std::vector<Racer>& racers, double lap);

struct RaceResult {
    std::size_t car = 0;
    bool player = false;
    /// 0 for the front
    std::size_t grid = 0;
    /// With its penalties; none for a car that didn't reach the flag
    std::optional<double> time{};
    /// Behind the winner (s); none for the winner itself, a lapped car, and one without a time
    std::optional<double> gap{};
    int lapsDown = 0;
    int laps = 0;
    std::optional<double> best{};
    double penalty = 0.0;
    bool out = false;
    bool disqualified = false;
    std::optional<OutReason> why{};
};

/// @param ordered by `putInOrder`
/// @param laps as many as anybody drives
/// @param closed nobody's race goes on: who hasn't reached the flag is out
std::vector<RaceResult> classify(std::span<const Racer> ordered, double lap, int laps, bool closed);

/// Everybody has finished or is out, or the winner's flag was so long ago (s)
bool resultClosed(std::span<const Racer> ordered, double now, double after);

/// After the winner's flag the others have so long to finish (s)
inline constexpr double kResultCloses = 90.0;
/// The same in a race over a time, where some still have a whole lap to go
/// @param best the winner's best lap (ms)
double timedResultCloses(std::optional<double> best);

/// A race over a time ends after so many laps at the latest
inline constexpr int kMostTimedLaps = 99;
/// So many laps a race over a time will probably have
/// @param lap a usual one (s)
int lapsInTime(int minutes, double lap);
/// The last lap of a race over a time, once that is up: the leader finishes the one it is in
/// @param most the most that anybody still running had completed then
int lastLapAfter(int most);

} // namespace lcd
