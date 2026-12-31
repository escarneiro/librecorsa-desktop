#include "net/remote_cars.hpp"

#include "content/clip.hpp"
#include "core/jsmath.hpp"
#include "net/messages.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

// Ported from the web version's src/lib/sim/multiplayer-sync.ts (ingestPacket, takeServerStates,
// updateTiming, fastestRttMs, addRttSample, resetPeerBufferForClockRestart, silentMs, predictPeer, and
// update's part of them)

namespace lcd::net {

namespace {

/// The quickest trip is looked for over so long (s), and to and fro (ms)
constexpr double kGapWindow = 15.0;
constexpr double kTripWindow = 60'000.0;
constexpr std::size_t kMostTrips = 300;
constexpr std::size_t kMostTimed = 64;
/// A sender's clock is followed no faster than this (ms a second); a greater change is taken at once (ms),
/// and one still greater is another clock
constexpr double kClockSlide = 5.0;
constexpr double kClockSnap = 40.0;
constexpr double kOtherClock = 250.0;
// A program started anew counts from nothing: so many packets on the new count, apart from each other, within
// so long (ms)
constexpr double kRestartWindow = 1000.0;
constexpr double kRestartStep = 10.0;
constexpr std::int64_t kRestartMost = 120;
// A car goes on as it was for so long (s): with its acceleration, then without
constexpr double kCarryOn = 0.3;
constexpr double kAccelerate = 0.12;
constexpr double kMostAcceleration = 60.0;
/// Then it rolls out (s), its speed going at this rate
constexpr double kCoast = 1.0;
constexpr double kCoastDecay = 0.45;
constexpr double kTurnDecay = 1.2;
// Silent so long (ms): faint, not drawn, forgotten
constexpr double kFaint = 500.0;
constexpr double kHidden = 2000.0;
constexpr double kGone = 5000.0;
/// This program itself stood still if a frame comes so late (ms)
constexpr double kStall = 250.0;
/// A correction is blended out over this (s), one of more than so many metres no faster than so many a second
constexpr double kBlend = 0.1;
constexpr double kCatchUp = 24.0;
constexpr double kGlide = 3.0;
/// Further than this it is put there
constexpr double kPut = 15.0;
/// Then nobody touches it for a moment (ms)
constexpr double kGrace = 400.0;
constexpr double kLossWindow = 5000.0;
constexpr std::size_t kMostSnapshots = 12;
constexpr Vector3 kUp{0.0, 1.0, 0.0};

Vector3 vectorOf(const std::array<double, 3>& v) {
    return {v[0], v[1], v[2]};
}

} // namespace

RemoteCars::Car* RemoteCars::find(std::string_view peer) const {
    const auto found = std::ranges::find_if(cars_, [&](const auto& car) { return car->drawn.peer == peer; });
    return found != cars_.end() ? found->get() : nullptr;
}

RemoteCars::Car& RemoteCars::known(const CarPacket& packet, double now) {
    if (Car* const car = find(packet.peer))
        return *car;
    auto made = std::make_unique<Car>();
    made->drawn.peer = packet.peer;
    made->drawn.computer = isComputerId(packet.peer);
    made->drawn.position = vectorOf(packet.position);
    made->drawn.turn = {packet.turn[0], packet.turn[1], packet.turn[2], packet.turn[3]};
    made->drawn.velocity = vectorOf(packet.velocity);
    made->countedFrom = now;
    made->lastArrival = now;
    made->clockAt = now;
    return *cars_.emplace_back(std::move(made));
}

// ---- Clocks ----

void RemoteCars::measured(const std::string& peer, double roundTrip, double now) {
    if (!roundTrips_.contains(peer) && roundTrips_.size() >= kMostTimed)
        roundTrips_.clear();
    auto& all = roundTrips_[peer];
    all.emplace_back(now, roundTrip);
    const auto fresh =
        std::ranges::find_if(all, [&](const auto& one) { return one.first > now - kTripWindow; });
    all.erase(all.begin(), fresh);
    if (all.size() > kMostTrips)
        all.erase(all.begin());
}

std::optional<double> RemoteCars::roundTrip(const std::string& peer, double now) const {
    auto found = roundTrips_.find(isComputerId(peer) && !timedBy_.empty() ? timedBy_ : peer);
    if (found == roundTrips_.end() && allTimedBy_ && !timedBy_.empty())
        found = roundTrips_.find(timedBy_);
    if (found == roundTrips_.end())
        return std::nullopt;
    std::optional<double> best;
    for (const auto& [at, took] : found->second)
        if (at > now - kTripWindow && (!best || took < *best))
            best = took;
    return best;
}

void RemoteCars::timeBy(std::string host, bool everybody) {
    timedBy_ = std::move(host);
    allTimedBy_ = everybody;
}

void RemoteCars::findClock(Car& car, const CarPacket& packet, double now) const {
    // The quickest packet of late took the shortest way and no more: less half the quickest time to and fro,
    // what is left is how far the clocks are apart. A late packet only ever adds
    const double gap = now - (packet.at + packet.delay.value_or(0.0));
    const double second = std::floor(now / 1000.0);
    if (!car.gaps.empty() && car.gaps.back().first == second)
        car.gaps.back().second = js::min(car.gaps.back().second, gap);
    else
        car.gaps.emplace_back(second, gap);
    std::erase_if(car.gaps, [&](const auto& one) { return one.first <= second - kGapWindow; });
    double least = gap;
    for (const auto& one : car.gaps)
        least = js::min(least, one.second);
    const std::optional<double> trip = roundTrip(car.drawn.peer, now);
    const double wanted = least - trip.value_or(0.0) / 2.0;
    if (!car.clock || std::abs(wanted - *car.clock) > kClockSnap || (trip && !car.clockHadTrip)) {
        if (car.clock && std::abs(wanted - *car.clock) > kOtherClock)
            car.snapshots.clear();
        car.clock = wanted;
    } else {
        const double step = (kClockSlide * js::max(0.0, now - car.clockAt)) / 1000.0;
        car.clock = *car.clock + js::max(-step, js::min(step, wanted - *car.clock));
    }
    car.clockAt = now;
    car.clockHadTrip = trip.has_value();
}

// ---- What comes in ----

void RemoteCars::reset(Car& car, double now) {
    car.snapshots.clear();
    car.clock.reset();
    car.clockAt = now;
    car.clockHadTrip = false;
    car.gaps.clear();
    car.lastStamp = kNever;
    car.lastNumber = -1;
    car.received = 0.0;
    car.expected = 0.0;
    car.countedFrom = now;
    car.loss = 0.0;
    car.arrivedBefore = false;
    car.jitter = 0.0;
    car.restart.reset();
    car.placed = false;
    car.hidden = false;
    car.overStall = false;
    car.newest = kNever;
    car.correction = {};
    car.turnCorrection = {};
}

/// A packet older than the last one: overtaken on the way, or by a program that was started anew?
bool RemoteCars::startsAnew(Car& car, const CarPacket& packet, double now) {
    const std::int64_t number = packet.number;
    // Then its count is low again too, as well as its clock
    if (car.lastStamp - packet.at <= kOtherClock || number >= car.lastNumber || number > kRestartMost) {
        car.restart.reset();
        return false;
    }
    const Restart fresh{packet.at, number, 1, now, now};
    if (!car.restart || now - car.restart->first > kRestartWindow) {
        car.restart = fresh;
    } else if (packet.at > car.restart->lastAt && number > car.restart->lastNumber) {
        // (Several that come at once are one)
        if (now - car.restart->last >= kRestartStep) {
            car.restart->lastAt = packet.at;
            car.restart->lastNumber = number;
            car.restart->last = now;
            car.restart->count++;
        }
    } else {
        car.restart = fresh;
    }
    return car.restart->count >= 2;
}

void RemoteCars::take(const CarPacket& packet, double now, int merged) {
    Car& car = known(packet, now);
    double lastStamp = car.lastStamp;
    if (packet.at <= car.lastStamp) {
        if (!startsAnew(car, packet, now))
            return;
        reset(car, now);
        lastStamp = kNever;
    } else {
        car.restart.reset();
    }
    car.lastStamp = packet.at;
    findClock(car, packet, now);
    double at = packet.at + car.clock.value_or(0.0);
    // Always later than the last, while the clock is followed
    if (!car.snapshots.empty() && at <= car.snapshots.back().at)
        at = car.snapshots.back().at + 1.0;

    // What was lost, by the sender's own count
    const std::int64_t number = packet.number;
    const double expected = car.lastNumber >= 0 && number > car.lastNumber
                                ? js::min(100.0, static_cast<double>(number - car.lastNumber))
                                : 1.0;
    car.received += js::min(expected, 1.0 + js::max(0.0, static_cast<double>(merged)));
    car.expected += expected;
    car.lastNumber = number;
    if (now - car.countedFrom > kLossWindow) {
        car.loss = js::max(0.0, js::round((1.0 - car.received / car.expected) * 1000.0) / 10.0);
        car.received = 0.0;
        car.expected = 0.0;
        car.countedFrom = now;
    }
    // How unevenly they come. Not over a pause of this program's own, when they waited here
    const bool acrossStall = (lastFrame_ > kNever && now - lastFrame_ > kStall) || car.lastArrival < stallTo_;
    if (car.arrivedBefore && !acrossStall && lastStamp > kNever) {
        const double off = std::abs((now - car.lastArrival) - (packet.at - lastStamp));
        car.jitter += (js::min(500.0, off) - car.jitter) * 0.1;
    }
    car.arrivedBefore = true;
    car.lastArrival = now;

    car.drawn.info = packet.info;
    car.drawn.hazard = packet.hazard;
    car.drawn.inPits = packet.inPits;
    car.drawn.offTrack = packet.offTrack;
    car.drawn.flashing = packet.flashing;
    car.snapshots.push_back({at, packet});
    if (car.snapshots.size() > kMostSnapshots)
        car.snapshots.erase(car.snapshots.begin());
}

void RemoteCars::takeFromServer(const CarPacket& packet, double now) {
    const auto found =
        std::ranges::find_if(waiting_, [&](const Waiting& one) { return one.packet.peer == packet.peer; });
    if (found == waiting_.end()) {
        waiting_.push_back({packet, now, 0});
        return;
    }
    if (packet.at >= found->packet.at) {
        const Car* const car = find(packet.peer);
        const double taken = car != nullptr ? car->lastStamp : kNever;
        const int merged = packet.at > found->packet.at && found->packet.at > taken ? 1 : 0;
        *found = {packet, now, found->merged + merged};
    } else if (found->packet.at - packet.at > kOtherClock && packet.number <= kRestartMost &&
               packet.number < found->packet.number) {
        // Started anew within this very frame
        *found = {packet, now, 0};
    }
}

// ---- What is drawn ----

double RemoteCars::silence(const Car& car, double now) const {
    // Without this program's own last pause: what came meanwhile waited here
    const double silent = now - car.lastArrival;
    const double stalled = stallTo_ - js::max(stallFrom_, car.lastArrival);
    return stalled > 0.0 ? silent - stalled : silent;
}

void RemoteCars::admit(double now, const std::function<void(const CarPacket&, double)>& each) {
    if (lastFrame_ > kNever && now - lastFrame_ > kStall) {
        stallFrom_ = lastFrame_;
        stallTo_ = now;
        for (const auto& car : cars_)
            if (car->placed)
                car->overStall = true;
    }
    lastFrame_ = now;
    for (const Waiting& one : std::exchange(waiting_, {})) {
        if (each)
            each(one.packet, one.at);
        take(one.packet, one.at, one.merged);
    }
}

const std::vector<const RemoteCar*>& RemoteCars::frame(double now) {
    admit(now, {});
    std::erase_if(cars_, [&](const auto& car) { return silence(*car, now) > kGone; });
    drawn_.clear();
    for (const auto& car : cars_) {
        if (silence(*car, now) > kHidden) {
            // Kept a while: back, it appears where it is
            car->hidden = true;
            continue;
        }
        draw(*car, now);
        drawn_.push_back(&car->drawn);
    }
    return drawn_;
}

void RemoteCars::draw(Car& car, double now) const {
    RemoteCar& out = car.drawn;
    if (car.snapshots.empty()) {
        out.solid = false;
        return;
    }
    const Snapshot& last = car.snapshots.back();
    const Snapshot* const before =
        car.snapshots.size() > 1 ? &car.snapshots[car.snapshots.size() - 2] : nullptr;
    const double age = (now - last.at) / 1000.0;
    // With its acceleration, then as fast as it was, then rolling out
    const double carried = js::min(kCarryOn, js::max(0.0, age));
    const double pushed = js::min(kAccelerate, carried);
    const double steady = carried - pushed;
    const double coast = js::max(0.0, js::min(kCoast, age) - carried);
    const auto& v = last.packet.velocity;
    double ax = 0.0;
    double ay = 0.0;
    double az = 0.0;
    if (before != nullptr) {
        const double d = (last.at - before->at) / 1000.0;
        if (d >= 0.012 && d < 0.25) {
            ax = (v[0] - before->packet.velocity[0]) / d;
            ay = (v[1] - before->packet.velocity[1]) / d;
            az = (v[2] - before->packet.velocity[2]) / d;
            const double a = js::hypot(ax, ay, az);
            if (a > kMostAcceleration) {
                const double k = kMostAcceleration / a;
                ax *= k;
                ay *= k;
                az *= k;
            }
        }
    }
    const double yawRate = last.packet.spin[1];
    double vx = v[0] + ax * pushed;
    const double vy = v[1] + ay * pushed;
    double vz = v[2] + az * pushed;
    const auto& p = last.packet.position;
    Vector3 place{p[0] + v[0] * pushed + 0.5 * ax * pushed * pushed + vx * steady,
                  p[1] + v[1] * pushed + 0.5 * ay * pushed * pushed + vy * steady,
                  p[2] + v[2] * pushed + 0.5 * az * pushed * pushed + vz * steady};
    double turned = yawRate * carried;
    if (coast > 0.0) {
        // Slower and straighter, so that it doesn't shoot into a wall while nothing is heard of it
        const double damp = js::exp(-coast * kCoastDecay);
        const double effective = (1.0 - damp) / kCoastDecay;
        const double w = yawRate * js::exp(-coast * kTurnDecay);
        const double turn = w * effective;
        turned += turn;
        const double sine = std::abs(w) > 1e-6 ? js::sin(turn) / w : effective;
        const double cosine = std::abs(w) > 1e-6 ? (js::cos(turn) - 1.0) / w : 0.0;
        place.x += vx * sine + vz * cosine;
        place.y += vy * effective;
        place.z += -vx * cosine + vz * sine;
        const double c = js::cos(turn);
        const double s = js::sin(turn);
        const double x = (vx * c - vz * s) * damp;
        vz = (vx * s + vz * c) * damp;
        vx = x;
    }
    const auto& q = last.packet.turn;
    const Quaternion heading = aroundAxis(kUp, -turned) * Quaternion{q[0], q[1], q[2], q[3]};

    const double frame =
        car.lastDrawn > 0.0 ? js::min(kStall / 1000.0, js::max(0.0, (now - car.lastDrawn) / 1000.0)) : 0.0;
    if (car.overStall && now - stallTo_ > kFaint)
        car.overStall = false;
    if (!car.placed || car.hidden) {
        car.correction = {};
        car.turnCorrection = {};
        car.untouchableUntil = now + kGrace;
        car.placed = true;
        car.hidden = false;
        car.overStall = false;
    } else if (car.overStall) {
        // It never jumped, this program stood still: its first fresh packet puts it where it is, to be
        // touched at once
        if (last.at != car.newest && age <= kCarryOn) {
            car.correction = {};
            car.turnCorrection = {};
            car.overStall = false;
        }
    } else if (last.at != car.newest) {
        // On from where it was shown, a frame later
        const Vector3 shown = out.position + out.velocity * frame;
        car.correction = shown - place;
        const double off = length(car.correction);
        if (off > kPut) {
            car.correction = {};
            car.turnCorrection = {};
            car.untouchableUntil = now + kGrace;
        } else {
            if (off > kGlide)
                car.untouchableUntil = now + kGrace;
            car.turnCorrection = (aroundAxis(kUp, -out.yawRate * frame) * out.turn) * inverted(heading);
        }
    }
    // On every frame, one with a packet too, or with a packet each frame it would never shrink. Slower on a
    // bad line
    const double over = kBlend + js::min(0.08, js::max(0.0, car.jitter - 20.0) * 0.002);
    const double keep = js::exp(-frame / over);
    const double off = length(car.correction);
    if (off > kGlide) {
        const double step = js::min(off * (1.0 - keep), js::max(0.05, kCatchUp * frame));
        car.correction = car.correction * js::max(0.0, (off - step) / off);
    } else {
        car.correction = car.correction * keep;
    }
    car.turnCorrection = slerped(car.turnCorrection, {}, 1.0 - keep);
    car.newest = last.at;
    car.lastDrawn = now;

    out.position = place + car.correction;
    out.turn = car.turnCorrection * heading;
    out.velocity = {vx, vy, vz};
    out.yawRate = yawRate;
    out.steering = last.packet.steering;
    out.wheelSpeeds = last.packet.wheelSpeeds;
    out.throttle = last.packet.throttle;
    out.brake = last.packet.brake;
    out.along = last.packet.along;
    out.speedKmh = last.packet.speedKmh;
    // Nothing new by when it came, or only what is old by its own stamp
    out.silent = silence(car, now) > kFaint || (age * 1000.0 > kFaint && !car.overStall);
    out.faltering = car.loss >= kHeavyLoss || car.jitter >= kHeavyJitter;
    out.solid =
        before != nullptr && age <= kCarryOn && !out.silent && !out.faltering && now >= car.untouchableUntil;
}

void RemoteCars::forgetComputers() {
    std::erase_if(cars_, [](const auto& car) { return car->drawn.computer; });
}

void RemoteCars::forget(std::string_view peer) {
    std::erase_if(cars_, [&](const auto& car) { return car->drawn.peer == peer; });
    std::erase_if(waiting_, [&](const Waiting& one) { return one.packet.peer == peer; });
    drawn_.clear();
}

void RemoteCars::clear() {
    cars_.clear();
    waiting_.clear();
    roundTrips_.clear();
    drawn_.clear();
}

std::optional<RemoteCars::Quality> RemoteCars::quality(std::string_view peer) const {
    const Car* const car = find(peer);
    return car != nullptr ? std::optional(Quality{car->loss, car->jitter}) : std::nullopt;
}

const RemoteCar* RemoteCars::car(std::string_view peer) const {
    const Car* const found = find(peer);
    return found != nullptr ? &found->drawn : nullptr;
}

std::vector<const RemoteCar*> RemoteCars::all() const {
    std::vector<const RemoteCar*> out;
    for (const auto& car : cars_)
        out.push_back(&car->drawn);
    return out;
}

} // namespace lcd::net
