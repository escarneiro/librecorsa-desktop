#pragma once

#include <optional>

/// A car that can't go on, and the way out: a tow to its pit box (the web's `immobile-car.ts` and `car-recovery.ts`).
///
/// For later, as only a race has them: damage as the reason, and retiring.
namespace lcd {

enum class Immobile {
    /// The engine, by the driver's own clutch
    Stalled,
    /// The driver tries, and it doesn't move
    Stuck,
    /// It stands off the road, whatever it could do
    OffRoad,
    /// Its tank is empty, in a race that burns fuel
    NoFuel
};

/// Finds out why the car doesn't move
class ImmobileWatch {
public:
    struct Frame {
        double seconds = 0.0;
        /// The car is the driver's to drive: not in the pit lane, nor held, nor on the autopilot
        bool watched = false;
        /// km/h, either way
        double kmh = 0.0;
        /// The driver's own pedals, before the limiter
        double throttle = 0.0;
        double brake = 0.0;
        double handbrake = 0.0;
        double clutch = 0.0;
        int gear = 0;
        bool stalled = false;
        bool ranDry = false;
        bool offTrack = false;
    };
    struct Found {
        Immobile why;
        /// It has lasted: the way out is offered
        bool offered = false;

        bool operator==(const Found&) const = default;
    };

    std::optional<Found> update(const Frame& f);
    void reset() { *this = {}; }

private:
    double stopped_ = 0.0;
    double trying_ = 0.0;
    double idle_ = 0.0;
    double stalled_ = 0.0;
    double offRoad_ = 0.0;
    bool stuck_ = false;
};

/// What a tow takes (s), with the crew's repairs
double towSeconds(double repair);

/// A tow: its control held for a second, then its time, then the car goes free
class Tow {
public:
    struct Frame {
        double seconds = 0.0;
        bool offered = false;
        /// Its control is held. One held since before the offer counts from its next press
        bool held = false;
        /// By a button of its own on the screen, which needn't be held
        bool asked = false;
        /// What a tow would take now
        double takes = 0.0;
    };
    struct Step {
        /// Just now: the car goes to its box
        bool started = false;
        /// Just now: it is as new, and free
        bool done = false;
        /// How far its control was held, 0 to 1
        double hold = 0.0;
    };

    Step update(const Frame& f);
    bool under() const { return total_.has_value(); }
    double left() const { return left_; }
    double total() const { return total_.value_or(0.0); }
    /// The run ended
    void cancel() { *this = {}; }

private:
    double held_ = 0.0;
    /// Let go since the offer
    bool armed_ = false;
    double left_ = 0.0;
    std::optional<double> total_;
};

/// For the instruments
struct RecoveryReading {
    std::optional<ImmobileWatch::Found> found;
    /// How far the tow's control was held, 0 to 1, and what the tow would take (s)
    double hold = 0.0;
    double takes = 0.0;
    /// Under tow: what is left of it, and whether it is to a pit box
    std::optional<double> left;
    bool toPits = true;
};

} // namespace lcd
