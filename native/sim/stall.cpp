#include "sim/stall.hpp"

#include "core/jsmath.hpp"

namespace lcd {

namespace {

// The pedal's travel where the clutch opens fully and where it is closed
constexpr double kOpen = 0.85;
constexpr double kClosed = 0.18;

/// Seconds too slow until the engine dies, and of the starter until it runs
constexpr double kDies = 0.12;
constexpr double kCranks = 0.45;

} // namespace

double pedalClutch(double pedal) {
    if (pedal >= kOpen)
        return 0.0;
    if (pedal <= kClosed)
        return 1.0;
    return js::pow((kOpen - pedal) / (kOpen - kClosed), 2.2);
}

double stallRpm(double idle) {
    return js::max(350.0, idle * 0.42);
}

double stepStall(Stall& stall, const StallInput& in, double speed) {
    if (!stall.stalled) {
        if (in.inGear && in.clutch > 0.1 && speed < in.dies) {
            stall.tooSlow += in.time;
            if (stall.tooSlow >= kDies) {
                stall.stalled = true;
                stall.cranked = 0.0;
            }
        } else {
            stall.tooSlow = js::max(0.0, stall.tooSlow - in.time * 2.0);
        }
        return speed;
    }
    // Rolling starts it
    if (in.inGear && in.clutch > 0.4 && in.byWheels >= in.idle * 0.7 && speed >= in.dies * 1.1) {
        stall = {};
        return speed;
    }
    if (in.inGear && in.pedal < kOpen) {
        stall.cranked = js::max(0.0, stall.cranked - in.time * 2.0);
        return speed;
    }
    stall.cranked += in.time * (in.throttle > 0.05 ? 2.0 : 1.0);
    const double target = in.idle * 0.5;
    if (speed < target)
        speed = js::min(target, speed + (target / kCranks) * in.time * 1.5);
    if (stall.cranked >= kCranks) {
        stall = {};
        return js::max(speed, in.idle);
    }
    return speed;
}

double endStall(Stall& stall, double speed, double idle) {
    const bool stalled = stall.stalled;
    stall = {};
    return stalled ? js::max(speed, idle) : speed;
}

} // namespace lcd
