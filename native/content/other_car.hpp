#pragma once

#include "content/car_driver.hpp"
#include "content/car_extras.hpp"
#include "content/car_lamps.hpp"
#include "content/car_rig.hpp"
#include "content/car_signals.hpp"
#include "content/car_wheels.hpp"
#include "content/headlamps.hpp"
#include "content/stand_in_driver.hpp"
#include "content/tyre_seating.hpp"
#include "sim/car_grime.hpp"
#include "sim/car_pose.hpp"
#include "sim/ground.hpp"
#include "sim/tyre_spray.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace lcd {

// Every car but the player's: what moves on it, from the little that is known of it (the web's
// `poseOpponent`, src/lib/sim/visual-fx.ts). It only looks.

/// The discs of a car whose brakes nobody works out (the web's `BrakeHeatEstimate`, brake-glow.ts)
class BrakeHeat {
public:
    /// @param brake 0 to 1
    /// @param speed m/s
    void advance(double brake, double speed, double seconds);
    /// °C, as CarReadings::brakeTemps
    const std::array<double, kWheels>& temps() const { return temps_; }

private:
    std::array<double, kWheels> temps_{300.0, 300.0, 300.0, 300.0};
};

/// What is known of it in a frame
struct OtherCarNow {
    CarPose pose;
    /// As CarRig::pose takes it
    CarShape shape;
    /// m/s, + forwards
    double speed = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    /// Of its front wheels (rad), + to the left
    double steer = 0.0;
    /// Where they are known, else guessed from its speed
    std::optional<int> gear = std::nullopt;
    std::optional<double> rpm = std::nullopt;
    /// Of its wheels (rad/s), else as fast as it goes
    std::optional<double> wheelSpeed = std::nullopt;
    /// What sticks to its tyres (GrimeSource::tyres)
    std::array<double, kWheels> tyreDirt{};
    /// It flashes its headlamps
    bool flashes = false;
};

/// The gear and the engine's speed that go with a road speed, for the sound of it on a dash or a lamp
int guessedGear(double kmh);
double guessedRpm(double kmh);

/// What the cars of one model share, which has to last as long as they do
struct OtherCarModel {
    const CarRig* rig = nullptr;
    const CarWheels* wheels = nullptr;
    /// These may be missing
    const StandInDriver* standIn = nullptr;
    const Headlamps* headlamps = nullptr;
    const CarExtras* extras = nullptr;
    /// Its instruments, dark
    std::vector<PartGlow> dash;
    /// Of its shadow on the ground (m)
    std::array<double, 2> footprint{};
};

class OtherCar {
public:
    explicit OtherCar(const OtherCarModel& model);

    /// How far from the player's car its tyres are laid on the road, once they are and once they aren't
    static constexpr double kLaidWithin = 15.0;
    static constexpr double kLaidBeyond = 18.0;

    /// What goes on whether or not it is drawn: call it once a frame, before draw()
    void advance(const OtherCarNow& now, double seconds);

    /// Whether it is far enough from the player's car to be drawn plainer (CarLevels::Part::middle): it
    /// changes back only a little nearer. Call it once a frame.
    /// @param low with the Low graphics, from much nearer
    bool plainer(double toPlayer, bool low);

    struct Around {
        /// The weather and the hour; and whether the headlights are on
        CarSurroundings lamps;
        /// How wet the road is, and the rain, 0 to 1
        double wetness = 0.0;
        double rain = 0.0;
        /// Away from the player's car (m)
        double toPlayer = 0.0;
        /// Where the tyres lie, if they are to be laid on it
        Ground* ground = nullptr;
    };
    struct Drawn {
        std::vector<Matrix> nodes;
        std::vector<PartGlow> glow;
        std::vector<PartShare> shares;
        std::vector<ShapedPart> tyres;
        std::vector<TyrePatch> patches;
        /// On the road under the car, for its dirt and its shadow
        Matrix road;
        CarGrime grime;
        CarReadings readings;
    };
    Drawn draw(const OtherCarNow& now, const Around& around, double seconds);

    /// Of the same frame, after draw(): the glare of its lamps, and what a wet road shows of them
    std::vector<LampFlare> flares(const OtherCarNow& now, const Around& around, const Vector3& eye,
                                  double seconds);
    std::vector<RoadLamp> roadLamps(const OtherCarNow& now, const Around& around) const;
    std::optional<RoadBeam> roadBeam(const OtherCarNow& now, const Around& around) const;

    /// The water it throws up, if it is wet and fast enough
    /// @param reach how far from the player's car any is drawn (m)
    std::optional<TyreSpray::Car> sprays(const OtherCarNow& now, const Around& around, double reach) const;

    /// What its lamps and its driver go by
    CarReadings readings(const OtherCarNow& now) const;
    /// How far its wheels have turned (rad), and how far its body leans about its left and about its way
    /// ahead
    double turned() const { return spin_; }
    std::array<double, 2> lean() const { return lean_.value_or(std::array{0.0, 0.0}); }

private:
    Headlamps::Beam beam(const OtherCarNow& now, const Around& around) const;

    const OtherCarModel* model_;
    /// It remembers whether its rims are blurred
    CarWheels wheels_;
    BrakeHeat brakes_;
    /// How far its wheels have turned
    double spin_ = 0.0;
    /// Its body's lean on its springs (rad), once there was a frame
    std::optional<std::array<double, 2>> lean_;
    bool laid_ = false;
    bool plainer_ = false;
    CarDriver::Memory driver_;
    StandInDriver::Memory standIn_;
    CarLamps::Memory lamps_;
    CarExtras::Memory extras_;
    DrawnSpin drawnSpin_;
    TyreSeating seating_;
    CarGrime grime_;
};

} // namespace lcd
