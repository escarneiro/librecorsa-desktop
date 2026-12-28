#pragma once

#include "core/quaternion.hpp"

#include <optional>

namespace lcd {

/// A camera that films the race from outside, for those moments when nobody drives
struct ShowView {
    Vector3 position;
    Vector3 lookAt;
    /// From the picture's bottom to its top
    double fieldOfViewDeg = 0.0;
};

/// When a camera goes round the player's car as the grid waits for a standing start: only where the wait is
/// known and long enough, once for each start, and back to the driver's view before the first light (the
/// web's `StartCameraPlan`)
class StartCamera {
public:
    /// The driver has the view again so long before the first light (s)
    static constexpr double kEndsBefore = 1.5;
    // Shorter than this it isn't worth it, and never longer (s)
    static constexpr double kShortest = 2.5;
    static constexpr double kLongest = 9.0;

    struct Frame {
        /// The player wants it, and is on the circuit
        bool wanted = false;
        /// Everybody stands on the grid, or is about to
        bool atLights = false;
        int lights = 0;
        /// Before the first of them (s), where it is known
        std::optional<double> toLights{};
        /// Since the last frame, 0 in a pause
        double seconds = 0.0;
    };
    /// @returns how far through it is, 0 to 1; none while it doesn't film
    std::optional<double> update(const Frame& frame);
    bool films() const { return stage_ == Stage::Films; }
    /// Another run: it may film again
    void reset();

private:
    enum class Stage { Waits, Films, Done };
    Stage stage_ = Stage::Waits;
    double elapsed_ = 0.0;
    double length_ = 0.0;
};

/// From ahead of the car's nose, over its right side, round to behind it
/// @param progress 0 to 1
/// @param at the car's place (its model's origin) and turn
ShowView startOrbit(double progress, const Vector3& at, const Quaternion& turn);
/// Slowly round the car while the race's result is read
/// @param elapsed since it opened (s)
ShowView resultsOrbit(double elapsed, const Vector3& at, const Quaternion& turn);

/// The drive's sound behind the race's result: it fades away, and comes back sooner
class ResultsHush {
public:
    /// Of the volume, 0 to 1
    double update(bool shown, double seconds);

private:
    double mix_ = 1.0;
};

} // namespace lcd
