#include "hud/third_party.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/field_rows.hpp"
#include "hud/hud_format.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace lcd::hud {

namespace {

using Standing = RaceState::Standing;

/// Of a lap nobody has timed yet (ms)
constexpr double kUsualLap = 95000.0;

std::string padded(double value, std::size_t digits = 2) {
    std::string out = js::text(value);
    return out.size() < digits ? std::string(digits - out.size(), '0') + out : out;
}

bool known(const std::optional<double>& ms) {
    return ms && *ms > 0.0;
}

ListRow rowOf(const RaceState& race, const Standing& it, std::optional<double> fastest) {
    ListRow out{.car = it.car,
                .player = it.player,
                .position = static_cast<int>(&it - race.order.data()) + 1,
                .lap = it.lap,
                .out = it.out,
                .finished = it.finished,
                .inPits = it.inPits,
                .best = it.best,
                .last = it.last};
    if (it.box)
        out.inBox = it.box->done;
    out.fastest = known(it.best) && fastest && *it.best <= *fastest;
    out.fastestNow = known(it.last) && fastest && *it.last <= *fastest;
    out.ownBest = known(it.last) && known(it.best) && *it.last <= *it.best;
    return out;
}

const Standing* playerIn(const RaceState& race) {
    const auto me = std::ranges::find(race.order, true, &Standing::player);
    return me == race.order.end() ? nullptr : &*me;
}

std::string gapText(double gap, double lap) {
    const double g = std::abs(gap);
    if (!std::isfinite(g))
        return "N/A";
    if (g >= lap)
        return js::text(std::floor(g / lap)) + "L";
    if (g > 60.0)
        return wideLapTime(g * 1000.0);
    return js::toFixed(g, 1) + "s";
}

} // namespace

std::optional<double> bestOfAll(const RaceState* race, std::optional<double> mine) {
    std::optional<double> best = known(mine) ? mine : std::nullopt;
    if (race != nullptr)
        for (const Standing& it : race->order)
            if (known(it.best) && (!best || *it.best < *best))
                best = it.best;
    return best;
}

std::vector<ListRow> orderRows(const RaceState& race, GapsTo gaps, double lapLength,
                               std::optional<double> fastest, std::size_t rows) {
    const Standing* me = playerIn(race);
    const std::size_t mine = me == nullptr ? 0 : static_cast<std::size_t>(me - race.order.data());
    std::vector<ListRow> out;
    for (const std::size_t at : leadersAndPlayer(race.order.size(), mine, rows)) {
        const Standing& it = race.order[at];
        ListRow row = rowOf(race, it, fastest);
        if (gaps == GapsTo::Player)
            row.gap = it.interval;
        else if (at > 0)
            row.gap = it.gap;
        if (me != nullptr && !it.player && lapLength > 0.0)
            row.laps = (it.distance - me->distance) / lapLength;
        out.push_back(row);
    }
    return out;
}

std::vector<ListRow> nearRows(const RaceState& race, double lapLength, std::optional<double> lap,
                              std::optional<double> fastest, std::size_t each) {
    const Standing* me = playerIn(race);
    if (me == nullptr)
        return {};
    const double seconds = (known(lap) ? *lap : kUsualLap) / 1000.0;
    std::vector<ListRow> ahead;
    std::vector<ListRow> behind;
    for (const Standing& it : race.order) {
        if (it.player || it.out || it.finished)
            continue;
        double distance = std::fmod(it.s - me->s, lapLength);
        if (distance > lapLength / 2.0)
            distance -= lapLength;
        if (distance <= -lapLength / 2.0)
            distance += lapLength;
        ListRow row = rowOf(race, it, fastest);
        row.gap = distance / lapLength * seconds;
        row.laps = js::round((it.distance - me->distance - distance) / lapLength);
        (*row.gap > 0.0 ? ahead : behind).push_back(row);
    }
    const auto away = [](const ListRow& row) { return std::abs(*row.gap); };
    std::ranges::stable_sort(ahead, {}, away);
    std::ranges::stable_sort(behind, {}, away);
    ahead.resize(std::min(ahead.size(), each));
    behind.resize(std::min(behind.size(), each));
    std::ranges::reverse(ahead);
    ListRow mine = rowOf(race, *me, fastest);
    mine.gap = 0.0;
    ahead.push_back(mine);
    ahead.insert(ahead.end(), behind.begin(), behind.end());
    return ahead;
}

std::string pitWord(const ListRow& row) {
    if (row.out || row.finished)
        return {};
    if (row.inBox)
        return "PIT " + js::toFixed(*row.inBox, 1);
    return row.inPits ? "PIT" : "";
}

std::string wideLapTime(std::optional<double> ms) {
    if (!known(ms) || !std::isfinite(*ms))
        return "--:--.---";
    const double seconds = *ms / 1000.0;
    return padded(std::floor(seconds / 60.0)) + ":" + padded(std::floor(std::fmod(seconds, 60.0))) + "." +
           padded(std::floor(std::fmod(*ms, 1000.0)), 3);
}

std::string longClock(double seconds) {
    const double s = js::max(0.0, std::floor(seconds));
    return padded(std::floor(s / 3600.0)) + ":" + padded(std::floor(std::fmod(s, 3600.0) / 60.0)) + ":" +
           padded(std::fmod(s, 60.0));
}

std::string shortDelta(std::optional<double> seconds) {
    if (!seconds || !std::isfinite(*seconds))
        return "N/A";
    return (*seconds > 0.0 ? "+" : *seconds < 0.0 ? "\u2212" : "") + js::toFixed(std::abs(*seconds), 2) + "s";
}

HeadToHead headToHead(const RaceState& race, std::optional<double> best, std::optional<double> last) {
    HeadToHead out;
    const Standing* me = playerIn(race);
    if (me == nullptr)
        return out;
    const auto mine = static_cast<std::size_t>(me - race.order.data());
    const std::optional<double> myLast = last ? last : me->last;
    out.position = static_cast<int>(race.position);
    out.best = wideLapTime(best ? best : me->best);
    out.last = wideLapTime(myLast);
    const double lap = (known(best) ? *best : known(last) ? *last : kUsualLap) / 1000.0;
    const auto beside = [&](std::size_t at, const std::optional<Split>& split) {
        const Standing& it = race.order[at];
        Neighbour next{.car = it.car,
                       .position = static_cast<int>(at) + 1,
                       .best = wideLapTime(it.best),
                       .last = wideLapTime(it.last)};
        // Where the race timed both at one place, that; else by the order's gaps
        next.gap = gapText(split && split->car == it.car ? split->gap : me->gap - it.gap, lap);
        constexpr double kRealLap = 1000.0;
        std::optional<double> delta;
        if (myLast && it.last && *myLast > kRealLap && *it.last > kRealLap)
            delta = (*myLast - *it.last) / 1000.0;
        next.delta = shortDelta(delta);
        next.slower = !delta ? 0 : *delta < 0.0 ? -1 : 1;
        return next;
    };
    if (mine > 0)
        out.ahead = beside(mine - 1, race.splits.ahead);
    if (mine + 1 < race.order.size())
        out.behind = beside(mine + 1, race.splits.behind);
    return out;
}

std::optional<double> fuelAtFlag(double fuel, std::optional<double> perLap, const RaceState* race) {
    if (race == nullptr || !race->laps || !perLap)
        return {};
    return fuel - js::max(0.0, *race->laps - race->lap + 1.0) * *perLap;
}

BothSides alongside(std::span<const RadarBlip> cars) {
    constexpr double kLength = Radar::kCarLength;
    BothSides out;
    for (const RadarBlip& car : cars) {
        const double across = std::abs(car.x);
        const double z = car.z;
        if (across < 0.9 || across > 4.5 || std::abs(z) >= kLength)
            continue;
        const double from = js::max(-kLength / 2.0, z - kLength / 2.0);
        const double to = js::min(kLength / 2.0, z + kLength / 2.0);
        const Alongside here{(from + kLength / 2.0) / kLength * 100.0,
                             (to + kLength / 2.0) / kLength * 100.0};
        std::optional<Alongside>& side = car.x < 0.0 ? out.left : out.right;
        side = side ? Alongside{js::min(side->from, here.from), js::max(side->to, here.to)} : here;
    }
    return out;
}

void PedalTrail::add(const Sample& sample, double now) {
    if (!points_.empty() && points_.back().sample == sample)
        return;
    // The value before holds until here
    if (!points_.empty() && now - points_.back().at > 32.0)
        points_.push_back({now - 16.0, points_.back().sample});
    points_.push_back({now, sample});
    // Kept: the last one before the window, too
    std::size_t old = 0;
    while (old + 1 < points_.size() && points_[old + 1].at < now - kKept)
        old++;
    points_.erase(points_.begin(), points_.begin() + static_cast<std::ptrdiff_t>(old));
}

std::vector<PedalTrail::Point> PedalTrail::last(double now, double span) const {
    std::vector<Point> out;
    if (points_.empty())
        return out;
    const double start = now - span;
    std::size_t first = 0;
    while (first + 1 < points_.size() && points_[first + 1].at < start)
        first++;
    out.assign(points_.begin() + static_cast<std::ptrdiff_t>(first), points_.end());
    out.front().at = js::max(out.front().at, start);
    out.push_back({js::max(now, out.back().at), out.back().sample});
    return out;
}

} // namespace lcd::hud
