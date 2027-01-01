#include "sim/energy_circuit.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace lcd {

namespace {

constexpr double kMega = 1e6;
constexpr double kGravity = 9.81;

double wrapped(double x) {
    return std::fmod(std::fmod(x, 1.0) + 1.0, 1.0);
}

/// Which samples lie in a braking zone
std::vector<bool> brakingZones(const Track& track) {
    /// How far a zone looks (m)
    constexpr double kLook = 13.5;
    /// m/s that a real one takes off
    constexpr double kLeast = 10.0;
    const std::vector<TrackSample>& samples = track.samples();
    const std::size_t n = samples.size();
    const double step = track.length() / static_cast<double>(n);
    std::vector<double> speeds(n);
    for (std::size_t i = 0; i < n; i++)
        speeds[i] = samples[i].brakingLimit / 3.6;
    const auto look = static_cast<std::size_t>(js::max(1.0, js::round(kLook / step)));
    const auto hard = [&](std::size_t i) {
        const double a = speeds[i % n];
        const double b = speeds[(i + look) % n];
        const double fast = a / 83.0;
        return (a * a - b * b) / (2.0 * static_cast<double>(look) * step) >
               0.52 * kGravity * (1.6 + 3.5 * js::min(1.0, fast * fast));
    };
    std::vector<bool> zone(n);
    for (std::size_t i = 0; i < n; i++) {
        if (!hard(i) || hard(i + n - 1))
            continue;
        std::size_t end = i;
        double slowest = speeds[i];
        while (hard(end) && end - i < n) {
            end++;
            slowest = js::min(slowest, speeds[(end + look - 1) % n]);
        }
        if (speeds[i] - slowest >= kLeast)
            for (std::size_t k = i; k < end; k++)
                zone[k % n] = true;
    }
    return zone;
}

/// From the end of each braking zone to the start of the next one (m). The last may end past the lap's end.
std::vector<LapStretch> runsBetween(const std::vector<bool>& zone, double length, std::size_t leastZones) {
    const std::size_t n = zone.size();
    const double step = length / static_cast<double>(n);
    std::vector<std::size_t> starts;
    std::vector<std::size_t> ends;
    for (std::size_t i = 0; i < n; i++) {
        if (zone[i] && !zone[(i + n - 1) % n])
            starts.push_back(i);
        if (zone[i] && !zone[(i + 1) % n])
            ends.push_back(i);
    }
    std::vector<LapStretch> out;
    if (starts.size() < leastZones)
        return out;
    for (const std::size_t end : ends) {
        const auto next = std::ranges::find_if(starts, [&](std::size_t start) { return start > end; });
        const std::size_t to = next != starts.end() ? *next : (starts.empty() ? end : starts.front()) + n;
        out.push_back({static_cast<double>(end + 1) * step, static_cast<double>(to) * step});
    }
    return out;
}

LapStretch rounded(double from, double to, double length) {
    return {js::round(std::fmod(from, length)), js::round(std::fmod(to, length))};
}

/// Between corners that lead onto no straight for overtaking the motor is weaker in a race, but for the
/// longest of those runs, so that it isn't on too much of the lap
std::vector<LapStretch> weakerOf(const std::vector<bool>& zone, double length,
                                 std::span<const LapWindow> overtaking) {
    constexpr double kMostOfLap = 0.4;
    struct Run {
        LapStretch at;
        bool strong = false;
    };
    std::vector<Run> runs;
    bool any = false;
    for (const LapStretch& at : runsBetween(zone, length, 2)) {
        const bool strong = std::ranges::any_of(overtaking, [&](const LapWindow& window) {
            const double a = window.start * length;
            const double b = (window.end < window.start ? window.end + 1.0 : window.end) * length;
            return js::min(at.to, b) > js::max(at.from, a) ||
                   js::min(at.to, b + length) > js::max(at.from, a + length) ||
                   js::min(at.to + length, b) > js::max(at.from + length, a);
        });
        any = any || strong;
        runs.push_back({at, strong});
    }
    if (!any)
        return {};
    std::ranges::stable_sort(runs, {}, [](const Run& run) { return run.at.from; });
    const auto together = [&] {
        std::vector<LapStretch> out;
        bool open = false;
        for (const Run& run : runs) {
            if (run.strong) {
                open = false;
            } else if (open) {
                out.back().to = run.at.to;
            } else {
                out.push_back(run.at);
                open = true;
            }
        }
        return out;
    };
    std::vector<std::size_t> longest;
    for (std::size_t i = 0; i < runs.size(); i++)
        if (!runs[i].strong)
            longest.push_back(i);
    std::ranges::stable_sort(longest, std::greater{},
                             [&](std::size_t i) { return runs[i].at.to - runs[i].at.from; });
    std::vector<LapStretch> out = together();
    for (const std::size_t i : longest) {
        double all = 0.0;
        for (const LapStretch& one : out)
            all += one.to - one.from;
        if (all <= kMostOfLap * length)
            break;
        runs[i].strong = true;
        out = together();
    }
    for (LapStretch& one : out)
        one = rounded(one.from, one.to, length);
    return out;
}

/// The straights, or on a circuit without any the two longest runs between braking zones
std::vector<LapStretch> overtakingOf(const std::vector<bool>& zone, double length,
                                     std::span<const LapWindow> overtaking) {
    std::vector<LapStretch> out;
    if (!overtaking.empty()) {
        for (const LapWindow& window : overtaking)
            out.push_back({js::round(window.start * length), js::round(window.end * length)});
        return out;
    }
    out = runsBetween(zone, length, 0);
    std::ranges::stable_sort(out, std::greater{}, [](const LapStretch& run) { return run.to - run.from; });
    if (out.size() > 2)
        out.resize(2);
    for (LapStretch& one : out)
        one = rounded(one.from, one.to, length);
    return out;
}

// ---- The circuits whose own rules are known (the FIA's "Power Unit Information" of 2026)

struct Event {
    std::string_view circuit;
    /// Of the lap the places were measured on, and of the FIA's own (m)
    double length = 0.0;
    double ownLength = 0.0;
    /// The braking points of the same corners: the FIA's metres, and this lap's
    std::vector<std::pair<double, double>> anchors;
    /// MJ: in a race, in practice, against time
    std::array<double, kEnergySessions> charge{};
    bool slow = false;
    std::vector<LapStretch> weaker;
    std::vector<EnergyCircuit::Drop> drops;
    std::vector<EnergyCircuit::Return> returns;
    double detection = 0.0;
    double activation = 0.0;
};

const std::vector<Event>& events() {
    static const std::vector<Event> made{
        {.circuit = "monaco",
         .length = 3309.26,
         .ownLength = 3337,
         .anchors = {{78, 66},
                     {640, 601},
                     {837, 833},
                     {1016, 976},
                     {1181, 1161},
                     {1300, 1280},
                     {1362, 1360},
                     {1983, 1944},
                     {2300, 2242},
                     {2619, 2614},
                     {2711, 2700},
                     {2833, 2835},
                     {2966, 2931}},
         .charge = {8.5, 9.0, 9.0},
         .slow = true,
         .weaker = {},
         .drops = {{{2980, 3200}, 350'000, true}},
         .returns = {{{3070, 3400}, true}},
         .detection = 2805,
         .activation = 2950},
        {.circuit = "spielberg",
         .length = 4314.25,
         .ownLength = 4326,
         .anchors =
             {{336, 194}, {1264, 1125}, {2088, 1938}, {2607, 2445}, {2968, 2754}, {3749, 3541}, {3916, 3746}},
         .charge = {8.0, 8.5, 6.0},
         .weaker = {{2170, 2960}, {3720, 3920}},
         .drops = {{{2700, 3000}, 350'000, false},
                   {{3750, 3900}, 350'000, false},
                   {{3950, 4150}, 350'000, true}},
         .returns = {{{4100, 4400}, true}},
         .detection = 3936,
         .activation = 4088},
    };
    return made;
}

/// A place of the FIA's on this lap, by the braking points around it
double placeOn(const Event& event, double length, double place) {
    std::vector<std::pair<double, double>> around;
    around.emplace_back(event.anchors.back().first - event.ownLength, event.anchors.back().second - length);
    around.insert(around.end(), event.anchors.begin(), event.anchors.end());
    around.emplace_back(event.anchors.front().first + event.ownLength, event.anchors.front().second + length);
    const double own = std::fmod(std::fmod(place, event.ownLength) + event.ownLength, event.ownLength);
    double s = (own * length) / event.ownLength;
    for (std::size_t k = 0; k + 1 < around.size(); k++) {
        const auto& [from, at] = around[k];
        const auto& [to, then] = around[k + 1];
        if (own >= from && own <= to) {
            s = at + ((own - from) * (then - at)) / (to - from);
            break;
        }
    }
    return js::round(std::fmod(std::fmod(s, length) + length, length));
}

EnergyCircuit ofEvent(const Event& event, double length) {
    const auto at = [&](double place) { return placeOn(event, length, place); };
    const auto moved = [&](const LapStretch& where) { return LapStretch{at(where.from), at(where.to)}; };
    EnergyCircuit out;
    for (std::size_t i = 0; i < kEnergySessions; i++)
        out.charge[i] = event.charge[i] * kMega;
    out.slow = event.slow;
    for (const LapStretch& where : event.weaker)
        out.weaker.push_back(moved(where));
    for (const EnergyCircuit::Drop& drop : event.drops)
        out.drops.push_back({moved(drop.where), drop.most, drop.timeTrialOnly});
    for (const EnergyCircuit::Return& back : event.returns)
        out.returns.push_back({moved(back.where), back.timeTrialOnly});
    out.detection = at(event.detection);
    out.activation = at(event.activation);
    return out;
}

// ---- All others

/// How a lap is driven
struct Character {
    /// Flat out (m)
    double flat = 0.0;
    /// On the brakes (s)
    double braking = 0.0;
};

Character characterOf(const Track& track) {
    const std::vector<TrackSample>& samples = track.samples();
    const std::size_t n = samples.size();
    const double step = track.length() / static_cast<double>(n);
    std::vector<double> speeds(n);
    for (std::size_t i = 0; i < n; i++)
        speeds[i] = js::max(1.0, samples[i].brakingLimit / 3.6);
    const double top = *std::ranges::max_element(speeds);
    Character out;
    for (std::size_t i = 0; i < n; i++) {
        const double gained = speeds[(i + 1) % n] - speeds[i];
        if (gained > 0.002 || (std::abs(gained) <= 0.002 && speeds[i] > 0.9 * top))
            out.flat += step;
        if (gained < -0.05)
            out.braking += step / speeds[i];
    }
    return out;
}

/// MJ, in the order of `EnergySession`
std::array<double, kEnergySessions> chargeFor(double flatShare, double braking) {
    if (flatShare < 0.58)
        return {8.5, 9.0, 9.0};
    if (flatShare < 0.7)
        return {8.5, 9.0, 8.0};
    if (flatShare < 0.8)
        return {8.0, 8.5, 6.5};
    if (braking < 16.0)
        return {7.0, 7.5, 4.0};
    if (braking < 20.0)
        return {7.0, 7.5, 5.0};
    return {8.0, 8.5, 6.0};
}

} // namespace

bool isIn(const LapStretch& stretch, double s) {
    return stretch.from <= stretch.to ? s >= stretch.from && s <= stretch.to
                                      : s >= stretch.from || s <= stretch.to;
}

EnergyCircuit energyCircuit(const Track& track, std::span<const LapWindow> straights) {
    const double length = track.length();
    const std::vector<DrsZone>& zones = track.data().drsZones;
    std::vector<LapWindow> overtaking(straights.begin(), straights.end());
    for (const DrsZone& zone : zones)
        overtaking.push_back({zone.start, zone.end});
    const std::vector<bool> braking = brakingZones(track);

    EnergyCircuit out;
    const auto event = std::ranges::find(events(), track.data().id, &Event::circuit);
    if (event != events().end() && std::abs(event->length - length) <= 1.0) {
        out = ofEvent(*event, length);
    } else {
        const Character lap = characterOf(track);
        out.charge = chargeFor(lap.flat / length, lap.braking);
        for (double& charge : out.charge)
            charge *= kMega;
        out.weaker = weakerOf(braking, length, overtaking);
        out.dropRate = 0.84 * lap.flat > 3500.0 ? 50'000.0 : 100'000.0;
        // The last zone's before the line, and of two at the same place the later one in the list
        const DrsZone* last = nullptr;
        for (const DrsZone& zone : zones)
            if (last == nullptr || zone.detection >= last->detection)
                last = &zone;
        if (last != nullptr) {
            out.detection = js::round(last->detection * length);
            out.activation = js::round(last->start * length);
        }
    }
    out.overtaking = overtakingOf(braking, length, overtaking);
    return out;
}

BrakingAhead::BrakingAhead(const Track& track) : length_(track.length()) {
    const std::vector<bool> zone = brakingZones(track);
    const std::size_t n = zone.size();
    ahead_.assign(n, std::numeric_limits<float>::infinity());
    const auto first = std::ranges::find(zone, true);
    if (first == zone.end())
        return;
    const auto from = static_cast<std::size_t>(first - zone.begin());
    const double step = length_ / static_cast<double>(n);
    double apart = 0.0;
    for (std::size_t k = 0; k < n; k++) {
        const std::size_t i = (from + n - k) % n;
        apart = zone[i] ? 0.0 : apart + step;
        ahead_[i] = static_cast<float>(apart);
    }
}

double BrakingAhead::from(double s) const {
    const auto n = static_cast<double>(ahead_.size());
    if (ahead_.empty() || !(length_ > 0.0))
        return std::numeric_limits<double>::infinity();
    const double x = (std::fmod(std::fmod(s, length_) + length_, length_) / length_) * n;
    const double i = js::min(n - 1.0, std::floor(x));
    return js::max(0.0, static_cast<double>(ahead_[static_cast<std::size_t>(i)]) - (x - i) * (length_ / n));
}

std::vector<LapWindow> straightsOf(const Track& track) {
    // 1/m: a straight's bends, and those of a short kink between two
    constexpr double kStraight = 1.0 / 800.0;
    constexpr double kGentle = 1.0 / 500.0;
    // m
    constexpr double kLeast = 250.0;
    constexpr double kLongestKink = 100.0;
    const std::vector<TrackSample>& samples = track.samples();
    const std::size_t n = samples.size();
    const double length = track.length();
    std::vector<bool> straight(n);
    for (std::size_t i = 0; i < n; i++)
        straight[i] = std::abs(samples[i].curvature) <= kStraight;
    const auto corner = std::ranges::find(straight, false);
    std::vector<LapWindow> out;
    if (corner == straight.end()) {
        if (n > 0)
            out.push_back({0.0, 1.0});
        return out;
    }
    const auto first = static_cast<std::size_t>(corner - straight.begin());
    for (std::size_t q = 1; q <= n;) {
        if (!straight[(first + q) % n]) {
            q++;
            continue;
        }
        const std::size_t from = q;
        while (q <= n && straight[(first + q) % n])
            q++;
        const double a = samples[(first + from) % n].s;
        const double b = samples[(first + q - 1) % n].s;
        if ((b >= a ? b - a : b - a + length) >= kLeast)
            out.push_back({a / length, b / length});
    }
    // Those with only a kink between them are one
    const auto isKink = [&](double a, double b) {
        const double gap = wrapped(b - a) * length;
        if (gap > kLongestKink)
            return false;
        const auto from = static_cast<std::size_t>(js::round(a * static_cast<double>(n)));
        const auto until =
            from + static_cast<std::size_t>(js::round((gap / length) * static_cast<double>(n)));
        for (std::size_t i = from; i <= until; i++)
            if (std::abs(samples[i % n].curvature) > kGentle)
                return false;
        return true;
    };
    for (std::size_t i = 0; i < out.size() && out.size() > 1;) {
        const std::size_t next = (i + 1) % out.size();
        if (isKink(out[i].end, out[next].start)) {
            out[i].end = out[next].end;
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(next));
            if (next < i)
                i--;
        } else {
            i++;
        }
    }
    return out;
}

} // namespace lcd
