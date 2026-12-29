#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

/// The web version's input trace (`InputTrace.tsx`): throttle and brake over the steering, the last seconds
/// of them, newest at the right. Here is what it draws and where, in its CSS pixels.
namespace lcd::hud {

struct InputSample {
    // The driver's, 0 to 1
    double throttle = 0.0;
    double brake = 0.0;
    /// The road wheels' share of their lock, -1 to 1
    double steering = 0.0;
    /// The driver's own, by keys, stick or rim
    std::optional<double> steerInput;
    // What the electronics let through
    double throttleOut = 0.0;
    double brakeOut = 0.0;
    /// The force feedback is past what the wheel has
    bool forceClips = false;

    bool operator==(const InputSample&) const = default;
};

enum class TraceInk { Throttle, Brake, Steering, Cut };

struct TracePoint {
    double x = 0.0;
    double y = 0.0;
};

/// A line of the trace. Dashed for what the driver asked for where the car gave something else
struct TraceLine {
    TraceInk ink = TraceInk::Throttle;
    bool dashed = false;
    double opacity = 1.0;
    std::vector<TracePoint> points;
};

/// Along the top while the force clips
struct TraceClip {
    double x = 0.0;
    double width = 0.0;
};

struct TraceDrawing {
    /// From the lowest up
    std::vector<TraceLine> lines;
    std::vector<TraceClip> clips;
};

class InputTrace {
public:
    static constexpr double kHeight = 64.0;
    /// The pedals' band, the rest is the steering's
    static constexpr double kPedalHeight = 40.0;
    static constexpr double kSteeringMiddle = (kPedalHeight + kHeight) / 2.0;
    static constexpr double kSeconds = 5.0;

    /// Kept only where it differs from the one before
    /// @param now in ms, never less than before
    void add(const InputSample& sample, double now);
    void clear() { count_ = 0; }
    /// @param width of the picture
    TraceDrawing draw(double now, double width) const;

private:
    struct Point {
        double at = 0.0;
        InputSample sample;
    };
    static constexpr std::size_t kMost = 512;

    const Point& point(std::size_t i) const { return points_[(head_ + kMost - count_ + i) % kMost]; }

    std::array<Point, kMost> points_{};
    std::size_t head_ = 0;
    std::size_t count_ = 0;
};

} // namespace lcd::hud
