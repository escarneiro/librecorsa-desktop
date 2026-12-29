#include "sim/lap_analysis.hpp"

#include "core/jsmath.hpp"
#include "sim/track.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace lcd {

namespace {

constexpr std::size_t kPoints = 220;
constexpr double kGravity = 9.81;
/// A sector's difference (ms), a lowest speed's (km/h) and a braking point's (m) from which it is remarked on
constexpr double kSectorTells = 40.0;
constexpr double kSpeedTells = 5.0;
constexpr double kBrakeTells = 6.0;
/// The pedal that counts as braking for the corner
constexpr double kBrakes = 0.25;
constexpr std::size_t kMostRemarks = 5;

struct Sample {
    double t, s, x, z, speed, throttle, brake, steer, gear;
};

double between(double a, double b, double t) {
    return a + (b - a) * t;
}

/// The lap's samples by their place, those that the line cut off put back at its end
std::vector<Sample> samplesOf(const LapRecording& lap) {
    std::vector<Sample> out;
    out.reserve(lap.samples());
    for (std::size_t i = 0; i < lap.samples(); i++)
        out.push_back({lap.at(i, kLapTime), lap.at(i, kLapPlace), lap.at(i, kLapX), lap.at(i, kLapZ),
                       lap.at(i, kLapSpeed), lap.at(i, kLapThrottle), lap.at(i, kLapBrake),
                       lap.at(i, kLapSteer), lap.at(i, kLapGear)});
    if (out.size() < 2)
        return out;
    double length = 1.0;
    if (lap.trackLength && *lap.trackLength > 10.0)
        length = *lap.trackLength;
    else
        for (const Sample& p : out)
            length = std::max(length, p.s);
    const auto n = static_cast<double>(out.size());
    for (std::size_t i = 0; i < out.size(); i++) {
        double s = out[i].s;
        const auto place = static_cast<double>(i);
        if (place < n * 0.25 && s > length * 0.75)
            s -= length;
        else if (place > n * 0.75 && s < length * 0.25)
            s += length;
        out[i].s = std::max(0.0, std::min(length, s));
    }
    std::ranges::stable_sort(out, {}, &Sample::s);
    return out;
}

Sample sampleAt(const std::vector<Sample>& samples, double s) {
    if (samples.size() == 1 || s <= samples.front().s)
        return samples.front();
    if (s >= samples.back().s)
        return samples.back();
    std::size_t lo = 0;
    std::size_t hi = samples.size() - 1;
    while (hi - lo > 1) {
        const std::size_t mid = (lo + hi) / 2;
        (samples[mid].s <= s ? lo : hi) = mid;
    }
    const Sample& a = samples[lo];
    const Sample& b = samples[hi];
    const double span = b.s - a.s;
    const double f = span > 1e-4 ? std::max(0.0, std::min(1.0, (s - a.s) / span)) : 0.0;
    return {between(a.t, b.t, f),         s,
            between(a.x, b.x, f),         between(a.z, b.z, f),
            between(a.speed, b.speed, f), between(a.throttle, b.throttle, f),
            between(a.brake, b.brake, f), between(a.steer, b.steer, f),
            f < 0.5 ? a.gear : b.gear};
}

std::vector<LapAnalysis::Remark> remarksOn(const LapAnalysis& laps, std::span<const Turn> turns) {
    using Remark = LapAnalysis::Remark;
    std::vector<Remark> out;
    // The sector that made the biggest difference
    int biggest = -1;
    for (int i = 0; i < 3; i++) {
        const LapAnalysis::Sector& one = laps.sectors[static_cast<std::size_t>(i)];
        if (one.time[0] > 0.0 && one.time[1] > 0.0 &&
            (biggest < 0 ||
             std::abs(one.delta) > std::abs(laps.sectors[static_cast<std::size_t>(biggest)].delta)))
            biggest = i;
    }
    if (biggest >= 0) {
        const double delta = laps.sectors[static_cast<std::size_t>(biggest)].delta;
        if (std::abs(delta) >= kSectorTells)
            out.push_back({.kind = Remark::Kind::Sector,
                           .tone = delta > 0.0 ? Remark::Tone::Loss : Remark::Tone::Gain,
                           .number = biggest + 1,
                           .by = delta / 1000.0});
    }

    // Each corner's lowest speed, and where the braking for it began
    for (const Turn& turn : turns) {
        const double from = std::max(0.0, turn.s - 140.0);
        const double to = std::min(laps.length, turn.s + 60.0);
        std::vector<const LapAnalysis::Point*> near;
        for (const LapAnalysis::Point& p : laps.points)
            if (p.s >= from && p.s <= to)
                near.push_back(&p);
        if (near.size() < 4)
            continue;
        const auto lowest = [&](std::size_t lap) {
            double speed = near.front()->speed[lap];
            for (const LapAnalysis::Point* p : near)
                speed = std::min(speed, p->speed[lap]);
            return speed;
        };
        const double faster = lowest(1) - lowest(0);
        if (std::abs(faster) >= kSpeedTells)
            out.push_back({.kind = Remark::Kind::Apex,
                           .tone = faster > 0.0 ? Remark::Tone::Gain : Remark::Tone::Loss,
                           .number = turn.number,
                           .turn = turn.name,
                           .by = faster,
                           .s = turn.s});
        // Not past the corner, where the next one's begins
        const auto brakesAt = [&](std::size_t lap) -> const LapAnalysis::Point* {
            for (const LapAnalysis::Point* p : near)
                if (p->s <= turn.s + 10.0 && p->brake[lap] >= kBrakes)
                    return p;
            return nullptr;
        };
        const LapAnalysis::Point* before = brakesAt(0);
        const LapAnalysis::Point* now = brakesAt(1);
        if (before != nullptr && now != nullptr && std::abs(now->s - before->s) >= kBrakeTells)
            out.push_back({.kind = Remark::Kind::Brake,
                           .tone = now->s < before->s ? Remark::Tone::Info : Remark::Tone::Gain,
                           .number = turn.number,
                           .turn = turn.name,
                           .by = now->s - before->s,
                           .s = now->s});
        if (out.size() >= kMostRemarks)
            break;
    }
    if (out.size() > kMostRemarks)
        out.resize(kMostRemarks);
    return out;
}

} // namespace

const LapChoice* LapChoices::find(const std::string& id) const {
    const auto found = std::ranges::find(laps, id, &LapChoice::id);
    return found != laps.end() ? &*found : nullptr;
}

LapChoices lapChoices(std::span<const SessionLap> session, const LapRecording* best,
                      const LapRecording* latest) {
    const auto usable = [](const LapRecording* lap) { return lap != nullptr && lap->samples() > 0; };
    if (!usable(best))
        best = nullptr;
    if (!usable(latest))
        latest = nullptr;

    LapChoices out;
    /// @returns the id under which the lap is in the list
    const auto add = [&](LapChoice one) -> std::string {
        for (LapChoice& known : out.laps)
            if (known.lap->trackId == one.lap->trackId && known.lap->vehicle == one.lap->vehicle &&
                known.lap->recordedAt == one.lap->recordedAt &&
                js::round(known.lap->time) == js::round(one.lap->time)) {
                if (!known.number)
                    known.number = one.number;
                return known.id;
            }
        out.laps.push_back(std::move(one));
        return out.laps.back().id;
    };

    // Never one that doesn't count, while there is another
    const SessionLap* fastest = nullptr;
    for (const SessionLap& one : session)
        if (one.valid && usable(&one.lap) && (fastest == nullptr || one.lap.time < fastest->lap.time))
            fastest = &one;
    if (best != nullptr && (fastest == nullptr || best->time <= fastest->lap.time))
        out.reference = add({.id = "best", .lap = best});
    else if (fastest != nullptr)
        out.reference = add({.id = "best", .lap = &fastest->lap, .number = fastest->number});

    int place = 0;
    for (const SessionLap& one : session) {
        if (!usable(&one.lap))
            continue;
        const std::string id = add({.id = "session-" + std::to_string(place),
                                    .kind = LapChoice::Kind::Session,
                                    .lap = &one.lap,
                                    .valid = one.valid,
                                    .number = one.number});
        if (place++ == 0)
            out.compared = id;
    }
    if (latest != nullptr) {
        const std::string id = add({.id = "latest", .kind = LapChoice::Kind::Latest, .lap = latest});
        if (out.compared.empty())
            out.compared = id;
    }
    if (out.reference.empty() && !out.laps.empty())
        out.reference =
            std::ranges::min_element(out.laps, {}, [](const LapChoice& c) { return c.lap->time; })->id;
    if (out.compared.empty())
        out.compared = out.reference;
    return out;
}

std::optional<std::array<double, 2>> sectorSplits(std::span<const double> places,
                                                  std::span<const int> sectors, double timed) {
    std::optional<double> first;
    std::optional<double> second;
    for (std::size_t i = 0; i < places.size() && places[i] <= timed && !second; i++) {
        if (!(places[i] > 0.0))
            continue;
        if (!first && sectors[i] >= 2)
            first = places[i];
        if (sectors[i] >= 3)
            second = places[i];
    }
    if (first && second && *second > *first && *second < timed)
        return std::array{*first, *second};
    return std::nullopt;
}

std::optional<std::array<double, 2>> sectorSplits(const Track& track) {
    std::vector<double> places;
    std::vector<int> sectors;
    for (const TrackSample& sample : track.samples()) {
        places.push_back(sample.s);
        sectors.push_back(sample.sector);
    }
    const auto& run = track.data().pointToPoint;
    return sectorSplits(places, sectors, run ? run->finishS : track.length());
}

LapAnalysis compareLaps(const LapRecording& reference, const LapRecording& compared,
                        std::span<const Turn> turns, const std::optional<std::array<double, 2>>& splits) {
    const std::array<const LapRecording*, 2> laps{&reference, &compared};
    const std::array<std::vector<Sample>, 2> samples{samplesOf(reference), samplesOf(compared)};
    LapAnalysis out;
    out.length = 1000.0;
    for (std::size_t lap = 0; lap < 2; lap++) {
        out.time[lap] = laps[lap]->time;
        out.length = std::max(out.length, laps[lap]->trackLength.value_or(0.0));
        if (!samples[lap].empty())
            out.length = std::max(out.length, samples[lap].back().s);
    }
    out.delta = compared.time - reference.time;
    if (splits && (*splits)[0] > 0.0 && (*splits)[1] > (*splits)[0] && (*splits)[1] < out.length) {
        out.splits = *splits;
        out.shares = {(*splits)[0] / out.length, (*splits)[1] / out.length};
    } else {
        out.splits = {out.length / 3.0, out.length * 2.0 / 3.0};
        out.shares = {1.0 / 3.0, 2.0 / 3.0};
    }

    if (!samples[0].empty() && !samples[1].empty()) {
        out.points.resize(kPoints);
        for (std::size_t i = 0; i < kPoints; i++) {
            LapAnalysis::Point& p = out.points[i];
            p.progress = static_cast<double>(i) / static_cast<double>(kPoints - 1);
            p.s = p.progress * out.length;
            for (std::size_t lap = 0; lap < 2; lap++) {
                const Sample at = sampleAt(samples[lap], p.s);
                p.time[lap] = at.t;
                p.speed[lap] = at.speed;
                p.throttle[lap] = at.throttle;
                p.brake[lap] = at.brake;
                p.steer[lap] = at.steer;
                p.gear[lap] = at.gear;
                p.x[lap] = at.x;
                p.z[lap] = at.z;
                if (i == 0)
                    continue;
                const LapAnalysis::Point& before = out.points[i - 1];
                const double seconds = std::max(0.02, at.t - before.time[lap]);
                p.pull[lap] = (at.speed - before.speed[lap]) / 3.6 / (seconds * kGravity);
            }
            p.delta = p.time[1] - p.time[0];
        }
        out.points[0].pull = out.points[1].pull;
    }
    for (std::size_t i = 0; i < 3; i++)
        out.sectors[i] = {.time = {reference.sectors[i], compared.sectors[i]},
                          .delta = compared.sectors[i] - reference.sectors[i]};
    out.remarks = remarksOn(out, turns);
    return out;
}

} // namespace lcd
