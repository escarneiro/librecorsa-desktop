#include "sim/windscreen_water.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;

/// A longer frame is taken as this (s)
constexpr double kLongestFrame = 0.1;
/// In one frame; what a long one has over that is let go
constexpr double kMostSteps = 4.0;
/// Glass that comes into view in the rain is as wet as after this many steps, each this long (s)
constexpr double kPrimingSteps = 24.0;
constexpr double kPrimingStep = 0.1;
/// Drops running faster are drawn where they are in every frame, between the steps too (m/s)
constexpr double kRuns = 0.02;

/// A car that went faster than this was put elsewhere (m/s)
constexpr double kJump = 120.0;
constexpr double kMostFelt = 40.0;

/// Glass is wet from this on
constexpr double kRain = 0.01;
constexpr double kSpray = 0.02;

/// The drops of a visor are on a patch this tall, which fills the picture (m)
constexpr double kVisorHeight = 0.1;
/// The air in an open cockpit goes this much of the car's speed
constexpr double kCockpitAir = 0.33;

constexpr double kGravity = 9.81;
/// Sideways the drops feel more than there is, so that corners are seen on the glass
constexpr double kSideways = 1.65;

} // namespace

void GlassMotion::advance(const Matrix& body, double seconds) {
    const Vector3 at = column(body, 3);
    if (!before_ || seconds <= 0.0) {
        before_ = at;
        return;
    }
    const Vector3 speed = (at - *before_) / seconds;
    before_ = at;
    if (lengthSquared(speed) > kJump * kJump) {
        primed_ = false;
        return;
    }
    // From standing to the first speed it sees there is no acceleration
    if (!primed_) {
        primed_ = true;
        inWorld_ = speed;
    }
    const Vector3 last = inWorld_;
    inWorld_ = lerp(inWorld_, speed, 1.0 - js::exp(-seconds * 12.0));
    const Quaternion back = inverted(rotationOf(body));
    velocity_ = rotated(inWorld_, back);
    Vector3 felt = rotated((inWorld_ - last) / seconds, back);
    if (const double size = length(felt); size > kMostFelt)
        felt = felt / size * kMostFelt;
    acceleration_ = lerp(acceleration_, felt, 1.0 - js::exp(-seconds * 6.0));
}

void WindscreenWater::set(const Amount& amount) {
    amount_ = amount;
    drops_ = GlassDrops(GlassDrops::On::Windscreen, amount.drops, drops_.width(), drops_.height());
    film_.resize(drops_.width(), drops_.height(), amount.patch);
    primed_ = false;
}

void WindscreenWater::setGlass(std::optional<Glass> glass) {
    glass_ = std::move(glass);
    clear();
    primed_ = false;
    wipedTo_.reset();
    motion_ = {};
    bladesNow_.clear();
    if (!glass_)
        return;
    drops_.resize(glass_->width, glass_->height);
    film_.resize(glass_->width, glass_->height, amount_.patch);
}

void WindscreenWater::clear() {
    drops_.clear();
    visor_.clear();
    film_.clear();
    sides_.wet = 0.0;
}

double WindscreenWater::ahead() const {
    return std::min(left_, 1.0 / amount_.pace);
}

void WindscreenWater::advance(const Frame& from) {
    Frame frame = from;
    frame.seconds = std::clamp(frame.seconds, 0.0, kLongestFrame);
    const double seconds = frame.seconds;
    motion_.advance(frame.body, seconds);
    if (frame.on == On::Windscreen && !glass_)
        frame.on = On::Nothing;
    if (frame.on != view_)
        primed_ = false;
    view_ = shown_ = frame.on;
    changed_ = false;

    const bool wets = frame.rain > kRain || frame.spray > kSpray;
    wetSides(frame);
    secondsDry_ = wets ? 0.0 : secondsDry_ + seconds;
    const bool onScreen = shown_ == On::Windscreen;
    const bool water = !drops().empty() || (onScreen && (film_.wettest() > 0.01 || sides_.wet > 0.01));
    if (shown_ == On::Nothing || (!wets && !water)) {
        shown_ = On::Nothing;
        return;
    }

    const bool priming = !primed_ && wets;
    primed_ = true;
    const double step = 1.0 / amount_.pace;
    left_ += seconds;
    double steps = std::floor(left_ / step + 1e-6);
    if (priming) {
        steps = kPrimingSteps;
        left_ = 0.0;
        wipedTo_.reset();
    } else {
        left_ -= steps * step;
        if (steps > kMostSteps) {
            steps = kMostSteps;
            left_ = 0.0;
        }
    }
    // The blades wipe in every frame, up to where they are drawn
    std::vector<WiperSweep> sweeps;
    if (onScreen) {
        if (const auto before = std::exchange(wipedTo_, frame.wiperPhase))
            sweeps =
                sweepsBetween(glass_->blades, *before, frame.wiperPhase, drops_.width(), drops_.height());
        turnBlades(frame);
    }
    const bool stepped = steps > 0.0 || !sweeps.empty();
    const bool running = field().anyFasterThan(kRuns);
    changed_ = stepped || running;
    if (!stepped)
        return;
    // One sweep goes with the last step. With none in this frame, or with a blade that turned round in it,
    // each is a step in no time.
    const bool together = steps > 0.0 && sweeps.size() == 1;
    for (double s = 0.0; s < steps; s++) {
        const double lasts = priming ? kPrimingStep : step;
        if (onScreen)
            stepGlass(lasts, frame, together && s == steps - 1.0 ? &sweeps[0] : nullptr);
        else
            stepVisor(lasts, frame);
    }
    if (!together)
        for (const WiperSweep& sweep : sweeps)
            stepGlass(0.0, frame, &sweep);
    if (onScreen)
        film_.pack();
}

void WindscreenWater::wetSides(const Frame& frame) {
    const double air = std::max(0.0, motion_.velocity().z);
    const double wets = view_ == On::Windscreen ? std::clamp(1.3 * frame.rain + 0.8 * frame.spray, 0.0, 1.0) *
                                                      (1.0 - 0.4 * smoothStep(air, 20.0, 60.0))
                                                : 0.0;
    // Wet within seconds, dry within a quarter of a minute
    sides_.wet += (wets - sides_.wet) * (1.0 - js::exp(-frame.seconds / (wets > sides_.wet ? 3.0 : 15.0)));
    if (sides_.wet < 0.005 && !(wets > 0.0))
        sides_.wet = 0.0;
    sides_.slid = std::fmod(sides_.slid + frame.seconds * 0.9 * smoothStep(air, 8.0, 45.0), 10000.0);
    sides_.stretch = 2.5 * smoothStep(air, 12.0, 50.0);
}

void WindscreenWater::turnBlades(const Frame& frame) {
    const double phase = frame.wiperPhase;
    if (frame.seconds > 0.0) {
        const double gone = phase - phaseShown_ - std::floor(phase - phaseShown_);
        phasePace_ += (gone / frame.seconds - phasePace_) * std::min(1.0, frame.seconds * 8.0);
    }
    phaseShown_ = phase;
    bladesNow_.clear();
    for (const WiperBlade& blade : glass_->blades)
        bladesNow_.push_back(
            {blade.degreesAt(phase), blade.strokeFrom(phase), blade.travel() * phasePace_ * kPerDegree});
}

void WindscreenWater::stepGlass(double seconds, const Frame& frame, const WiperSweep* sweep) {
    const double ahead = std::max(0.0, motion_.velocity().z);
    const Vector3 felt =
        rotated({0.0, -kGravity, 0.0}, inverted(rotationOf(frame.body))) - motion_.acceleration();
    const DropForces forces{dot(felt, glass_->across) * kSideways, dot(felt, glass_->up), ahead};
    // A car drives into more rain the faster it goes
    const double meets = 1.0 + ahead / 14.0;
    const double landing =
        drops_.width() * drops_.height() * (frame.rain * 60.0 * meets + frame.spray * 120.0);
    const double air = (ahead / 40.0) * (ahead / 40.0);
    const GlassDrying drying = glassDrying(secondsDry_);
    drops_.step(seconds, landing * seconds, frame.spray > frame.rain ? 0.7 : 1.0, forces, sweep,
                drying.drops);
    film_.step(seconds, frame.rain * 0.45 * meets + frame.spray * 0.9, air + drying.film, sweep);
}

void WindscreenWater::stepVisor(double seconds, const Frame& frame) {
    const double width = frame.aspect * kVisorHeight;
    if (std::abs(visor_.width() - width) > 0.001)
        visor_.resize(width, kVisorHeight);
    const double ahead = std::max(0.0, motion_.velocity().z);
    const double landing = frame.rain * (2.0 + ahead * 0.8) + frame.spray * 20.0;
    visor_.step(seconds, landing * seconds, 1.0, {0.0, -0.6, ahead * kCockpitAir}, nullptr);
}

} // namespace lcd
