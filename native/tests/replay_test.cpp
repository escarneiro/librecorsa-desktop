// The replay, against the web version's (tests/replay_reference.inc, from tools/replay-reference.ts)
#include "sim/replay.hpp"

#include "core/jsmath.hpp"
#include "fingerprint.hpp"
#include "sim/replay_highlights.hpp"
#include "sim/replay_player.hpp"
#include "sim/replay_view.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

using namespace lcd;

namespace {

#include "replay_reference.inc"

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

struct Made {
    bool chance(double share) { return within(0.0, 1.0) < share; }
    int pick(double n) { return static_cast<int>(within(0.0, n)); }
    double within(double low, double high) { return in.within(low, high); }

    ReplayCar car(int id) {
        ReplayCar c;
        c.id = id;
        c.position.x = within(-900.0, 900.0);
        c.position.y = within(-20.0, 20.0);
        c.position.z = within(-900.0, 900.0);
        c.orientation.x = within(-1.0, 1.0);
        c.orientation.y = within(-1.0, 1.0);
        c.orientation.z = within(-1.0, 1.0);
        c.orientation.w = within(-1.0, 1.0);
        c.speedKmh = within(0.0, 300.0);
        c.steering = within(-1.0, 1.0);
        c.throttle = within(0.0, 1.0);
        c.brake = within(0.0, 1.0);
        c.gear = pick(9.0) - 1;
        c.rpm = within(0.0, 9000.0);
        if (chance(0.9))
            c.s = chance(0.2) ? within(0.0, 10.0) : chance(0.2) ? within(4990.0, 5000.0) : within(0.0, 900.0);
        if (chance(0.9))
            c.lap = pick(9.0);
        c.outLap = chance(0.1);
        if (chance(0.7))
            c.distance = within(0.0, 20000.0);
        c.pit = chance(0.2);
        c.offTrack = chance(0.2);
        return c;
    }
    void move(ReplayCar& c) {
        c.position.x += within(-4.0, 4.0);
        c.position.y += within(-0.1, 0.1);
        c.position.z += within(-4.0, 4.0);
        for (double* q : {&c.orientation.x, &c.orientation.y, &c.orientation.z, &c.orientation.w})
            *q += within(-0.02, 0.02);
        if (chance(0.1))
            c.orientation = {-c.orientation.x, -c.orientation.y, -c.orientation.z, -c.orientation.w};
        c.speedKmh += within(-2.0, 2.0);
        if (c.s)
            *c.s += within(0.0, 4.0);
        if (c.lap && chance(0.02))
            ++*c.lap;
        if (chance(0.05))
            c.pit = !c.pit;
    }
    std::optional<DamageReading> damage() {
        if (chance(0.3))
            return std::nullopt;
        DamageReading out;
        out.front = pick(3.0) / 4.0;
        out.overall = pick(2.0);
        out.out = chance(0.3);
        out.suspension[3] = pick(2.0);
        out.punctured[0] = chance(0.5);
        return out;
    }

    Inputs in;
};

void add(Fingerprint& print, std::span<const ReplayMoment> moments) {
    print.add(static_cast<double>(moments.size()));
    for (const ReplayMoment& m : moments)
        for (const double v : {m.time, static_cast<double>(m.kind), static_cast<double>(m.car),
                               static_cast<double>(m.other.value_or(-1)), m.value})
            print.add(v);
}

void look(Made& made, Fingerprint& print, const Replay& replay, double last) {
    for (const double v : {static_cast<double>(replay.size()), replay.start(), replay.end(), replay.length(),
                           replay.full() ? 1.0 : 0.0, static_cast<double>(replay.bytes())})
        print.add(v);
    const std::vector<int> cars = replay.cars();
    print.add(static_cast<double>(cars.size()));
    for (const int id : cars)
        print.add(id);
    for (const Replay::Lap& lap : replay.laps()) {
        print.add(lap.lap);
        print.add(lap.time);
    }
    add(print, replay.moments());
    for (int k = 0; k < 6; k++) {
        double t = kNone;
        if (k == 1 && replay.size() > 0) {
            // As close to a recorded moment as one can ask: found by how many came before it
            const int n = made.pick(static_cast<double>(replay.size()));
            t = replay.timeAt(static_cast<std::size_t>(n));
        } else if (k > 0) {
            t = made.within(-1.0, last + 1.0);
        }
        for (const ReplayCar& c : replay.at(t))
            for (const double v : {static_cast<double>(c.id),
                                   c.position.x,
                                   c.position.y,
                                   c.position.z,
                                   c.orientation.x,
                                   c.orientation.y,
                                   c.orientation.z,
                                   c.orientation.w,
                                   c.speedKmh,
                                   c.steering,
                                   c.throttle,
                                   c.brake,
                                   static_cast<double>(c.gear),
                                   c.rpm,
                                   c.s.value_or(-1.0),
                                   static_cast<double>(c.lap.value_or(-1)),
                                   c.outLap ? 1.0 : 0.0,
                                   c.distance.value_or(-1.0),
                                   c.pit ? 1.0 : 0.0,
                                   c.offTrack ? 1.0 : 0.0})
                print.add(v);
        const Vector3 v = replay.velocityAt(t, made.pick(6.0));
        print.add(v.x);
        print.add(v.y);
        print.add(v.z);
        const std::optional<DamageReading> d = replay.damageAt(t);
        print.add(d ? d->front : -1.0);
        print.add(d ? d->overall : -1.0);
        print.add(d && d->out ? 1.0 : 0.0);
        print.add(d ? d->suspension[3] : -1.0);
        print.add(d && d->punctured[0] ? 1.0 : 0.0);
    }
}

} // namespace

TEST_CASE("replay: recorded, cut off and played as the web version does it") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double hz = made.chance(0.5) ? 20.0 : 4.0;
        const double seconds = made.chance(0.3) ? made.within(2.0, 20.0) : made.within(20.0, 200.0);
        Replay replay(seconds, hz, static_cast<std::size_t>(2 + made.pick(6.0)));
        double t = made.within(0.0, 3.0);
        int next = 1;
        std::vector<ReplayCar> cars{made.car(0)};
        const int rounds = 1 + made.pick(4.0);
        for (int r = 0; r < rounds; r++) {
            const int n = made.pick(i % 10 == 0 ? 1500.0 : 200.0);
            for (int k = 0; k < n; k++) {
                if (made.chance(0.03))
                    cars.push_back(made.car(next++));
                if (!cars.empty() && made.chance(0.03))
                    cars.erase(cars.begin() + made.pick(static_cast<double>(cars.size())));
                if (made.chance(0.01) && std::ranges::find(cars, 0, &ReplayCar::id) == cars.end())
                    cars.insert(cars.begin(), made.car(0));
                for (ReplayCar& car : cars)
                    made.move(car);
                replay.record(t, cars);
                if (made.chance(0.05))
                    replay.recordDamage(t, made.damage());
                if (made.chance(0.1)) {
                    ReplayMoment moment;
                    moment.time = t;
                    moment.kind = static_cast<ReplayMoment::Kind>(made.pick(3.0));
                    moment.car = made.pick(4.0);
                    if (made.chance(0.6))
                        moment.other = made.pick(4.0);
                    moment.value = made.within(0.0, 20.0);
                    replay.recordMoment(moment);
                }
                t += made.chance(0.05) ? made.within(0.0, 0.3) : 1.0 / hz;
                if (made.chance(0.01))
                    t -= made.within(0.0, 0.2);
            }
            look(made, print, replay, t);
            if (made.chance(0.5)) {
                const double from = replay.size() > 0 ? replay.start() : 0.0;
                replay.forgetAfter(made.chance(0.05)   ? -5.0
                                   : made.chance(0.05) ? kNone
                                                       : made.within(from, t + 0.1));
                t = replay.size() == 0 ? t : replay.end() + 1.0 / hz;
                look(made, print, replay, t);
            } else if (made.chance(0.1)) {
                replay.clear();
                look(made, print, replay, t);
            }
        }
    }
    CHECK(print.matches(kReferences[0]));
}

TEST_CASE("replay: contacts, walls and best laps are noticed as in the web version") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        Replay replay(1000.0);
        MomentWatch watch;
        const int count = 2 + made.pick(5.0);
        MomentWatch::Player player;
        player.contacts = static_cast<std::uint64_t>(made.pick(2.0));
        player.walls = static_cast<std::uint64_t>(made.pick(2.0));
        std::vector<std::optional<double>> bests(static_cast<std::size_t>(count));
        double t = 0.0;
        const int n = 20 + made.pick(100.0);
        for (int k = 0; k < n; k++) {
            for (int step = 0; step < 3; step++)
                if (made.chance(0.1))
                    watch.touched(1 + made.pick(count));
            std::vector<ReplayCar> cars;
            for (int c = 0; c < count; c++) {
                ReplayCar& car = cars.emplace_back(made.car(c));
                car.position.x = made.within(0.0, 12.0);
                car.position.z = made.within(0.0, 12.0);
            }
            player.contacts += made.chance(0.1) ? 1 : 0;
            player.walls += made.chance(0.1) ? 1 : 0;
            player.contactSpeed = made.within(0.0, 9.0);
            player.wallSpeed = made.within(0.0, 9.0);
            for (std::optional<double>& best : bests)
                if (made.chance(0.05))
                    best = made.chance(0.1) ? 0.0 : made.within(60000.0, 90000.0);
            replay.record(t, cars);
            watch.record(t, cars, player, bests, replay);
            if (made.chance(0.01))
                watch.reset();
            t += made.chance(0.1) ? 1.5 : 0.05;
        }
        add(print, replay.moments());
    }
    CHECK(print.matches(kReferences[1]));
}

TEST_CASE("replay: the followed car's place, inputs and trace are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        Replay replay(made.chance(0.5) ? 6.0 : 1000.0);
        std::vector<ReplayCar> cars;
        for (int c = 0; c < 4; c++)
            cars.push_back(made.car(c));
        double t = made.within(0.0, 3.0);
        const int n = 1 + made.pick(200.0);
        for (int k = 0; k < n; k++) {
            for (ReplayCar& car : cars)
                made.move(car);
            for (ReplayCar& car : cars)
                car.throttle = made.within(-0.2, 1.2);
            std::vector<ReplayCar> there;
            for (const ReplayCar& car : cars)
                if (made.chance(0.95))
                    there.push_back(car);
            replay.record(t, there);
            t += made.chance(0.05) ? made.within(0.0, 1.0) : 0.05;
        }
        for (int k = 0; k < 8; k++) {
            const double at = k == 0   ? kNone
                              : k == 1 ? replay.start()
                              : k == 2 ? replay.end()
                                       : made.within(-1.0, t + 1.0);
            const int id = made.pick(5.0);
            const int most = made.chance(0.3) ? 1 + made.pick(20.0) : 100;
            const double seconds = made.chance(0.3) ? made.within(0.0, 3.0) : 5.0;
            const auto trace = replay.inputs(id, at, seconds, static_cast<std::size_t>(most));
            print.add(static_cast<double>(trace.size()));
            for (const Replay::Inputs& now : trace)
                for (const double v : {now.age, now.throttle, now.brake, now.steering})
                    // The web keeps them in single precision
                    print.add(static_cast<float>(v));
            std::vector<ReplayCar> frame = replay.at(at);
            for (ReplayCar& car : frame) {
                if (made.chance(0.1))
                    car.speedKmh = made.chance(0.5) ? kNone : -3.0;
                if (made.chance(0.1))
                    car.rpm = made.chance(0.5) ? std::numeric_limits<double>::infinity() : -3.0;
                if (made.chance(0.1))
                    car.throttle = kNone;
                if (made.chance(0.1))
                    car.brake = made.within(-1.0, 2.0);
                if (made.chance(0.1))
                    car.steering = made.chance(0.3) ? kNone : made.within(-2.0, 2.0);
            }
            const std::optional<ReplayView> view = replayView(frame, id);
            print.add(view ? 1.0 : 0.0);
            if (view)
                for (const double v :
                     {view->speedKmh, static_cast<double>(view->gear), view->rpm, view->throttle, view->brake,
                      view->steering, static_cast<double>(view->position.value_or(-1)),
                      static_cast<double>(view->of), view->pit ? 1.0 : 0.0, view->offTrack ? 1.0 : 0.0})
                    print.add(v);
        }
    }
    CHECK(print.matches(kReferences[2]));
}

TEST_CASE("replay: what one of two moments doesn't know is the other's") {
    ReplayCar first;
    first.position = {1.0, 2.0, 3.0};
    first.s = 100.0;
    first.distance = 50.0;
    ReplayCar second = first;
    second.s.reset();
    second.distance.reset();
    second.lap = 3;
    Replay replay;
    replay.record(0.0, std::array{first});
    replay.record(0.05, std::array{second});
    for (const double time : {0.01, 0.04}) {
        const std::vector<ReplayCar> cars = replay.at(time);
        REQUIRE(cars.size() == 1);
        CHECK(cars[0].lap == 3);
        CHECK(cars[0].s == 100.0);
        CHECK(cars[0].distance == 50.0);
    }
}

TEST_CASE("replay: played forwards, backwards and in steps") {
    ReplayPlayer player(10.0, 20.0, false, true);
    CHECK(player.time() == 17.0);
    CHECK(player.sounds());
    player.advance(1.0);
    CHECK(player.time() == 18.0);
    CHECK(player.moved() == 1.0);
    player.setSpeed(0.25);
    player.advance(2.0);
    CHECK(player.time() == 18.5);
    CHECK(player.wheels() == 0.25);
    player.setSpeed(8.0);
    CHECK(player.wheels() == 4.0);
    player.advance(1.0);
    CHECK(player.time() == 20.0);
    CHECK_FALSE(player.playing());
    CHECK_FALSE(player.sounds());
    CHECK(player.wheels() == 0.0);
    // From the end on it goes on from the start
    player.toggle();
    CHECK(player.time() == 10.0);
    CHECK(player.playing());
    player.advance(0.0);
    CHECK(player.moved() == 0.0);
    // Nothing is left that way
    player.toggle();
    player.setSpeed(-1.0);
    CHECK_FALSE(player.playing());
    player.toggle();
    CHECK(player.time() == 20.0);
    CHECK_FALSE(player.sounds());
    player.advance(4.0);
    CHECK(player.time() == 16.0);
    CHECK(player.moved() == -4.0);
    CHECK(player.wheels() == -1.0);
    player.step(1);
    CHECK_FALSE(player.playing());
    CHECK(player.time() == doctest::Approx(16.05));
    player.advance(1.0);
    CHECK(player.time() == doctest::Approx(16.05));
    CHECK(player.moved() == doctest::Approx(0.05));
    player.step(-1);
    CHECK(player.time() == doctest::Approx(16.0));
    player.setSpeed(2.0);
    CHECK(player.playing());
    player.seek(99.0);
    CHECK(player.time() == 20.0);
    player.seek(-1.0);
    CHECK(player.time() == 10.0);
    CHECK(ReplayPlayer(0.0, 2.0, false, false).time() == 0.0);
    CHECK(ReplayPlayer(10.0, 20.0, true, false).time() == 10.0);
}

TEST_CASE("replay: the web version's highlights are found, and played one after another") {
    Made made;
    Fingerprint print;
    std::array<int, 6> kinds{};
    for (int i = 0; i < kReferenceCount; i++) {
        const double hz = made.chance(0.7) ? 20.0 : 3.0;
        Replay replay(made.chance(0.3) ? made.within(5.0, 40.0) : 1000.0, hz);
        struct Car {
            double heading = 0.0, speed = 0.0, slip = 0.0, x = 0.0, z = 0.0, distance = 0.0;
            bool pit = false, off = false;
        };
        std::vector<Car> cars(static_cast<std::size_t>(1 + made.pick(6.0)));
        for (Car& c : cars) {
            c.heading = made.within(-3.0, 3.0);
            c.speed = made.within(5.0, 60.0);
            c.x = made.within(-50.0, 50.0);
            c.z = made.within(-50.0, 50.0);
            c.distance = made.within(0.0, 30.0);
        }
        double t = made.within(0.0, 3.0);
        const int n = made.pick(1500.0);
        for (int k = 0; k < n; k++) {
            std::vector<ReplayCar> now;
            for (std::size_t id = 0; id < cars.size(); id++) {
                Car& c = cars[id];
                c.heading += made.within(-0.05, 0.05);
                c.speed += made.within(-1.0, 1.0);
                if (made.chance(0.02))
                    c.slip = made.chance(0.6) ? 0.0 : made.within(-1.0, 1.0);
                if (made.chance(0.003))
                    c.pit = !c.pit;
                if (made.chance(0.02))
                    c.off = !c.off;
                c.x += (js::sin(c.heading + c.slip) * c.speed) / hz;
                c.z += (js::cos(c.heading + c.slip) * c.speed) / hz;
                c.distance += c.speed / hz + made.within(-0.5, 0.5);
                if (made.chance(0.001))
                    c.distance += 100.0;
                ReplayCar car;
                car.id = static_cast<int>(id);
                car.position = {c.x, 0.0, c.z};
                car.orientation = {0.0, js::sin(c.heading / 2.0), 0.0, js::cos(c.heading / 2.0)};
                if (made.chance(0.998))
                    car.distance = c.distance;
                car.pit = c.pit;
                car.offTrack = c.off;
                if (made.chance(0.999))
                    now.push_back(car);
            }
            replay.record(t, now);
            if (made.chance(0.005)) {
                ReplayMoment moment;
                moment.time = t;
                moment.kind = static_cast<ReplayMoment::Kind>(made.pick(3.0));
                moment.car = made.pick(4.0);
                if (made.chance(0.6))
                    moment.other = made.pick(4.0);
                moment.value = made.within(-1.0, 20.0);
                replay.recordMoment(moment);
            }
            t += made.chance(0.002) ? made.within(0.0, 3.0) : 1.0 / hz;
        }
        for (const int most : {30, 5, made.pick(3.0)}) {
            const std::vector<ReplayHighlight> found = findHighlights(replay, static_cast<std::size_t>(most));
            print.add(static_cast<double>(found.size()));
            for (const ReplayHighlight& h : found) {
                kinds[static_cast<std::size_t>(h.kind)]++;
                for (const double v : {h.time, static_cast<double>(h.kind), static_cast<double>(h.car),
                                       static_cast<double>(h.other.value_or(-1)), h.score})
                    print.add(v);
            }
            HighlightReel reel(found, replay.start(), replay.end());
            for (const ReplayWindow& window : reel.windows()) {
                print.add(window.from);
                print.add(window.to);
            }
            for (bool more = reel.go(0); more; more = reel.go(reel.index() + 1))
                print.add(static_cast<double>(reel.index()));
        }
    }
    CHECK(print.matches(kReferences[3]));
    for (const int n : kinds)
        CHECK(n > 50);
}
