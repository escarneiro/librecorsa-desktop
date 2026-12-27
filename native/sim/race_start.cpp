#include "sim/race_start.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// The clutch begins to take the car away
constexpr double kBite = 0.5;
/// Below it the engine only keeps itself alive
constexpr double kDrivesAway = 0.2;
/// A car faster than this is its driver's (m/s)
constexpr double kHolds = 1.0;

// So far up the road is a jump start, or a big one (m)
constexpr double kJump = 0.5;
constexpr double kBigJump = 2.5;

// A foot or a hand that has moved; and nobody who takes longer answers the lights (s)
constexpr double kThrottleMoves = 0.05;
constexpr double kClutchMoves = 0.1;
constexpr double kAnswers = 3.0;

/// km/h
constexpr double kPitLimit = 60.0;

bool drivesAway(bool inGear, const LaunchPedals& pedals) {
    return inGear && pedals.clutch < kBite && pedals.throttle > kDrivesAway;
}

} // namespace

std::array<double, 2> launchRevs(const std::optional<std::array<double, 2>>& measured, double limiter) {
    if (measured)
        return *measured;
    const double top = std::isfinite(limiter) && limiter > 0.0 ? limiter : 8000.0;
    return {js::round(top * 0.55), js::round(top * 0.75)};
}

bool GridHold::keeps(double speed, bool inGear, const LaunchPedals& pedals) {
    ready_ = ready_ || !drivesAway(true, pedals);
    return !ready_ || (std::abs(speed) < kHolds && !drivesAway(inGear, pedals));
}

void JumpWatch::watch(double s, double length, std::size_t position) {
    if (!from_) {
        from_ = s;
        position_ = position;
    }
    const double ahead = js::max(0.0, wrapHalf(s - *from_, length));
    if (jumped_) {
        big_ = big_ || ahead >= kBigJump || position < position_;
        return;
    }
    jumped_ = ahead >= kJump;
    big_ = ahead >= kBigJump;
}

bool ReactionWatch::acts(const LaunchPedals& pedals) const {
    return byHand_ ? pedals.clutch < heldClutch_ - kClutchMoves : pedals.throttle > kThrottleMoves;
}

void ReactionWatch::watch(double seconds, bool lit, bool byHand, const LaunchPedals& pedals) {
    if (lit) {
        lit_ = true;
        byHand_ = byHand;
        heldClutch_ = pedals.clutch;
        ready_ = byHand ? pedals.clutch >= kBite : pedals.throttle <= kThrottleMoves;
        since_.reset();
        time_.reset();
        return;
    }
    if (lit_) {
        // They went out in this frame: a move in it came before that
        lit_ = false;
        since_ = ready_ && !acts(pedals) ? std::optional(0.0) : std::nullopt;
        return;
    }
    if (!since_)
        return;
    *since_ += js::max(0.0, seconds);
    if (*since_ > kAnswers) {
        since_.reset();
    } else if (acts(pedals)) {
        time_ = js::round(*since_ * 1000.0);
        since_.reset();
    }
}

double FormationWatch::punish(bool big) {
    const double before = penalty();
    penalised_ = true;
    big_ = big;
    return penalty() - before;
}

double FormationWatch::watch(double seconds, std::optional<double> pace, double speed) {
    // Over the limit (km/h), and for how long (s)
    constexpr double kOver = 3.0;
    constexpr double kFarOver = 15.0;
    constexpr double kOverFor = 1.0;
    constexpr double kFarOverFor = 0.4;
    constexpr double kOverAtGreen = 2.0;
    // Time over it is made good half as fast, so that going on and off the throttle doesn't help
    constexpr double kForgets = 0.5;
    const double now = std::isfinite(speed) ? speed : 0.0;
    if (pace) {
        forming_ = true;
        if (std::isfinite(*pace) && *pace > 0.0)
            limit_ = *pace * 3.6;
        if (!(seconds > 0.0))
            return 0.0;
        const double over = now - limit_;
        const auto count = [seconds](double& sum, bool is) {
            sum = is ? sum + seconds : js::max(0.0, sum - seconds * kForgets);
        };
        count(over_, over > kOver);
        count(farOver_, over > kFarOver);
        if (!big_ && farOver_ >= kFarOverFor)
            return punish(true);
        if (!penalised_ && over_ >= kOverFor)
            return punish(false);
        return 0.0;
    }
    if (!forming_)
        return 0.0;
    forming_ = false;
    over_ = farOver_ = 0.0;
    const double over = now - limit_;
    if (!big_ && over > kFarOver)
        return punish(true);
    if (!penalised_ && over > kOverAtGreen)
        return punish(false);
    return 0.0;
}

Formation::Stage formationStage(double toLine, double speed, double pace, Formation::Stage before) {
    using Stage = Formation::Stage;
    const double usual = js::max(6.0, std::isfinite(pace) && pace > 0.0 ? pace : kPitLimit / 3.6);
    const double leads = std::isfinite(speed) && speed > 1.0 ? speed : usual;
    const double seconds = js::max(0.0, std::isfinite(toLine) ? toLine : 0.0) /
                           js::max(usual * 0.85, js::min(usual * 1.08, leads));
    const Stage now = seconds <= 1.0   ? Stage::One
                      : seconds <= 2.0 ? Stage::Two
                      : seconds <= 3.0 ? Stage::Three
                      : seconds <= 4.2 ? Stage::Ready
                                       : Stage::Rolling;
    return std::max(before, now);
}

FormationGauge formationGauge(double speed, double pace) {
    const double limit = js::max(1.0, std::isfinite(pace) && pace > 0.0 ? pace * 3.6 : kPitLimit);
    const double now = js::max(0.0, std::isfinite(speed) ? speed : 0.0);
    const double over = now - limit;
    FormationGauge out;
    if (over > 0.5)
        out.zone = FormationGauge::Zone::Fast;
    else if (over < -js::max(4.5, limit * 0.1))
        out.zone = FormationGauge::Zone::Slow;
    out.filled = js::max(0.0, js::min(1.0, now / (limit * 1.15)));
    return out;
}

double formationLimit(std::optional<double> pitLimit) {
    return (pitLimit && *pitLimit >= 30.0 && *pitLimit <= 120.0 ? *pitLimit : kPitLimit) / 3.6;
}

} // namespace lcd
