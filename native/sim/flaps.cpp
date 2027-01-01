#include "sim/flaps.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// From this wetness on they stay shut
constexpr double kTooWet = 0.25;
/// A press this far before a stretch is kept for it (m), and for how long (s)
constexpr double kReach = 250.0;
constexpr double kMostWait = 12.0;
/// As far as a car drives in a step, of a lap
constexpr double kMostDriven = 0.05;
/// Of a lap, that rounding may leave between two windows
constexpr double kTouching = 1e-9;
/// On a slippery road each stretch begins so much later (m)
constexpr double kLater = 50.0;
/// For `Flaps::earned`
constexpr std::size_t kMostZones = 64;

double wrapped(double x) {
    return std::fmod(std::fmod(x, 1.0) + 1.0, 1.0);
}

/// @param later the window begins by so much of the lap later, or is gone when it is no longer than that
bool isInsideLater(const LapWindow& window, double at, double later) {
    if (later <= 0.0)
        return isInside(window, at);
    return wrapped(window.end - window.start) > later &&
           isInside({wrapped(window.start + later), window.end}, at);
}

} // namespace

bool isInside(const LapWindow& window, double at) {
    return window.start <= window.end ? at >= window.start && at <= window.end
                                      : at >= window.start || at <= window.end;
}

std::vector<LapWindow> joined(std::span<const LapWindow> windows) {
    // Those over the line are two pieces at first
    std::vector<LapWindow> pieces;
    for (const LapWindow& window : windows) {
        const double start = wrapped(window.start);
        const double end = window.end >= 1.0 ? 1.0 : wrapped(window.end);
        if (start <= end) {
            pieces.push_back({start, end});
        } else {
            pieces.push_back({start, 1.0});
            pieces.push_back({0.0, end});
        }
    }
    std::ranges::stable_sort(pieces, {}, &LapWindow::start);
    std::vector<LapWindow> out;
    for (const LapWindow& piece : pieces) {
        if (!out.empty() && piece.start <= out.back().end + kTouching)
            out.back().end = js::max(out.back().end, piece.end);
        else
            out.push_back(piece);
    }
    if (out.size() > 1 && out.front().start <= kTouching && out.back().end >= 1.0 - kTouching) {
        out.back().end = out.front().end;
        out.erase(out.begin());
    }
    return out;
}

std::optional<LapWindow> windowFor(double at, std::span<const LapWindow> windows, double lapLength,
                                   double reach) {
    if (!std::isfinite(at))
        return std::nullopt;
    std::optional<LapWindow> best;
    double nearest = reach;
    for (const LapWindow& window : windows) {
        if (isInside(window, at))
            return window;
        const double ahead = wrapped(window.start - at) * lapLength;
        if (best ? ahead < nearest : ahead <= nearest) {
            best = window;
            nearest = ahead;
        }
    }
    return best;
}

std::vector<double> toldOfStraights(std::span<const LapWindow> windows, double lapLength) {
    /// m
    constexpr double kBefore = 150.0;
    const double lead = lapLength > 0.0 ? kBefore / lapLength : 0.0;
    std::vector<double> out;
    for (const LapWindow& window : windows) {
        const double at = wrapped(window.start - lead);
        const auto before = std::ranges::find_if(
            windows, [&](const LapWindow& other) { return other != window && isInside(other, at); });
        out.push_back(before == windows.end() ? at : before->end);
    }
    return out;
}

bool passed(double from, double to, double place) {
    double driven = to - from;
    if (driven > 0.5)
        driven -= 1.0;
    else if (driven < -0.5)
        driven += 1.0;
    if (!(driven > 0.0 && driven < kMostDriven))
        return false;
    const double ahead = wrapped(place - from);
    return ahead > 0.0 && ahead <= driven;
}

bool dryForFlaps(double wetness) {
    return !(wetness >= kTooWet);
}

void FlapRules::setZones(std::span<const DrsZone> all, std::span<const LapWindow> straights) {
    straights_.assign(straights.begin(), straights.end());
    zones.assign(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(std::min(all.size(), kMostZones)));
    std::vector<LapWindow> each;
    for (const DrsZone& zone : zones)
        each.push_back({zone.start, zone.end});
    each.insert(each.end(), straights_.begin(), straights_.end());
    windows_ = joined(each);
}

void Flaps::press() {
    if (opening || kept) {
        asked = false;
        kept.reset();
    } else {
        asked = true;
    }
}

void Flaps::move(const FlapData& data, const FlapRules& rules, double from, double to, bool located,
                 double throttle, double brake, double wetness, double seconds) {
    bool may = true;
    inZone = true;
    if (located) {
        for (std::size_t i = 0; i < rules.zones.size(); i++) {
            const std::uint64_t bit = std::uint64_t{1} << i;
            if (!passed(from, to, rules.zones[i].detection))
                continue;
            if (!rules.earned || rules.earned(rules.zones[i]))
                earned |= bit;
            else
                earned &= ~bit;
        }
        const double later =
            data.onStraights && rules.lowGrip && rules.lapLength > 0.0 ? kLater / rules.lapLength : 0.0;
        std::optional<std::size_t> here;
        for (std::size_t i = 0; i < rules.zones.size() && !here && std::isfinite(to); i++)
            if (isInsideLater({rules.zones[i].start, rules.zones[i].end}, to, later))
                here = i;
        // Zones may share a detection point: only the one behind is used up
        if (zone && here != zone)
            earned &= ~(std::uint64_t{1} << *zone);
        zone = here;
        const bool straight = !here && data.onStraights && std::isfinite(to) &&
                              std::ranges::any_of(rules.straights(), [&](const LapWindow& window) {
                                  return isInsideLater(window, to, later);
                              });
        inZone = here || straight;
        may = straight || (here && (data.onStraights || (earned >> *here & 1) != 0));
    }
    const bool free = (data.onStraights || dryForFlaps(wetness)) && !rules.barred;
    available = inZone && may && free;
    const bool braking = brake > 0.05;
    const bool can = available && !braking && !(throttle < data.leastThrottle);
    // They won't open there this time, whatever the driver does: a zone on it was passed without earning it
    const auto lost = [&](const LapWindow& window) {
        if (!free || data.onStraights)
            return !free;
        for (std::size_t i = 0; i < rules.zones.size(); i++) {
            const DrsZone& one = rules.zones[i];
            const double middle = std::fmod(one.start + wrapped(one.end - one.start) / 2.0, 1.0);
            if ((earned >> i & 1) == 0 && isInside({one.detection, one.end}, to) && isInside(window, middle))
                return true;
        }
        return false;
    };
    if (asked && !opening && !can) {
        asked = false;
        const auto window =
            rules.lapLength > 0.0 ? windowFor(to, rules.windows(), rules.lapLength, kReach) : std::nullopt;
        if (window && !lost(*window))
            kept = Kept{*window};
    }
    if (kept) {
        kept->waited += seconds;
        const bool there = isInside(kept->window, to);
        kept->reached = kept->reached || there;
        if (kept->waited > kMostWait || (kept->reached && !there) || (there && braking) ||
            lost(kept->window)) {
            kept.reset();
        } else if (there && can) {
            asked = true;
            kept.reset();
        }
    }
    opening = asked && can;
    asked = opening;
    const double moves = seconds / js::max(1e-3, data.time);
    open = std::clamp(open + (opening ? moves : -moves), 0.0, 1.0);
}

} // namespace lcd
