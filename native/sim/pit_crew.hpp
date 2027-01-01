#pragma once

#include "sim/car_damage.hpp"
#include "sim/car_recovery.hpp"
#include "sim/driven_car.hpp"
#include "sim/pit_stop.hpp"

#include <cstdint>
#include <functional>
#include <optional>

namespace lcd {

/// A driven car with what works on it from outside: the pits' limiter and crew, the tow when it can't go on, and what
/// barriers break on it (what the web's `drive-session.ts` does around each step of the car, driven alone)
class PitCrew {
public:
    /// @param car has to live as long
    /// @param chance from 0 to below 1, new each time
    PitCrew(DrivenCar& car, std::function<double()> chance);
    PitCrew(const PitCrew&) = delete;
    PitCrew& operator=(const PitCrew&) = delete;

    /// Drives the car on by some seconds
    /// @param towHeld the tow's control is held
    void drive(double seconds, const PlayerInput& input, bool towHeld = false);

    PitStops& stops() { return stops_; }
    DrivenCar& car() { return car_; }
    /// By the prompt's own button on the screen
    void askTow() { towAsked_ = true; }
    /// Before the car is put on the grid: stops and tows are forgotten, and it is as new
    void newRun();
    /// The car is back at an earlier moment, and as broken as it was then. After it was put there
    void goBack(const CarDamage::Parts& then);
    /// How many there were
    std::uint64_t runs() const { return runs_; }
    /// How hard barriers hit it is its `level`; with that off, the next step repairs it. A hit made by hand, for
    /// trials, costs the car something from the end of the next step on
    CarDamage& damage() { return damage_; }
    /// What a barrier broke in the last `drive`, as `CarDamage::Report::severity`
    std::optional<double> wallBroke() const { return wallBroke_; }
    /// The car was called for speeding in the pit lane just now, once a visit
    bool speeding() const { return speeding_; }
    /// The last `drive` put it elsewhere: into its box or behind the grid
    bool placed() const { return placed_; }

    /// As the last `drive` left it. None on a circuit without a pit lane, unless the limiter is on
    std::optional<PitReading> pit() const;
    std::optional<RecoveryReading> recovery() const;
    /// How far the tow's control was held, 0 to 1
    double towHold() const { return hold_; }
    /// Nothing while it is as new, or only scratched
    const std::optional<DamageReading>& damaged() const { return damaged_; }
    /// The damage has put it out, and there was a moment to see it: time for a new run
    bool wrecked() const;

private:
    void watch(double seconds, const PlayerInput& own, bool towHeld);
    void takeHits(double seconds);
    void repair();

    DrivenCar& car_;
    std::function<double()> chance_;
    PitStops stops_;
    PitReading reading_;
    ImmobileWatch immobile_;
    std::optional<ImmobileWatch::Found> found_;
    Tow tow_;
    double hold_ = 0.0;
    double takes_ = 0.0;
    bool towAsked_ = false;
    /// Before its next step the car goes to its box, or to the back of the grid
    bool toBox_ = false;
    bool toGrid_ = false;

    CarDamage damage_;
    std::optional<DamageReading> damaged_;
    std::optional<double> wallBroke_;
    bool speeding_ = false;
    bool placed_ = false;
    std::uint64_t runs_ = 0;
    /// `DrivenCar::wallImpacts` as far as they were counted
    std::uint64_t hits_ = 0;
    /// For how long it has been out (s)
    double out_ = 0.0;
};

} // namespace lcd
