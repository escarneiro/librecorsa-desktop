#pragma once

#include "content/body_floor.hpp"
#include "content/car_lamps.hpp"
#include "content/car_look.hpp"
#include "content/model.hpp"
#include "core/matrix.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// A lamp's light on what is before it, in the world
struct LampSpot {
    Vector3 position;
    Vector3 direction;
    /// Linear, at 1 m
    std::array<double, 3> light{};
    /// Where nothing is left of it (m)
    double range = 0.0;
    // Cosines of the angle where its light ends, and of the one where that begins
    double edge = 0.0;
    double whole = 0.0;
};

/// A lamp that a wet road mirrors, in the world
struct RoadLamp {
    Vector3 at;
    /// Linear, at 1 m
    std::array<double, 3> light{};
    /// Of the lamp itself (m): a large one's streak is broader and dimmer
    double radius = 0.0;
    /// Where it shines, and the cosine of the angle where that ends; none for all around
    std::optional<Vector3> aim{};
    double edge = -2.0;
};

/// A beam that lights a wet road, in the world: one for both of a car's headlamps
struct RoadBeam {
    Vector3 at;
    Vector3 aim;
    /// At 1 m, and where nothing is left of it (m)
    double strength = 0.0;
    double range = 0.0;
};

/// A car's headlamps, and the glare of its lamps: the web's `car-headlights.ts`. Where they are is what the
/// car's mod says (`extFx`), or else its class's usual places. Unlike the web's, a lamp among those the mod
/// lists only counts as a headlamp if it is at the front of the car, and as a tail lamp if it is at its back
/// and shines with the headlights or the brakes: mods list the lamps of the dash with them, which there move
/// the beams into the cabin. And a listed colour is only that: how strong the beams are doesn't depend on it.
class Headlamps {
public:
    enum class Beam {
        Dark,
        Low,
        /// A flash
        High
    };

    /// Without any
    Headlamps() = default;
    /// @param lamps the model's
    /// @param classId ModCar::classId
    /// @param middle CarShape::middle
    /// @param seat as CarRig takes it
    /// @param plan where they are, if that was measured
    Headlamps(const Model& model, const CarLamps& lamps, const std::string& classId, double middle,
              const BodySeat& seat, const LampPlan* plan = nullptr);

    /// Gives the headlamps' glass a picture of the parts that light up, for a car whose own doesn't say
    void lightParts(Model& model, std::span<const LampIsland> islands);

    /// Whether the car has headlamps: a formula car doesn't
    bool any() const { return any_; }
    Beam beam(bool on, bool flash) const {
        return !any_ ? Beam::Dark : flash ? Beam::High : on ? Beam::Low : Beam::Dark;
    }

    /// @param axes from them to the world: CarRig::axes
    /// @param twin each lamp's own, not one for both
    std::vector<LampSpot> spots(Beam beam, const Matrix& axes, bool twin) const;
    /// @param on whether the headlights, and with them the tail lamps, are on
    /// @param eye who looks
    /// @param fromCar from a view on the car itself: its headlamps' glare isn't seen
    std::vector<LampFlare> flares(Beam beam, bool on, bool braking, const Matrix& axes, const Vector3& eye,
                                  bool fromCar) const;
    /// What a wet road mirrors of its tail lamps: one for each side, and one for the middle
    std::vector<RoadLamp> roadLamps(bool on, bool braking, const Matrix& axes) const;
    /// What lights a wet road, if anything does
    std::optional<RoadBeam> roadBeam(Beam beam, const Matrix& axes) const;
    /// The lamps' glass, for those that `lamps` doesn't light
    /// @param lit they shine without a beam, as on the title screen
    std::vector<PartGlow> glass(Beam beam, bool lit) const;

    /// In Model::materials: dark glass before the lamps, which would hide them. The web draws it with
    /// `kClearCover` for its opacity
    const std::vector<std::size_t>& covers() const { return covers_; }

private:
    struct Place {
        Vector3 at;
        double size = 0.0;
    };
    struct Glass {
        std::size_t node;
        std::size_t part;
        /// Its own emissive texture gives the colour
        bool pictured;
        /// It has one of the parts that light up (lightParts)
        bool parts = false;
    };

    /// Before the lamp, and where it is aimed, in the car's axes
    static Vector3 lifted(const Vector3& lamp);
    static Vector3 aimOf(const Vector3& lamp, double toSide, bool high);

    void placeFront(const std::vector<Place>& lamps);
    void placeRear(const std::vector<Place>& lamps);

    bool any_ = false;
    std::array<double, 3> colour_{};
    double intensity_ = 0.0;
    double range_ = 0.0;
    /// Half the cone, and how much of that is its soft edge
    double angle_ = 0.0;
    double softness_ = 0.0;
    /// How far apart the two beams have drawn at the aim (m)
    double aimSpread_ = 0.0;
    double halfWidth_ = 0.0;
    double height_ = 0.0;
    double front_ = 0.0;
    double flareSize_ = 0.0;
    /// The left one's and the right one's
    std::array<Vector3, 2> twins_{};
    std::vector<Place> frontFlares_;
    std::vector<Place> rearFlares_;
    double rearFlareSize_ = 0.0;
    std::array<double, 3> rearColour_{};
    std::vector<Glass> glass_;
    std::vector<std::size_t> covers_;
};

inline constexpr double kClearCover = 0.12;

} // namespace lcd
