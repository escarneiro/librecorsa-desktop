#include "sim/replay.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// Of what should be the same moment (s)
constexpr double kSame = 1e-6;
/// Two of a kind within this are one moment (s)
constexpr double kOneMoment = 1.0;
constexpr std::size_t kMostMoments = 4000;

constexpr int kInPit = 1;
/// As the web's, whose third bit this is
constexpr int kOffTrack = 4;

double mix(double a, double b, double f) {
    return a + (b - a) * f;
}

/// Its place along the lap isn't between two of them across the line (m)
constexpr double kAcrossLine = 500.0;

ReplayCar between(const ReplayCar& a, const ReplayCar& b, double f) {
    const ReplayCar& nearer = f < 0.5 ? a : b;
    const ReplayCar& farther = f < 0.5 ? b : a;
    ReplayCar out = a;
    out.position = {mix(a.position.x, b.position.x, f), mix(a.position.y, b.position.y, f),
                    mix(a.position.z, b.position.z, f)};
    out.orientation = mixed(a.orientation, b.orientation, f);
    out.speedKmh = mix(a.speedKmh, b.speedKmh, f);
    out.steering = mix(a.steering, b.steering, f);
    out.throttle = mix(a.throttle, b.throttle, f);
    out.brake = mix(a.brake, b.brake, f);
    out.rpm = mix(a.rpm, b.rpm, f);
    if (a.s && b.s)
        out.s = std::abs(*b.s - *a.s) < kAcrossLine ? mix(*a.s, *b.s, f) : *nearer.s;
    else
        out.s = a.s ? a.s : b.s;
    out.lap = nearer.lap ? nearer.lap : farther.lap;
    out.outLap = nearer.outLap;
    out.pit = nearer.pit;
    out.offTrack = nearer.offTrack;
    if (a.distance && b.distance)
        out.distance = mix(*a.distance, *b.distance, f);
    else
        out.distance = a.distance ? a.distance : b.distance;
    return out;
}

float single(const std::optional<double>& value) {
    return value ? static_cast<float>(*value) : std::numeric_limits<float>::quiet_NaN();
}

} // namespace

Replay::Replay(double seconds, double rate, std::size_t mostCars)
    : most_(static_cast<std::size_t>(std::ceil(seconds * rate)) + 1), interval_(1.0 / rate),
      mostCars_(mostCars) {}

void Replay::clear() {
    blocks_.clear();
    columns_.clear();
    begin_ = end_ = 0;
    scrolled_ = false;
    damage_.clear();
    moments_.clear();
}

double Replay::timeAt(std::size_t i) const {
    const std::size_t moment = begin_ + i;
    return blocks_.at(moment / kBlock).times[moment % kBlock];
}

const float* Replay::find(std::size_t moment, std::size_t column) const {
    const float* car = blocks_.at(moment / kBlock).car(moment % kBlock, column);
    return car != nullptr && !std::isnan(car[kX]) ? car : nullptr;
}

std::optional<std::size_t> Replay::columnOf(int car) const {
    for (std::size_t i = 0; i < columns_.size(); i++)
        if (columns_[i].car == car)
            return i;
    return std::nullopt;
}

void Replay::take(int car, std::size_t moment) {
    const auto free = std::ranges::find_if(
        columns_, [&](const Column& column) { return !column.last || *column.last < begin_; });
    if (free != columns_.end())
        *free = {.car = car, .first = moment, .last = moment};
    else if (columns_.size() < mostCars_)
        columns_.push_back({.car = car, .first = moment, .last = moment});
}

void Replay::record(double time, std::span<const ReplayCar> cars) {
    if (!std::isfinite(time) || (size() > 0 && (time < end() || time - end() < interval_ - kSame)))
        return;
    const std::size_t moment = end_;
    // Those already in it first, so that a new one never takes the place of one of them
    for (const ReplayCar& car : cars)
        if (const auto column = columnOf(car.id)) {
            columns_[*column].first = std::min(columns_[*column].first, moment);
            columns_[*column].last = moment;
        }
    for (const ReplayCar& car : cars)
        if (!columnOf(car.id))
            take(car.id, moment);

    const std::size_t columns = std::max<std::size_t>(1, columns_.size());
    const std::size_t row = moment % kBlock;
    Block& block = blocks_[moment / kBlock];
    constexpr float kEmpty = std::numeric_limits<float>::quiet_NaN();
    if (block.columns < columns) {
        std::vector<float> wider(kBlock * columns * kFields, kEmpty);
        for (std::size_t i = 0; i < row && block.columns > 0; i++)
            std::copy_n(&block.data[i * block.columns * kFields], block.columns * kFields,
                        &wider[i * columns * kFields]);
        block.data = std::move(wider);
        block.columns = columns;
    } else {
        // `forgetAfter` leaves what was there
        std::fill_n(&block.data[row * block.columns * kFields], block.columns * kFields, kEmpty);
    }
    block.times[row] = time;
    for (const ReplayCar& car : cars) {
        const auto column = columnOf(car.id);
        if (!column)
            continue;
        float* to = &block.data[(row * block.columns + *column) * kFields];
        const auto set = [to](Field field, double value) { to[field] = static_cast<float>(value); };
        set(kX, car.position.x);
        set(kY, car.position.y);
        set(kZ, car.position.z);
        set(kQx, car.orientation.x);
        set(kQy, car.orientation.y);
        set(kQz, car.orientation.z);
        set(kQw, car.orientation.w);
        set(kSpeed, car.speedKmh);
        set(kSteering, car.steering);
        set(kThrottle, car.throttle);
        set(kBrake, car.brake);
        set(kGear, car.gear);
        set(kRpm, car.rpm);
        to[kS] = single(car.s);
        to[kLap] = car.outLap ? -1.0F : single(car.lap ? std::optional<double>(*car.lap) : std::nullopt);
        to[kDistance] = single(car.distance);
        set(kFlags, (car.pit ? kInPit : 0) | (car.offTrack ? kOffTrack : 0));
    }

    end_++;
    if (size() > most_) {
        const std::size_t oldest = begin_ / kBlock;
        begin_++;
        scrolled_ = true;
        if (begin_ / kBlock != oldest)
            blocks_.erase(oldest);
    }
}

void Replay::recordDamage(double time, const std::optional<DamageReading>& damage) {
    if (damage_.empty() || damage_.back().damage != damage)
        damage_.push_back({.from = time, .damage = damage});
    if (size() == 0 || damage_.size() <= 2)
        return;
    // One from before the oldest moment stays: it is what was broken then
    std::size_t first = 0;
    while (first + 1 < damage_.size() && damage_[first + 1].from <= start() + kSame)
        first++;
    damage_.erase(damage_.begin(), damage_.begin() + static_cast<std::ptrdiff_t>(first));
}

std::optional<DamageReading> Replay::damageAt(double time) const {
    for (auto it = damage_.rbegin(); it != damage_.rend(); ++it)
        if (it->from <= time + kSame)
            return it->damage;
    return std::nullopt;
}

void Replay::recordMoment(const ReplayMoment& moment) {
    if (!std::isfinite(moment.time))
        return;
    if (moment.kind != ReplayMoment::Kind::Best)
        for (auto it = moments_.rbegin(); it != moments_.rend() && moment.time - it->time <= kOneMoment;
             ++it) {
            const bool same = it->car == moment.car && it->other == moment.other;
            const bool turned = moment.other == it->car && it->other == moment.car;
            if (it->kind != moment.kind || (!same && !turned))
                continue;
            it->value = std::max(it->value, moment.value);
            return;
        }
    moments_.push_back(moment);
    std::size_t gone = moments_.size() > kMostMoments ? moments_.size() - kMostMoments : 0;
    if (size() > 0)
        while (gone < moments_.size() && moments_[gone].time < start() - kSame)
            gone++;
    moments_.erase(moments_.begin(), moments_.begin() + static_cast<std::ptrdiff_t>(gone));
}

std::span<const ReplayMoment> Replay::moments() const {
    if (size() == 0)
        return {};
    const auto first = std::ranges::find_if(
        moments_, [&](const ReplayMoment& moment) { return !(moment.time < start() - kSame); });
    return std::span(first, moments_.end());
}

void Replay::forgetAfter(double time) {
    if (std::isnan(time))
        return;
    while (!damage_.empty() && damage_.back().from > time + kSame)
        damage_.pop_back();
    while (!moments_.empty() && moments_.back().time > time + kSame)
        moments_.pop_back();
    while (size() > 0 && end() > time + kSame)
        end_--;
    if (size() == 0) {
        blocks_.clear();
        begin_ = end_ = 0;
        for (Column& column : columns_) {
            column.first = kNever;
            column.last.reset();
        }
        return;
    }
    blocks_.erase(blocks_.upper_bound((end_ - 1) / kBlock), blocks_.end());
    for (std::size_t i = 0; i < columns_.size(); i++) {
        Column& column = columns_[i];
        if (!column.last || *column.last < end_)
            continue;
        column.last.reset();
        for (std::size_t moment = end_; moment-- > begin_ && !column.last;)
            if (find(moment, i) != nullptr)
                column.last = moment;
        if (!column.last)
            column.first = kNever;
    }
}

std::size_t Replay::bytes() const {
    std::size_t out = 0;
    for (const auto& [number, block] : blocks_)
        out += sizeof(block.times) + block.data.size() * sizeof(float);
    return out;
}

std::vector<int> Replay::cars() const {
    std::vector<int> out;
    for (const Column& column : columns_)
        if (size() > 0 && column.last && *column.last >= begin_ && column.first < end_)
            out.push_back(column.car);
    std::ranges::sort(out);
    return out;
}

Replay::Between Replay::around(double time) const {
    Between out{.before = 0, .after = size() - 1};
    while (out.after - out.before > 1) {
        const std::size_t middle = (out.before + out.after) / 2;
        (timeAt(middle) <= time ? out.before : out.after) = middle;
    }
    return out;
}

std::optional<ReplayCar> Replay::read(std::size_t i, std::size_t column) const {
    const float* car = find(begin_ + i, column);
    if (car == nullptr)
        return std::nullopt;
    const auto known = [car](Field field) -> std::optional<double> {
        return std::isnan(car[field]) ? std::nullopt : std::optional<double>(car[field]);
    };
    ReplayCar out;
    out.id = columns_[column].car;
    out.position = {car[kX], car[kY], car[kZ]};
    out.orientation = {car[kQx], car[kQy], car[kQz], car[kQw]};
    out.speedKmh = car[kSpeed];
    out.steering = car[kSteering];
    out.throttle = car[kThrottle];
    out.brake = car[kBrake];
    out.gear = static_cast<int>(js::round(car[kGear]));
    out.rpm = car[kRpm];
    out.s = known(kS);
    if (const auto lap = known(kLap)) {
        out.outLap = *lap < 0.0;
        out.lap = out.outLap ? 0 : static_cast<int>(js::round(*lap));
    }
    out.distance = known(kDistance);
    const int flags = static_cast<int>(car[kFlags]);
    out.pit = (flags & kInPit) != 0;
    out.offTrack = (flags & kOffTrack) != 0;
    return out;
}

std::optional<ReplayCar> Replay::recorded(std::size_t i, int car) const {
    const auto column = columnOf(car);
    return column ? read(i, *column) : std::nullopt;
}

std::size_t Replay::indexAt(double time) const {
    return time >= end() ? size() - 1 : around(time).before;
}

std::vector<ReplayCar> Replay::at(double time) const {
    if (size() == 0 || std::isnan(time))
        return {};
    time = js::min(js::max(time, start()), end());
    const auto [before, after] = around(time);
    const double from = timeAt(before);
    const double span = timeAt(after) - from;
    const double f = span > 0.0 ? js::min(js::max((time - from) / span, 0.0), 1.0) : 0.0;
    std::vector<ReplayCar> out;
    for (std::size_t column = 0; column < columns_.size(); column++) {
        const std::optional<ReplayCar> a = f < 1.0 ? read(before, column) : std::nullopt;
        const std::optional<ReplayCar> b = f > 0.0 ? read(after, column) : std::nullopt;
        if (a && b)
            out.push_back(between(*a, *b, f));
        else if (a || b)
            // It came or went between the two
            out.push_back(a ? *a : *b);
    }
    return out;
}

std::vector<Replay::Inputs> Replay::inputs(int car, double time, double seconds, std::size_t most) const {
    const auto column = columnOf(car);
    if (!column || size() == 0 || std::isnan(time))
        return {};
    const std::size_t last = indexAt(time);
    std::size_t first = last;
    while (first > 0 && last - first + 1 < most && timeAt(first - 1) > time - seconds)
        first--;
    std::vector<Inputs> out;
    for (std::size_t i = first; i <= last; i++)
        if (const float* at = find(begin_ + i, *column))
            out.push_back({.age = js::max(0.0, time - timeAt(i)),
                           .throttle = at[kThrottle],
                           .brake = at[kBrake],
                           .steering = at[kSteering]});
    return out;
}

Vector3 Replay::velocityAt(double time, int car) const {
    const auto column = columnOf(car);
    if (!column || size() < 2 || std::isnan(time))
        return {};
    const auto [before, after] = around(js::min(js::max(time, start()), end()));
    const double seconds = timeAt(after) - timeAt(before);
    const float* a = find(begin_ + before, *column);
    const float* b = find(begin_ + after, *column);
    if (!(seconds > 1e-5) || a == nullptr || b == nullptr)
        return {};
    const auto speed = [&](Field field) { return (double{b[field]} - double{a[field]}) / seconds; };
    return {speed(kX), speed(kY), speed(kZ)};
}

std::vector<Replay::Lap> Replay::laps() const {
    std::vector<Lap> out;
    const auto column = columnOf(ReplayCar::kPlayer);
    if (!column)
        return out;
    const auto lapAt = [&](std::size_t i) -> float {
        const float* car = blocks_.at((begin_ + i) / kBlock).car((begin_ + i) % kBlock, *column);
        return car != nullptr ? car[kLap] : std::numeric_limits<float>::quiet_NaN();
    };
    // Every half second, and then back to the very moment
    const auto step = static_cast<std::size_t>(js::max(1.0, js::round(0.5 / interval_)));
    float last = -1.0F;
    for (std::size_t i = 0; i < size(); i += step) {
        const float lap = lapAt(i);
        if (!(lap > 0.0F) || lap == last)
            continue;
        std::size_t exact = i;
        while (exact > 0 && exact + step > i && lapAt(exact - 1) == lap)
            exact--;
        out.push_back({.lap = static_cast<int>(js::round(lap)), .time = timeAt(exact)});
        last = lap;
    }
    return out;
}

void MomentWatch::reset() {
    *this = {};
}

void MomentWatch::touched(int car) {
    if (std::ranges::find(touched_, car) == touched_.end())
        touched_.push_back(car);
}

void MomentWatch::judgeBest(double time, int car, std::optional<double> best, Replay& replay) {
    if (best && !(*best > 0.0))
        best.reset();
    // One from before it is seen is no moment of the replay
    const auto [known, first] =
        bests_.try_emplace(car, best.value_or(std::numeric_limits<double>::infinity()));
    if (first || !best || *best >= known->second)
        return;
    known->second = *best;
    replay.recordMoment({.time = time, .kind = ReplayMoment::Kind::Best, .car = car, .value = *best});
}

void MomentWatch::record(double time, std::span<const ReplayCar> cars, const Player& player,
                         std::span<const std::optional<double>> bests, Replay& replay) {
    using Kind = ReplayMoment::Kind;
    // Farther than this from its middle nobody touched it (m)
    constexpr double kReach = 7.0;
    // Slower into a wall it only brushed it (m/s)
    constexpr double kHits = 3.0;
    const auto nearest = [&](const ReplayCar& me) {
        std::optional<int> out;
        double least = kReach * kReach;
        for (const ReplayCar& car : cars) {
            const double x = car.position.x - me.position.x;
            const double z = car.position.z - me.position.z;
            if (car.id == me.id || !(x * x + z * z < least))
                continue;
            least = x * x + z * z;
            out = car.id;
        }
        return out;
    };
    const auto find = [&](int id) { return std::ranges::find(cars, id, &ReplayCar::id); };
    for (std::size_t i = 0; i < cars.size() && i < bests.size(); i++)
        if (cars[i].id != ReplayCar::kPlayer)
            judgeBest(time, cars[i].id, bests[i], replay);
    for (const int id : std::exchange(touched_, {}))
        if (const auto me = find(id); me != cars.end())
            if (const auto other = nearest(*me))
                replay.recordMoment({.time = time, .kind = Kind::Contact, .car = id, .other = other});
    const auto me = find(ReplayCar::kPlayer);
    if (std::exchange(contacts_, player.contacts).value_or(player.contacts) != player.contacts &&
        me != cars.end())
        replay.recordMoment({.time = time,
                             .kind = Kind::Contact,
                             .car = ReplayCar::kPlayer,
                             .other = nearest(*me),
                             .value = player.contactSpeed});
    if (std::exchange(walls_, player.walls).value_or(player.walls) != player.walls &&
        player.wallSpeed >= kHits)
        replay.recordMoment(
            {.time = time, .kind = Kind::Wall, .car = ReplayCar::kPlayer, .value = player.wallSpeed});
    if (me != cars.end() && static_cast<std::size_t>(me - cars.begin()) < bests.size())
        judgeBest(time, ReplayCar::kPlayer, bests[static_cast<std::size_t>(me - cars.begin())], replay);
}

} // namespace lcd
