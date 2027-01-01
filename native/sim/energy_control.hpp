#pragma once

/// What a Formula 1 car's motor asks of its battery under the rules of 2026 (the web's `ers-2026.ts`): how
/// much it may help at each speed, how fast that may drop on a straight, and where it is worth helping or
/// charging
namespace lcd {

/// The rules' numbers
struct EnergyLimits {
    /// Out of the battery or into it (W)
    static constexpr double kMost = 350'000.0;
    /// J
    static constexpr double kStore = 4'000'000.0;
    static constexpr double kOvertakeCharge = 500'000.0;
    /// That the power may drop at once (W), and how fast after that (W/s)
    static constexpr double kDrop = 150'000.0;
    static constexpr double kDropRate = 100'000.0;
    /// J that always stay in the battery
    static constexpr double kSpare = 20'000.0;
    /// From this throttle on it helps, more and more up to all of it
    static constexpr double kHelpsFrom = 0.6;
};

/// The most that may drive the car at a speed (km/h), in W
/// @param slow on `EnergyCircuit::slow`
/// @param weaker on `EnergyCircuit::weaker`, once it counts
double mostDriveAt(double speed, bool overtakes, bool slow, bool weaker);
/// The most from which the battery still lasts for a slow enough drop (W)
double lastingDrive(double energy, double dropRate);
/// What a MJ is worth in time here (s), from how long its speed lasts
double worthOfEnergy(double speed, double untilBraking, double mass);

struct EnergyControl {
    /// All that it needs to know in a part of a step
    struct Now {
        double time = 0.0;
        /// km/h
        double speed = 0.0;
        double throttle = 0.0;
        bool shifting = false;
        /// Of the battery, from 0 to 1
        double charge = 0.0;
        bool overtakes = false;
        /// Of what overtaking adds
        double overtakeShare = 1.0;
        bool slow = false;
        /// In a race on `EnergyCircuit::weaker`
        bool weaker = false;
        /// W, and W/s
        double mostDrop = EnergyLimits::kDrop;
        double dropRate = EnergyLimits::kDropRate;
        /// The power may come back here
        bool returns = false;
        /// The driver asks for all there is; in a race no more than it gave, or 150 kW; or only for no drop
        bool boosts = false;
        bool boostCapped = false;
        bool boostHolds = false;
        /// Of the power, by the mode and the gear; and where it makes up for the turbo
        double share = 1.0;
        double fillShare = 1.0;
        double worth = 0.0;
        /// It helps where a MJ is worth more than this, and charges below that. Not a number: it always helps
        double driveAbove = 0.0;
        double chargeBelow = 0.0;
        /// What may still be charged flat out in this lap (J)
        double room = 0.0;
    };

    // ---- Out of it
    /// The most it may make up for the turbo with (W)
    double fill = 0.0;
    /// Since a standing start, until 50 km/h: it doesn't help
    bool starts = false;
    /// Less than asked for: its power drops, or it charges flat out
    bool limited = false;
    /// What the battery gave the motor last (W)
    double last = 0.0;

    /// @return out of the battery, below 0 into it (W)
    double step(const Now& now);
    /// The driver brakes or lifts
    void release();

    // ---- Between two steps
    /// What is left of its power (W)
    double level = 0.0;
    /// Flat out and fast
    bool inPeriod = false;
    /// Until the first drop may go on (s)
    double holds = 0.0;
    bool wasFlatOut = false;
    bool charges = false;
    double charging = 0.0;
    bool chargesNoMore = false;
    bool boostHeld = false;
    double boostFrom = 0.0;
    /// How long with all the throttle (s)
    double flatOut = 0.0;
};

} // namespace lcd
