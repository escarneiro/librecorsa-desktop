#include "sim/online_contact.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

// Of a car that was just put down (s), and of one that nobody drives (s, m/s)
constexpr double kJustPut = 3.0;
constexpr double kAwayAfter = 8.0;
constexpr double kAwaySpeed = 1.5;

// A hazard: nearly standing (m/s, and as a share of what the car usually does there), or backwards (m/s)
constexpr double kSlow = 9.0;
constexpr double kSlowShare = 0.55;
constexpr double kWrongWay = 3.0;
// So long until the others are told, and until it lets them through; and back (s)
constexpr double kToldAfter = 0.4;
constexpr double kLetsAfter = 0.7;
constexpr double kSolidAfter = 1.5;
constexpr double kUntoldAfter = 1.9;

// Closing faster than this is ramming: for who is hit, and for who hits (m/s); lower into the back without
// braking
constexpr double kRamHit = 11.0;
constexpr double kRamHits = 14.0;
constexpr double kPuntHit = 5.0;
constexpr double kPuntHits = 7.0;
constexpr double kOffBrake = 0.1;
/// The other's centre within this of the way it goes (m)
constexpr double kInLine = 1.2;
// Foreseen so long before, and from no further (s, m)
constexpr double kForeseen = 0.4;
constexpr double kFarthest = 30.0;
/// Centres of two cars in line that touch (m)
constexpr double kTouching = 5.0;

constexpr double kLongestTruce = 6000.0;
constexpr double kCountFrom = 3.0;
constexpr double kCountSlowest = 5.0;

// A touch with a foreseen car: parted no faster (m/s), a slack (m), and no touch at all under this depth (m)
constexpr double kParting = 1.5;
constexpr double kSlack = 0.02;
constexpr double kLeastDepth = 0.03;
constexpr double kBounce = 0.1;

/// Straight into the back of the other with the brake off
/// @param to one long, towards it
bool punts(const GuardBody& striker, GroundPoint to, double away) {
    if (!striker.brake || *striker.brake >= kOffBrake)
        return false;
    const double speed = js::hypot(striker.velocity.x, striker.velocity.z);
    if (speed < 1e-3)
        return false;
    const double straight = (striker.velocity.x * to.x + striker.velocity.z * to.z) / speed;
    return straight > 0.0 && away * std::sqrt(js::max(0.0, 1.0 - straight * straight)) < kInLine;
}

} // namespace

void OwnSafety::put(double now) {
    until_ = std::max(until_, now + kJustPut);
    overlaps_ = true;
    away_ = 0.0;
}

void OwnSafety::clear() {
    until_ = -1e300;
    overlaps_ = false;
}

OwnSafety::Why OwnSafety::update(const Now& it) {
    const bool counts = !it.paused && !it.heldOnGrid && !it.driven && it.speed < kAwaySpeed;
    away_ = counts ? away_ + js::max(0.0, it.seconds) : 0.0;
    const bool justPut = it.now < until_;
    if (!justPut && it.nearest > kClearApart)
        overlaps_ = false;
    if (it.paused)
        return Why::Paused;
    if (it.inPits)
        return Why::Pits;
    if (justPut || overlaps_)
        return Why::JustPut;
    return away_ >= kAwayAfter ? Why::Away : Why::None;
}

void OwnHazard::update(double seconds, const Now& it) {
    if (!(seconds > 0.0))
        return;
    if (s_ && it.lapLength > 0.0) {
        double moved = it.s - *s_;
        if (moved > it.lapLength / 2.0)
            moved -= it.lapLength;
        else if (moved < -it.lapLength / 2.0)
            moved += it.lapLength;
        // Its place may jump, where a circuit crosses itself: that says nothing
        if (const double along = moved / seconds; std::abs(along) <= it.speed * 1.5 + 5.0)
            along_ = along;
    }
    s_ = it.s;

    const auto slow = [&] {
        if (!(it.speed < kSlow))
            return false;
        const std::optional<double> usual = it.usual ? it.usual() : std::nullopt;
        return it.speed < (usual && *usual > 0.0 ? js::min(kSlow, kSlowShare * *usual) : kSlow);
    };
    if (it.offTrack || slow() || along_ < -kWrongWay) {
        cause_ += seconds;
        clear_ = 0.0;
        told_ = told_ || cause_ >= kToldAfter;
        lets_ = lets_ || cause_ >= kLetsAfter;
    } else {
        clear_ += seconds;
        cause_ = 0.0;
        lets_ = lets_ && clear_ < kSolidAfter;
        told_ = told_ && clear_ < kUntoldAfter;
    }
}

bool PairGuard::update(const GuardBody& own, const GuardBody& other, bool ownLets, bool otherIsHazard) {
    const double x = other.at.x - own.at.x;
    const double z = other.at.z - own.at.z;
    const double away = js::hypot(x, z);
    bool ram = false;
    if (away > 0.01 && away < kFarthest) {
        const GroundPoint to{x / away, z / away};
        // Each one's speed towards the other: whoever drives in harder hits
        const double mine = own.velocity.x * to.x + own.velocity.z * to.z;
        const double theirs = -(other.velocity.x * to.x + other.velocity.z * to.z);
        const double closing = mine + theirs;
        const bool hits = mine > theirs;
        const bool punt = hits ? punts(own, to, away) : punts(other, {-to.x, -to.z}, away);
        const double most = hits ? (punt ? kPuntHits : kRamHits) : (punt ? kPuntHit : kRamHit);
        ram = closing > most && away - kTouching < closing * kForeseen;
    }
    if (ram)
        rammed_ = true;
    if (ram || ownLets || otherIsHazard) {
        apart_ = true;
    } else if (away > kClearApart) {
        apart_ = false;
        rammed_ = false;
    }
    return apart_;
}

bool ContactGuard::keepsApart(const std::string& peer, const GuardBody& me, const GuardBody& other,
                              bool otherIsHazard) {
    return pairs_[peer].update(me, other, own.lets(), otherIsHazard);
}

bool ContactGuard::rammed(std::string_view peer) const {
    const auto found = pairs_.find(peer);
    return found != pairs_.end() && found->second.rammed();
}

bool ClearHold::holds(const std::string& peer, GroundPoint own, GroundPoint other) {
    if (clear_.contains(peer))
        return false;
    if (js::hypot(other.x - own.x, other.z - own.z) <= kClearApart)
        return true;
    clear_.insert(peer);
    return false;
}

bool LappedPairs::lets(const std::string& first, double a, const std::string& second, double b, double lap) {
    // m: the one that laps so far behind the other, or ahead of it; and once they do, so far
    constexpr double kBehind = 90.0;
    constexpr double kAhead = 15.0;
    constexpr double kStaysBehind = 125.0;
    constexpr double kStaysAhead = 40.0;
    const std::pair<std::string, std::string> pair = std::minmax(first, second);
    const double lead = std::abs(a - b);
    bool now = false;
    if (lap > 0.0 && std::isfinite(lead) && lead >= 0.5 * lap) {
        const double gap = wrap(lead + lap / 2.0, lap) - lap / 2.0;
        now = (gap >= -kBehind && gap <= kAhead) ||
              (on_.contains(pair) && gap >= -kStaysBehind && gap <= kStaysAhead);
    }
    if (now)
        on_.insert(pair);
    else
        on_.erase(pair);
    return now;
}

bool inOpeningTruce(double distance, double lapLength) {
    return distance < js::min(lapLength, kLongestTruce);
}

std::optional<int> truceCountdown(double distance, double speed, double lapLength) {
    const double left = js::min(lapLength, kLongestTruce) - distance;
    if (!(left > 0.0))
        return std::nullopt;
    const double seconds = left / js::max(kCountSlowest, std::isfinite(speed) ? speed : 0.0);
    return seconds <= kCountFrom ? std::optional(std::max(1, static_cast<int>(std::ceil(seconds))))
                                 : std::nullopt;
}

TouchVerdict judgeTouch(const TouchRules& rules, const TouchRules::Other& other,
                        const std::optional<TouchRules::Race>& race) {
    constexpr TouchVerdict kThrough{.solid = false, .ghost = true};
    if (rules.ghosts || (race && !race->same))
        return kThrough;
    // On the grid nobody moves
    if (race && !race->racing)
        return {};
    if ((race && (race->finished || !race->open)) || rules.ownLets || other.silent || other.faltering ||
        other.hazard || other.inPits || !other.ready)
        return kThrough;
    if (race && race->keptApart)
        return {.solid = false, .ghost = race->rammed};
    return {.solid = true, .ghost = false};
}

std::optional<Shove> shoveFrom(const ContactBody& own, const ContactBody& other, double seconds) {
    const std::optional<CarContact> hit = contactOf(own, other, kBounce);
    if (!hit || hit->depth <= kLeastDepth)
        return std::nullopt;
    // So that some pictures of it don't throw the car aside
    const double apart = js::min(js::max(0.0, 0.5 * hit->depth - kSlack), kParting * js::max(0.0, seconds));
    Shove out = hit->shoves[0];
    out.move = {-hit->normal.x * apart, -hit->normal.z * apart};
    return heldBack(out, 0.0);
}

} // namespace lcd
