#include "sim/wheel_debris.hpp"

#include <span>

namespace lcd {

namespace {

using Colour = std::array<double, 3>;
constexpr std::array<Colour, 4> kStones{
    {{0.22, 0.2, 0.17}, {0.3, 0.27, 0.22}, {0.16, 0.15, 0.13}, {0.36, 0.32, 0.26}}};
constexpr std::array<Colour, 2> kEarth{{{0.07, 0.045, 0.025}, {0.1, 0.07, 0.04}}};
constexpr std::array<Colour, 2> kBlades{{{0.05, 0.12, 0.025}, {0.08, 0.17, 0.035}}};
constexpr Colour kMud{0.045, 0.032, 0.022};
constexpr Colour kGravelDust{0.42, 0.38, 0.3};
constexpr Colour kEarthDust{0.28, 0.19, 0.1};
constexpr Colour kPavedDust{0.49, 0.45, 0.38};

/// Of one kind in one frame, however long it took
constexpr double kMostAtOnce = 4.0;
/// Of the stones, the share that lie a while where they land
constexpr double kLies = 0.1;
/// A tread faster than this adds nothing (m/s)
constexpr double kMostSpin = 25.0;

/// Throws one wheel's pieces. Chance is asked in the web's order: every call is a statement of its own where
/// it matters.
class Thrower {
public:
    Thrower(const WheelDebris::Wheel& wheel, double wet, const std::function<double()>& random,
            WheelDebris::Sink& sink)
        : wheel_(wheel), speed_(js::hypot(wheel.speedX, wheel.speedZ)), wet_(wet),
          spin_(js::min(wheel.spin, kMostSpin)), random_(random), sink_(sink) {}

    double speed() const { return speed_; }

    void stone() {
        Chunk c;
        const double up = js::min(7.0, 1.5 + random_() * (1.5 + 0.08 * speed_ + 0.15 * spin_));
        fling(c.at, c.speed, 0.85, 1.0 + 3.0 * wheel_.slide + 0.55 * spin_, up, 1.6 + 3.0 * wheel_.slide);
        c.colour = pick(kStones);
        // Darker when wet
        const double shade = 1.0 - 0.35 * js::min(1.0, wet_ * 2.0);
        for (double& part : c.colour)
            part *= shade;
        const double large = random_();
        const double larger = random_();
        c.size = 0.018 + 0.03 * large * larger;
        c.size += 0.012 * random_();
        c.bounce = 0.38;
        c.drag = 0.6;
        if (random_() < kLies)
            c.life = 3.0 + 1.5 * random_();
        else
            c.life = 0.8 + 0.6 * random_();
        send(c, 0.06);
    }

    void clod() {
        Chunk c;
        c.kind = Chunk::Kind::Clod;
        const double up = js::min(6.0, 1.2 + random_() * (1.2 + 0.06 * speed_));
        fling(c.at, c.speed, 0.8, 1.0 + 2.5 * wheel_.slide + 0.4 * spin_, up, 1.4 + 2.5 * wheel_.slide);
        c.colour = pick(kEarth);
        c.size = 0.03 + 0.04 * random_();
        c.bounce = 0.12;
        c.drag = 0.3;
        c.life = 1.2 + 0.8 * random_();
        send(c, 0.06);
    }

    void blade() {
        Chunk c;
        c.kind = Chunk::Kind::Blade;
        const double up = js::min(6.0, 1.4 + random_() * (1.4 + 0.06 * speed_));
        fling(c.at, c.speed, 0.7, 1.0 + 2.0 * wheel_.slide, up, 1.8 + 2.0 * wheel_.slide);
        c.colour = pick(kBlades);
        c.size = 0.035 + 0.035 * random_();
        c.bounce = 0.05;
        // Light and flat: the air takes it
        c.drag = 2.2;
        c.life = 1.0 + 0.7 * random_();
        send(c, 0.08);
    }

    void mud() {
        Chunk c;
        c.kind = Chunk::Kind::Clod;
        const double up = js::min(7.0, 1.6 + random_() * (1.6 + 0.08 * speed_));
        fling(c.at, c.speed, 0.85, 1.0 + 3.0 * wheel_.slide + 0.6 * spin_, up, 1.8 + 2.5 * wheel_.slide);
        c.colour = kMud;
        c.colour[0] *= 0.8 + 0.4 * random_();
        c.colour[1] *= 0.8 + 0.4 * random_();
        c.size = 0.012 + 0.025 * random_();
        c.bounce = 0.04;
        c.drag = 0.4;
        c.life = 0.9 + 0.6 * random_();
        send(c, 0.06);
    }

    void dust(const Colour& colour, double alpha, double starts, double ends, double life) {
        Puff p{.at = {},
               .speed = {},
               .starts = starts,
               .ends = ends,
               .life = life,
               .colour = colour,
               .alpha = alpha};
        const double up = 0.8 + random_() * 0.9;
        fling(p.at, p.speed, 0.65, 0.0, up, 1.6);
        p.at.y = wheel_.ground + 0.15;
        sink_.add(p);
    }

    void mudSpray() {
        Puff p{.at = {}, .speed = {}, .starts = 0.2, .ends = 0.9, .life = 0.55, .colour = kMud, .alpha = 0.3};
        for (double& part : p.colour)
            part *= 1.6;
        const double up = 1.2 + random_() * 1.2;
        fling(p.at, p.speed, 0.7, 1.0 + 2.0 * wheel_.slide, up, 1.4);
        p.at.y = wheel_.ground + 0.12;
        sink_.add(p);
    }

private:
    /// What leaves the back of a rolling tyre keeps most of the car's speed, and the tread lifts it
    void fling(Vector3& at, Vector3& speed, double carried, double backwards, double up, double spread) {
        speed.x = wheel_.speedX * carried - wheel_.aheadX * backwards + (random_() - 0.5) * spread;
        speed.z = wheel_.speedZ * carried - wheel_.aheadZ * backwards + (random_() - 0.5) * spread;
        speed.y = up;
        at.x = wheel_.x - wheel_.aheadX * 0.3 + (random_() - 0.5) * 0.2;
        at.z = wheel_.z - wheel_.aheadZ * 0.3 + (random_() - 0.5) * 0.2;
    }
    Colour pick(std::span<const Colour> from) {
        return from[static_cast<std::size_t>(random_() * static_cast<double>(from.size()))];
    }
    void send(Chunk& chunk, double over) {
        chunk.ground = wheel_.ground + 0.02;
        chunk.at.y = wheel_.ground + over;
        sink_.add(chunk);
    }

    const WheelDebris::Wheel& wheel_;
    double speed_;
    double wet_;
    double spin_;
    const std::function<double()>& random_;
    WheelDebris::Sink& sink_;
};

} // namespace

void WheelDebris::advance(const Wheel& wheel, double seconds, double wet, const Rates& rates,
                          const std::function<double()>& random, Sink& sink) {
    Thrower throws(wheel, wet, random, sink);
    const bool loose = wheel.on == Under::Gravel || wheel.on == Under::Grass;
    if (!(seconds > 0.0) || (!loose && wheel.on != Under::Paved) ||
        (throws.speed() < 2.0 && wheel.spin < 3.0)) {
        reset();
        return;
    }
    const double dry = 1.0 - smoothStep(wet, 0.05, 0.25);
    /// How much the tread churns: rolling fast, sliding, spinning
    const double churn = 0.35 * smoothStep(throws.speed(), 2.0, 30.0) + 0.9 * wheel.slide +
                         0.8 * js::min(1.0, wheel.spin / 12.0);
    const double dusty = js::min(1.2, churn);
    const auto owe = [&](double& owed, double each) { owed = js::min(kMostAtOnce, owed + seconds * each); };

    if (wheel.on == Under::Paved) {
        chunks_ = blades_ = 0.0;
        owe(puffs_, 6.0 * dry * smoothStep(wheel.slide, 0.7, 1.0) * rates.small);
        for (; puffs_ >= 1.0; puffs_--)
            throws.dust(kPavedDust, 0.12, 0.3, 1.6, 0.9);
        return;
    }
    if (wheel.on == Under::Gravel) {
        owe(chunks_, 28.0 * churn * (1.0 - 0.3 * (1.0 - dry)) * rates.chunks);
        for (; chunks_ >= 1.0; chunks_--)
            throws.stone();
        blades_ = 0.0;
        owe(puffs_, 22.0 * dry * dusty * rates.small);
        for (; puffs_ >= 1.0; puffs_--) {
            const double life = 1.3 + 0.5 * random();
            throws.dust(kGravelDust, 0.26, 0.45, 2.4 + 1.2 * js::min(1.0, churn), life);
        }
        return;
    }
    const double wetness = 1.0 - dry;
    owe(chunks_, (16.0 * dry + 26.0 * wetness) * churn * rates.chunks);
    for (; chunks_ >= 1.0; chunks_--) {
        if (random() < wetness)
            throws.mud();
        else
            throws.clod();
    }
    owe(blades_, (20.0 * dry + 6.0 * wetness) * churn * rates.small);
    for (; blades_ >= 1.0; blades_--)
        throws.blade();
    owe(puffs_, (10.0 * dry + 8.0 * wetness) * dusty * rates.small);
    for (; puffs_ >= 1.0; puffs_--) {
        if (random() < wetness)
            throws.mudSpray();
        else
            throws.dust(kEarthDust, 0.16, 0.35, 1.7, 0.8);
    }
}

} // namespace lcd
