#include "net/watch_focus.hpp"

#include <doctest/doctest.h>

#include <deque>
#include <optional>
#include <string>
#include <vector>

/// Whom a spectator's camera follows
namespace {

namespace net = lcd::net;

struct Field {
    net::RemoteCar& add(const std::string& peer, double distance, double kmh = 180.0) {
        net::RemoteCar& car = cars.emplace_back();
        car.peer = peer;
        car.speedKmh = kmh;
        car.info.race.emplace().race = "race";
        car.info.race->distance = distance;
        return car;
    }
    std::string follow(net::WatchFocus& focus, double now, std::string_view race = "race") const {
        std::vector<const net::RemoteCar*> all;
        for (const net::RemoteCar& car : cars)
            all.push_back(&car);
        return focus.follow(all, race, now).value_or("nobody");
    }
    std::deque<net::RemoteCar> cars;
};

} // namespace

TEST_CASE("watch focus: by itself the camera follows the closest fight, else the leader") {
    net::WatchFocus focus;
    Field field;
    CHECK(field.follow(focus, 0.0) == "nobody");
    CHECK_FALSE(focus.followed());
    // At 50 m/s: 2 s, 1.1 s and 3 s apart
    field.add("b", 900.0);
    field.add("a", 1000.0);
    net::RemoteCar& c = field.add("c", 845.0);
    field.add("d", 695.0);
    CHECK(field.follow(focus, 0.0) == "c");
    CHECK(focus.isAuto());

    SUBCASE("it stays with it for a while") {
        c.info.race->distance = 750.0;
        CHECK(field.follow(focus, 9999.0) == "c");
        // Nobody is within 1.2 s but c and d now
        CHECK(field.follow(focus, 10000.0) == "d");
    }
    SUBCASE("nobody fights") {
        c.info.race->distance = 800.0;
        CHECK(field.follow(focus, 10000.0) == "a");
    }
    SUBCASE("one in the pits doesn't fight") {
        c.inPits = true;
        CHECK(field.follow(focus, 10000.0) == "a");
    }
    SUBCASE("nor one who has finished") {
        c.info.race->finish = 100.0;
        CHECK(field.follow(focus, 10000.0) == "a");
    }
    SUBCASE("gone, another is followed at once") {
        c.info.race->race = "another";
        CHECK(field.follow(focus, 1.0) == "a");
    }
    SUBCASE("a slow one counts as if it did 36 km/h") {
        c.speedKmh = 0.0;
        c.info.race->distance = 889.0;
        CHECK(field.follow(focus, 10000.0) == "c");
        c.info.race->distance = 887.0;
        CHECK(field.follow(focus, 20000.0) == "a");
    }
}

TEST_CASE("watch focus: a driver who was picked is followed while they are there") {
    net::WatchFocus focus;
    Field field;
    field.add("a", 1000.0);
    field.add("b", 900.0);
    field.add("c", 500.0);
    CHECK(focus.pick("c"));
    CHECK_FALSE(focus.pick("c"));
    CHECK_FALSE(focus.isAuto());
    CHECK(field.follow(focus, 0.0) == "c");
    // Along the order, and round its ends
    focus.step(1);
    CHECK(field.follow(focus, 1.0) == "a");
    focus.step(-1);
    CHECK(field.follow(focus, 2.0) == "c");
    focus.step(-1);
    CHECK(field.follow(focus, 3.0) == "b");
    focus.step(1);
    focus.step(1);
    CHECK(field.follow(focus, 3.5) == "a");
    focus.step(1);
    CHECK(field.follow(focus, 3.6) == "b");
    field.cars[1].info.race->race = "another";
    CHECK(field.follow(focus, 4.0) == "a");
    // Back again
    field.cars[1].info.race->race = "race";
    CHECK(field.follow(focus, 5.0) == "b");
    CHECK(focus.pick(std::nullopt));
    CHECK(field.follow(focus, 6.0) == "a");
}

TEST_CASE("watch focus: outside a race whoever drives is seen") {
    net::WatchFocus focus;
    Field field;
    field.add("a", 100.0).info.race.reset();
    field.cars[0].along = 100.0;
    field.add("b", 300.0);
    CHECK(field.follow(focus, 0.0, "") == "b");
    CHECK(field.follow(focus, 0.0) == "b");
    focus.step(1);
    // The other one isn't in the race
    CHECK(field.follow(focus, 0.0) == "b");
    CHECK(field.follow(focus, 0.0, "") == "b");
    focus.step(1);
    CHECK(field.follow(focus, 0.0, "") == "a");
}
