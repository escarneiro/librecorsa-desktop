#pragma once

#include "core/matrix.hpp"
#include "sim/glass_drops.hpp"
#include "sim/wipers.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// How a car moves, in its own axes, as the drops on its glass feel it: smoothed, from where it is drawn
class GlassMotion {
public:
    void advance(const Matrix& body, double seconds);
    /// m/s and m/s²
    const Vector3& velocity() const { return velocity_; }
    const Vector3& acceleration() const { return acceleration_; }

private:
    Vector3 velocity_;
    Vector3 acceleration_;
    Vector3 inWorld_;
    std::optional<Vector3> before_;
    /// Has had a speed since it last jumped
    bool primed_ = false;
};

/// The water on the glass before the driver (the web's `WindscreenWaterPass`, windscreen-water.ts): on the
/// windscreen and side windows of a closed car, on the visor in an open one. How it looks is
/// render/windscreen_look.hpp's.
class WindscreenWater {
public:
    /// By the picture's quality
    struct Amount {
        std::size_t drops = 2800;
        /// Steps a second
        double pace = 60.0;
        /// Side of the film's patches (m)
        double patch = 0.012;

        static Amount low() { return {400, 30.0, 0.02}; }
        static Amount medium() { return {1600, 60.0, 0.012}; }
        static Amount high() { return {}; }
    };
    void set(const Amount& amount);

    /// A car's windscreen, flattened out
    struct Glass {
        double width = 0.0;
        double height = 0.0;
        /// Along it in the car's axes: to the car's left, and up
        Vector3 across;
        Vector3 up;
        std::vector<WiperBlade> blades;
    };
    /// Another car; none for one without a windscreen
    void setGlass(std::optional<Glass> glass);
    /// Dry again
    void clear();

    /// Where the picture has glass right before the eye
    enum class On { Nothing, Windscreen, Visor };
    struct Frame {
        On on = On::Nothing;
        double seconds = 0.0;
        /// 0 to 1: what falls, and what the cars ahead throw up
        double rain = 0.0;
        double spray = 0.0;
        /// WiperSwitch::phase
        double wiperPhase = 0.0;
        /// From the car's body to the world
        Matrix body{};
        /// The picture's width over its height
        double aspect = 1.0;
    };
    void advance(const Frame& frame);

    /// Nothing while the glass is dry
    On on() const { return shown_; }
    /// The windscreen's or the visor's, each to be drawn where it will be `ahead()` seconds later: they move
    /// in steps, and a running drop would seem to jump
    std::span<const GlassDrop> drops() const { return field().drops(); }
    double ahead() const;
    /// m
    double width() const { return field().width(); }
    double height() const { return field().height(); }
    /// Between the windscreen's drops
    const GlassFilm& film() const { return film_; }
    /// Whether the drops or the film changed in the last frame
    bool changed() const { return changed_; }

    struct Sides {
        /// 0 to 1
        double wet = 0.0;
        /// How far back their beads have slid (m), and how drawn out they are
        double slid = 0.0;
        double stretch = 0.0;
    };
    /// A closed car's side windows
    const Sides& sides() const { return sides_; }

    /// For each blade: where it is and where its stroke began (degrees), and how fast it goes on average
    /// (rad/s)
    struct BladeNow {
        double degrees = 0.0;
        double strokeFrom = 0.0;
        double pace = 0.0;
    };
    std::span<const BladeNow> bladesNow() const { return bladesNow_; }
    const std::optional<Glass>& glass() const { return glass_; }

private:
    GlassDrops& field() { return shown_ == On::Visor ? visor_ : drops_; }
    const GlassDrops& field() const { return shown_ == On::Visor ? visor_ : drops_; }
    void wetSides(const Frame& frame);
    void turnBlades(const Frame& frame);
    void stepGlass(double seconds, const Frame& frame, const WiperSweep* sweep);
    void stepVisor(double seconds, const Frame& frame);

    Amount amount_;
    std::optional<Glass> glass_;
    GlassDrops drops_{GlassDrops::On::Windscreen, Amount{}.drops, 1.4, 0.7};
    GlassDrops visor_{GlassDrops::On::Visor, 140, 0.178, 0.1};
    GlassFilm film_{1.4, 0.7, Amount{}.patch};
    GlassMotion motion_;
    On shown_ = On::Nothing;
    /// The view of the last frame, whether or not it had water
    On view_ = On::Nothing;
    /// The view has had its first water
    bool primed_ = false;
    bool changed_ = false;
    /// Not yet stepped
    double left_ = 0.0;
    double secondsDry_ = 0.0;
    Sides sides_;
    /// The phase that the blades have wiped to
    std::optional<double> wipedTo_;
    double phaseShown_ = 0.0;
    /// Phases a second
    double phasePace_ = 0.0;
    std::vector<BladeNow> bladesNow_;
};

} // namespace lcd
