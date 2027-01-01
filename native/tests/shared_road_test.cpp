#include "content/car_file.hpp"
#include "content/car_rig.hpp"
#include "content/car_wheels.hpp"
#include "content/model.hpp"
#include "content/track_file.hpp"
#include "net/car_sign.hpp"
#include "net/shared_road.hpp"
#include "sim/lap_ring.hpp"
#include "sim/online_cars.hpp"
#include "sim/track_ground.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>

/// What players in a room say of their cars, see of each other's and feel of them: each of them drives a car
/// of their own, on a computer of their own, and hears of the others late
namespace {

using lcd::net::CarPacket;
using lcd::net::RemoteCar;
using lcd::net::SharedRoad;

const std::filesystem::path kRepository = LCD_REPOSITORY;
constexpr double kPicture = 0.016;
/// So long a packet travels (s)
constexpr double kWay = 3.0 * kPicture;
constexpr std::string_view kCar = "vw-scirocco-gtx";

struct Place {
    lcd::Track track{lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json")};
    lcd::TrackGround ground{track};
    lcd::CarData car = lcd::ownCar(kCar);
    lcd::Model model = lcd::loadModel(
        kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    lcd::CarWheels wheels{model};
    lcd::CarRig rig{model};
};
Place& place() {
    static Place made;
    return made;
}

/// One player's computer
struct Player {
    Player(std::string name, double s, double speed, double lateral = 0.0) : peer(std::move(name)) {
        car.toGrid();
        car.toPlace(s, speed, lateral);
        car.autopilotDrives = false;
    }

    std::string peer;
    lcd::DrivenCar car{place().car, place().track};
    lcd::OnlineCars about{place().track.length()};
    SharedRoad road{place().track, place().car, "test_pad"};
    lcd::net::RemoteCars remote;
    lcd::PlayerInput input{};
    std::function<void(CarPacket&)> says;
    bool parked = false;
    bool built = true;
    std::uint32_t number = 0;
    lcd::DriveState::Touched touched{};
    std::uint64_t placements = 0;
    std::deque<std::pair<double, CarPacket>> mail;
    double fastestTouch = 0.0;

    double s() const { return car.place().s; }
    double speed() const { return car.place().forwards; }
};

/// All of them go on for a while
/// @param look after each picture
void go(std::vector<Player*> players, double& now, double seconds, const std::function<void()>& look = {}) {
    for (const double end = now + seconds; now < end;) {
        now += kPicture;
        for (Player* const p : players) {
            for (int step = 0; step < 8 && !p->parked; step++) {
                p->about.drive(p->car, now - kPicture + (step + 1) * lcd::kVehicleStep);
                for (const lcd::OnlineCars::Touch& touch : p->about.touches()) {
                    p->touched = {.times = p->touched.times + 1, .speed = touch.speed, .car = touch.car};
                    p->fastestTouch = std::max(p->fastestTouch, touch.speed);
                }
                p->car.drive(lcd::kVehicleStep, p->input);
            }
        }
        for (Player* const p : players) {
            lcd::DriveState state = stateOf(p->car);
            state.touched = p->touched;
            state.placements = p->placements;
            const SharedRoad::Own own{.car = state,
                                      .pose = state.pose,
                                      .now = now * 1000.0,
                                      .seconds = kPicture,
                                      .parked = p->parked,
                                      .heldOnGrid = false};
            CarPacket packet = p->road.tell(own);
            packet.peer = p->peer;
            packet.at = now * 1000.0;
            packet.delay = 0.0;
            packet.number = p->number++;
            packet.info.vehicle = std::string(kCar);
            if (p->says)
                p->says(packet);
            for (Player* const other : players)
                if (other != p)
                    other->mail.emplace_back(now + kWay, packet);
            // As a room does all the time
            for (const Player* const other : players)
                if (other != p)
                    p->remote.measured(other->peer, 2000.0 * kWay, now * 1000.0);
            while (!p->mail.empty() && p->mail.front().first <= now + 1e-6) {
                p->remote.take(p->mail.front().second, now * 1000.0);
                p->mail.pop_front();
            }
            p->road.see(
                p->remote.frame(now * 1000.0), own,
                [&](std::size_t) -> std::optional<SharedRoad::Built> {
                    if (!p->built)
                        return std::nullopt;
                    return SharedRoad::Built{
                        {.rig = place().rig, .wheels = place().wheels, .middle = 0.0, .lock = 0.5}};
                },
                place().ground);
            p->about.give(p->road.forDrive(), now);
        }
        if (look)
            look();
    }
}

double apart(const Player& a, const Player& b) {
    return length(a.car.place().position - b.car.place().position);
}

/// Long enough for the connections to be trusted and for cars that were just put down to be hit again
constexpr double kSettles = 5.0;

} // namespace

TEST_CASE("shared road: a car behind runs into another, and both computers part them alike") {
    Player front("front", 100.0, 20.0);
    Player back("back", 80.0, 20.0);
    double now = 10.0;
    front.input.throttle = back.input.throttle = 0.25;
    go({&front, &back}, now, kSettles);
    CHECK(front.touched.times == 0);
    // Four metres a second faster, from a car's length behind
    const double lead = front.speed();
    back.car.toPlace(front.s() - 9.0, lead + 4.0, front.car.place().lateral);
    double nearest = 1e9;
    go({&front, &back}, now, 3.0, [&] { nearest = std::min(nearest, apart(front, back)); });
    CHECK(front.touched.times > 0);
    CHECK(back.touched.times > 0);
    CHECK(back.fastestTouch == doctest::Approx(front.fastestTouch).epsilon(0.5));
    CHECK(back.fastestTouch < 6.0);
    // Cars are over four metres long: they didn't go through each other, nor was one thrown off
    CHECK(nearest > 3.6);
    CHECK(nearest < 5.5);
    CHECK(front.speed() > back.speed() - 1.0);
    CHECK(std::abs(front.car.place().lateral - back.car.place().lateral) < 2.0);
    CHECK(front.road.seats()[0].touches > 0);
}

TEST_CASE("shared road: side by side they lean on each other and stay there") {
    Player left("left", 200.0, 25.0, -1.0);
    Player right("right", 200.0, 25.0, 1.4);
    double now = 0.0;
    left.input.throttle = right.input.throttle = 0.3;
    go({&left, &right}, now, kSettles);
    left.car.toPlace(300.0, 25.0, -1.0);
    right.car.toPlace(300.0, 25.0, 1.4);
    go({&left, &right}, now, 0.5);
    left.input.steer = 0.03;
    right.input.steer = -0.03;
    double nearest = 1e9;
    go({&left, &right}, now, 2.0, [&] { nearest = std::min(nearest, apart(left, right)); });
    CHECK(left.touched.times > 0);
    CHECK(right.touched.times > 0);
    CHECK(nearest > 1.3);
    CHECK(std::abs(left.car.place().turning) < 0.6);
    CHECK(std::abs(right.car.place().turning) < 0.6);
}

TEST_CASE("shared road: who is let through") {
    Player own("own", 100.0, 20.0);
    Player other("other", 60.0, 20.0);
    double now = 0.0;
    own.input.throttle = other.input.throttle = 0.25;
    // On top of the other one, at once
    const auto meet = [&](double faster) {
        const std::uint64_t before = own.touched.times + other.touched.times;
        other.car.toPlace(own.s() - 9.0, own.speed() + faster, own.car.place().lateral);
        go({&own, &other}, now, 2.5);
        return own.touched.times + other.touched.times - before;
    };
    go({&own, &other}, now, 1.0);
    SUBCASE("nobody, normally") {
        go({&own, &other}, now, kSettles);
        CHECK(own.road.lets() == lcd::OwnSafety::Why::None);
        CHECK(meet(5.0) > 0);
        CHECK_FALSE(own.road.seats()[0].ghost);
    }
    SUBCASE("a car that was just put down") {
        CHECK(own.road.lets() == lcd::OwnSafety::Why::JustPut);
        CHECK(meet(5.0) == 0);
        CHECK(own.road.seats()[0].ghost);
    }
    SUBCASE("a car put down again, by its count") {
        go({&own, &other}, now, kSettles);
        own.placements++;
        CHECK(meet(5.0) == 0);
    }
    SUBCASE("everybody, in a room without touches") {
        for (Player* const p : {&own, &other})
            p->road.setRules({.collisions = lcd::net::Collisions::Off, .race = std::nullopt});
        go({&own, &other}, now, kSettles);
        CHECK(meet(5.0) == 0);
        CHECK(own.road.seats()[0].ghost);
    }
    SUBCASE("a car behind a menu") {
        go({&own, &other}, now, kSettles);
        own.parked = true;
        go({&own, &other}, now, 0.5);
        CHECK(own.road.lets() == lcd::OwnSafety::Why::Paused);
        CHECK(meet(15.0) == 0);
    }
    SUBCASE("a car whose model isn't there yet") {
        own.built = other.built = false;
        go({&own, &other}, now, kSettles);
        CHECK_FALSE(own.road.seats()[0].car);
        CHECK(own.road.forDrive().empty());
        CHECK(meet(5.0) == 0);
    }
    SUBCASE("cars of another race") {
        for (Player* const p : {&own, &other}) {
            p->road.setRules({.collisions = lcd::net::Collisions::On,
                              .race = SharedRoad::Rules::Race{.id = p->peer, .racing = true, .open = {}}});
            p->says = [p](CarPacket& packet) { packet.info.race.emplace().race = p->peer; };
        }
        go({&own, &other}, now, kSettles);
        CHECK(meet(5.0) == 0);
        CHECK(own.road.seats()[0].ghost);
    }
}

TEST_CASE("shared road: in a race") {
    Player own("own", 100.0, 30.0);
    Player other("other", 60.0, 30.0);
    double now = 0.0;
    own.input.throttle = other.input.throttle = 0.3;
    bool open = true;
    lcd::net::Collisions rule = lcd::net::Collisions::Protected;
    bool finished = false;
    const auto tell = [&] {
        for (Player* const p : {&own, &other}) {
            p->road.setRules(
                {.collisions = rule,
                 .race = SharedRoad::Rules::Race{
                     .id = "it", .racing = true, .finished = finished, .open = [&open](const RemoteCar&) {
                         return open;
                     }}});
            p->says = [](CarPacket& packet) { packet.info.race.emplace().race = "it"; };
        }
    };
    const auto meet = [&](double faster) {
        const std::uint64_t before = own.touched.times + other.touched.times;
        other.car.toPlace(own.s() - 14.0, own.speed() + faster, own.car.place().lateral);
        go({&own, &other}, now, 2.5);
        return own.touched.times + other.touched.times - before;
    };
    SUBCASE("a tap is one, and a ram goes through") {
        tell();
        go({&own, &other}, now, kSettles);
        // Their speed is what the web's rule asks of somebody who brakes
        other.input.brake = 0.12;
        CHECK(meet(6.0) > 0);
        go({&own, &other}, now, 1.0);
        bool faint = false;
        other.car.toPlace(own.s() - 14.0, own.speed() + 25.0, own.car.place().lateral);
        const std::uint64_t before = own.touched.times + other.touched.times;
        go({&own, &other}, now, 2.5, [&] { faint = faint || own.road.seats()[0].ghost; });
        CHECK(own.touched.times + other.touched.times == before);
        // And is seen to
        CHECK(faint);
    }
    SUBCASE("a car that stands is a danger, and says so") {
        tell();
        go({&own, &other}, now, kSettles);
        own.input = {};
        own.input.brake = 1.0;
        go({&own, &other}, now, 5.0);
        CHECK(own.car.place().forwards < 1.0);
        CHECK(other.remote.all()[0]->hazard);
        CHECK(meet(12.0) == 0);
    }
    SUBCASE("not before the truce is over") {
        open = false;
        tell();
        go({&own, &other}, now, kSettles);
        CHECK(meet(5.0) == 0);
        CHECK(own.road.seats()[0].ghost);
    }
    SUBCASE("nor after the flag") {
        finished = true;
        tell();
        go({&own, &other}, now, kSettles);
        CHECK(meet(5.0) == 0);
    }
    SUBCASE("cars inside each other as the truce ends part first") {
        rule = lcd::net::Collisions::GhostFirstLap;
        open = false;
        tell();
        go({&own, &other}, now, kSettles);
        other.car.toPlace(own.s() - 2.0, own.speed(), own.car.place().lateral);
        go({&own, &other}, now, 0.3);
        open = true;
        go({&own, &other}, now, 1.0);
        CHECK(own.touched.times + other.touched.times == 0);
        other.car.toPlace(own.s() - 20.0, own.speed(), own.car.place().lateral);
        go({&own, &other}, now, 0.5);
        CHECK(meet(5.0) > 0);
        // The next race begins anew: inside each other once more
        other.car.toPlace(own.s() - 2.0, own.speed(), own.car.place().lateral);
        open = false;
        for (Player* const p : {&own, &other}) {
            p->road.setRules(
                {.collisions = rule,
                 .race = SharedRoad::Rules::Race{
                     .id = "next", .racing = true, .finished = false, .open = [&open](const RemoteCar&) {
                         return open;
                     }}});
            p->says = [](CarPacket& packet) { packet.info.race.emplace().race = "next"; };
        }
        go({&own, &other}, now, 0.3);
        open = true;
        const std::uint64_t before = own.touched.times + other.touched.times;
        go({&own, &other}, now, 1.0);
        CHECK(own.touched.times + other.touched.times == before);
    }
}

TEST_CASE("shared road: the air behind another player's car") {
    Player front("front", 120.0, 40.0);
    Player back("back", 100.0, 40.0);
    double now = 0.0;
    front.input.throttle = back.input.throttle = 0.5;
    go({&front, &back}, now, 0.5);
    CHECK(back.car.vehicle().surroundings.wakeDrag < 0.95);
    CHECK(front.car.vehicle().surroundings.wakeDrag == 1.0);
    // Nobody says any more where the other is
    for (int i = 0; i < 400; i++)
        back.about.drive(back.car, now + i * lcd::kVehicleStep);
    CHECK(back.car.vehicle().surroundings.wakeDrag == 1.0);
    CHECK(back.about.seen(now + 0.1).size() == 1);
    CHECK(back.about.seen(now + 0.3).empty());
}

TEST_CASE("shared road: what a car says of itself") {
    Player own("own", 100.0, 30.0);
    lcd::DriveState state = stateOf(own.car);
    state.wheelSpeeds = {10.0, 20.0, 30.0, 40.0};
    state.pose.steering = 0.5;
    state.throttle = 0.7;
    state.brake = 0.2;
    state.place.turning = 0.3;
    SharedRoad::Own it{.car = state, .pose = state.pose, .now = 1000.0, .seconds = 0.0};
    const CarPacket said = own.road.tell(it);
    // Turns a minute, the right wheels first
    constexpr double kTurns = 30.0 / 3.14159265358979323846;
    CHECK(said.wheelSpeeds[0] == doctest::Approx(20.0 * kTurns));
    CHECK(said.wheelSpeeds[1] == doctest::Approx(10.0 * kTurns));
    CHECK(said.wheelSpeeds[2] == doctest::Approx(40.0 * kTurns));
    CHECK(said.wheelSpeeds[3] == doctest::Approx(30.0 * kTurns));
    CHECK(said.steering == doctest::Approx(0.18));
    CHECK(said.throttle == 0.7);
    CHECK(said.brake == 0.2);
    CHECK(said.spin == std::array{0.0, 0.3, 0.0});
    CHECK(said.speedKmh == doctest::Approx(108.0).epsilon(0.02));
    CHECK(said.along == state.place.s);
    CHECK(said.info.track == "test_pad");
    CHECK(said.hazard);
    CHECK_FALSE(said.inPits);
    it.parked = true;
    const CarPacket parked = own.road.tell(it);
    CHECK(parked.speedKmh == 0.0);
    CHECK(parked.velocity == std::array{0.0, 0.0, 0.0});
    CHECK(parked.position == said.position);
}

TEST_CASE("shared road: everybody keeps a place of their own") {
    Player own("own", 100.0, 30.0);
    Player a("a", 150.0, 30.0);
    Player b("b", 200.0, 30.0);
    double now = 0.0;
    go({&own, &a, &b}, now, 1.0);
    const auto& seats = own.road.seats();
    REQUIRE(seats.size() == 2);
    CHECK(seats[0].peer == "a");
    CHECK(seats[1].peer == "b");
    REQUIRE(seats[1].car);
    CHECK(length(seats[1].car->pose.position - b.car.place().position) < 0.3);
    CHECK(seats[1].car->place.forwards == doctest::Approx(b.speed()).epsilon(0.02));
    CHECK(seats[1].car->pose.wheels[0].stand->spinSpeed ==
          doctest::Approx(stateOf(b.car).wheelSpeeds[0]).epsilon(0.1));
    const std::uint64_t changes = own.road.changes();
    go({&own, &a, &b}, now, 1.0);
    CHECK(own.road.changes() == changes);

    // Somebody goes, and another comes with the same car
    own.remote.forget("a");
    std::erase_if(own.mail, [](const auto& late) { return late.second.peer == "a"; });
    go({&own, &b}, now, 1.0);
    CHECK(seats[0].peer.empty());
    CHECK_FALSE(seats[0].car);
    CHECK(own.road.changes() == changes + 1);
    Player c("c", 250.0, 30.0);
    go({&own, &b, &c}, now, 1.0);
    REQUIRE(seats.size() == 2);
    CHECK(seats[0].peer == "c");
    CHECK(own.road.changes() == changes + 2);

    // With another car they get another place
    c.says = [](CarPacket& packet) { packet.info.vehicle = "nissan-r33-jgtc"; };
    go({&own, &b, &c}, now, 1.0);
    REQUIRE(seats.size() == 3);
    CHECK(seats[2].peer == "c");
    CHECK(own.road.forDrive().back().body.mass == lcd::ownCar("nissan-r33-jgtc").chassis.mass);
    // On another circuit nobody is seen, but they keep it
    b.says = [](CarPacket& packet) { packet.info.track = "elsewhere"; };
    go({&own, &b, &c}, now, 1.0);
    CHECK_FALSE(seats[1].car);
    CHECK(seats[1].peer == "b");
}

TEST_CASE("shared road: a computer's car is only there in its race") {
    const Place& at = place();
    RemoteCar car;
    car.peer = "bot_1";
    car.computer = true;
    car.info.race.emplace().race = "it";
    car.position = at.track.sampleAt(50.0).position;
    Player own("own", 100.0, 30.0);
    const lcd::DriveState state = stateOf(own.car);
    const SharedRoad::Own it{.car = state, .pose = state.pose};
    const auto built = [&](std::size_t) {
        return std::optional(SharedRoad::Built{{.rig = place().rig, .wheels = place().wheels}});
    };
    own.road.see({&car}, it, built, place().ground);
    CHECK(own.road.seats().empty());
    own.road.setRules({.race = SharedRoad::Rules::Race{.id = "it", .open = {}}});
    own.road.see({&car}, it, built, place().ground);
    REQUIRE(own.road.seats().size() == 1);
    CHECK(own.road.seats()[0].computer);
}

TEST_CASE("shared road: what the host's computer drivers get to know of the cars") {
    const Place& at = place();
    std::vector<RemoteCar> cars(4);
    for (std::size_t i = 0; i < cars.size(); i++) {
        cars[i].peer = std::array{"one", "bot_1", "bot_2", "else"}[i];
        cars[i].along = 200.0 + 50.0 * static_cast<double>(i);
        cars[i].position = at.track.sampleAt(cars[i].along).position;
        cars[i].solid = true;
        cars[i].info.vehicle = std::string(kCar);
        cars[i].info.race.emplace().race = "it";
        cars[i].info.race->distance = 1000.0 + 50.0 * static_cast<double>(i);
    }
    // It has gone on since it told where it was, and has finished
    cars[0].along -= 4.0;
    cars[0].hazard = cars[0].faltering = true;
    cars[1].computer = cars[2].computer = true;
    cars[2].info.race->finish = 100.0;
    cars[3].info.race->race = "another";
    cars[3].silent = true;
    cars[3].info.vehicle = "a-car-from-later";

    Player own("own", 100.0, 30.0);
    const lcd::DriveState state = stateOf(own.car);
    std::array<lcd::net::RoomDriver, 2> drivers;
    std::array<lcd::DriveState, 2> driven{state, state};
    std::vector<lcd::net::ComputerCar> run;
    for (std::size_t i = 0; i < 2; i++) {
        drivers[i].id = i == 0 ? "bot_2" : "bot_1";
        driven[i].engineRpm = 4321.0 + static_cast<double>(i);
        lcd::CarPose pose = state.pose;
        pose.position = at.track.sampleAt(300.0 - 50.0 * static_cast<double>(i)).position;
        run.push_back({.driver = drivers[i], .place = 5 - i, .car = driven[i], .pose = pose, .race = {}});
    }
    own.road.setRules(
        {.race = SharedRoad::Rules::Race{
             .id = "it", .open = {}, .slot = [](const std::string& peer) { return peer.size(); }}});
    const std::vector<const RemoteCar*> seen{&cars[0], &cars[1], &cars[2], &cars[3]};
    own.road.see(
        seen, {.car = state, .pose = state.pose, .computers = run},
        [&](std::size_t) {
            return std::optional(SharedRoad::Built{{.rig = place().rig, .wheels = place().wheels}});
        },
        place().ground);
    const std::vector<lcd::OnlineCar> told = own.road.forDrive();
    REQUIRE(told.size() == 4);
    // Of another race, and a car that nobody knows here
    CHECK_FALSE(told[3].race);
    CHECK_FALSE(told[3].model);
    CHECK(told[3].safety.silent);
    CHECK_FALSE(told[0].computer);
    CHECK(told[1].computer == 4);
    CHECK(told[2].computer == 5);
    CHECK(told[0].safety.ready);
    CHECK(told[0].safety.hazard);
    CHECK(told[0].safety.faltering);
    CHECK_FALSE(told[0].safety.silent);
    CHECK_FALSE(told[0].safety.inPits);
    CHECK_FALSE(told[1].safety.hazard);
    for (const lcd::OnlineCar& car : std::span(told).first(3)) {
        REQUIRE(car.model);
        CHECK(car.model->garageKey == lcd::ownCar(kCar).garageKey);
        REQUIRE(car.race);
    }
    CHECK(told[0].race->distance == doctest::Approx(1004.0).epsilon(1e-4));
    CHECK(told[1].race->distance == doctest::Approx(1050.0).epsilon(1e-4));
    CHECK(told[0].race->slot == 3);
    CHECK(told[1].race->slot == 5);
    CHECK_FALSE(told[1].race->finished);
    CHECK(told[2].race->finished);
    // What is driven here is seen as it is, not as it was told
    REQUIRE(own.road.seats().size() == 4);
    REQUIRE(own.road.seats()[1].car);
    CHECK(own.road.seats()[1].car->engineRpm == 4322.0);
    CHECK(own.road.seats()[1].car->pose.position == run[1].pose.position);
    CHECK(own.road.seats()[2].car->engineRpm == 4321.0);
}

TEST_CASE("car sign: a mod's car in the place of a livery's name") {
    using lcd::net::CarSign;
    const std::string sign = lcd::net::signOf("mod:some.package/a-car");
    CHECK(sign.size() == 16);
    CHECK(lcd::net::signOf("") == "cbf29ce484222325");
    CHECK(lcd::net::signOf("a") == "af63dc4c8601ec8c");
    CHECK(sign != lcd::net::signOf("mod:some.package/b-car"));
    const std::string word = lcd::net::liveryWord({sign, 12});
    CHECK(word == "car-" + sign + "-12");
    CHECK(lcd::net::liveryWord({sign, 123456}).size() <= 32);
    CHECK(lcd::net::signIn(word) == CarSign{sign, 12});
    for (const std::string& bad :
         {std::string(), std::string("classic"), "car-" + sign, "car-" + sign + "-", "car-" + sign + "-x",
          "car-" + sign + "-1x", "car-" + sign + "--1", "car-" + sign + "-10000",
          "car-" + sign.substr(1) + "g-1", "cat-" + sign + "-1"})
        CHECK_FALSE(lcd::net::signIn(bad));
}

namespace {

lcd::OnlineCar onlineCar(const Player& like, double s, double lateral, double speed) {
    const lcd::ContactBody body = like.car.contactBody();
    lcd::OnlineCar out;
    out.seen.id = 3;
    out.seen.s = s;
    out.body = body;
    out.body.at.x += 30.0;
    out.body.velocity = {0.0, 0.0};
    out.wake = {s, lateral, speed};
    out.solid = true;
    return out;
}

} // namespace

TEST_CASE("online cars: they go on between two pictures, and are felt every eighth step") {
    const double lap = place().track.length();
    Player own("own", 100.0, 30.0);
    lcd::OnlineCars about(lap);
    // A lap's end between them, once it has gone on
    lcd::OnlineCar other = onlineCar(own, lap - 5.0, 0.0, 60.0);
    other.body.velocity = {10.0, -20.0};
    other.seen.position = {1.0, 2.0, 3.0};
    about.give({other}, 7.0);
    const auto seen = about.seen(7.2);
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].position.x == doctest::Approx(3.0));
    CHECK(seen[0].position.y == 2.0);
    CHECK(seen[0].position.z == doctest::Approx(-1.0));
    REQUIRE(seen[0].s);
    CHECK(*seen[0].s == doctest::Approx(7.0));
    other.seen.s.reset();
    about.give({other}, 7.0);
    CHECK_FALSE(about.seen(7.2)[0].s);

    // Thirty metres off along x and coming at 200 m/s: there after 0.15 s but for the cars' length
    for (const bool alongX : {true, false}) {
        CAPTURE(alongX);
        lcd::OnlineCar fast = onlineCar(own, 500.0, 0.0, 0.0);
        fast.body.at = own.car.contactBody().at;
        (alongX ? fast.body.at.x : fast.body.at.z) += 30.0;
        fast.body.velocity = {alongX ? -200.0 : 0.0, alongX ? 0.0 : -200.0};
        lcd::OnlineCars far(lap);
        far.give({fast}, 7.0);
        far.drive(own.car, 7.0);
        CHECK(far.touches().empty());
        lcd::OnlineCars near(lap);
        near.give({fast}, 7.0);
        near.drive(own.car, 7.145);
        REQUIRE(near.touches().size() == 1);
        CHECK(near.touches()[0].car == 3);
        CHECK(near.touches()[0].speed > 150.0);
        // Not again in the next seven steps
        for (int i = 0; i < 7; i++) {
            near.drive(own.car, 7.145);
            CHECK(near.touches().empty());
        }
    }

    // The air: twenty metres ahead at the picture, and going on
    Player behind("behind", 100.0, 50.0);
    const auto dragAfter = [&](std::vector<lcd::OnlineCar> cars, double after) {
        lcd::OnlineCars air(lap);
        air.give(std::move(cars), 7.0);
        air.drive(behind.car, 7.0 + after);
        return behind.car.vehicle().surroundings.wakeDrag;
    };
    const double s = behind.s();
    const double lateral = behind.car.place().lateral;
    const double near = dragAfter({onlineCar(behind, s + 15.0, lateral, 60.0)}, 0.0);
    CHECK(near < 0.95);
    CHECK(dragAfter({onlineCar(behind, s + 15.0, lateral, 60.0)}, 0.2) ==
          doctest::Approx(dragAfter({onlineCar(behind, s + 27.0, lateral, 60.0)}, 0.0)));
    CHECK(dragAfter({onlineCar(behind, s + 15.0, lateral, 60.0)}, 0.2) > near + 0.005);
    // One that is gone leaves nothing behind, and doesn't add to the next
    lcd::OnlineCars air(lap);
    air.give({onlineCar(behind, s + 15.0, lateral, 60.0)}, 7.0);
    air.drive(behind.car, 7.0);
    air.give({onlineCar(behind, s - 200.0, lateral, 60.0)}, 7.0);
    for (int i = 0; i < 8; i++)
        air.drive(behind.car, 7.0);
    CHECK(behind.car.vehicle().surroundings.wakeDrag == 1.0);
    // With nobody about the air is left to whoever else sets it
    lcd::Wake wake;
    wake.drag = 0.8;
    lcd::OnlineCars none(lap);
    behind.car.setWake(wake);
    none.drive(behind.car, 7.0);
    CHECK(behind.car.vehicle().surroundings.wakeDrag == 0.8);
}

TEST_CASE("shared road: what is made of another player's car") {
    const auto& track = place().track;
    Player own("own", 100.0, 30.0);
    lcd::DriveState state = stateOf(own.car);
    SharedRoad::Own it{.car = state, .pose = state.pose, .now = 1000.0, .seconds = 0.5};
    RemoteCar car;
    car.peer = "a";
    car.info.code = "AAA";
    car.info.vehicle = "nobody-knows";
    const auto at = track.sampleAt(50.0);
    const lcd::Vector3 on = track.sampleAt(51.0).position;
    const double metre = std::hypot(on.x - at.position.x, on.z - at.position.z);
    // A metre and a half to the right
    car.position = {at.position.x - 1.5 * (on.z - at.position.z) / metre, at.position.y + 0.3,
                    at.position.z + 1.5 * (on.x - at.position.x) / metre};
    car.along = 50.0;
    car.speedKmh = 72.0;
    car.velocity = {3.0, 0.0, 4.0};
    car.yawRate = 0.4;
    car.solid = true;
    car.wheelSpeeds = {100.0, 200.0, 300.0, 400.0};
    const auto built = [&](std::size_t) {
        return std::optional(SharedRoad::Built{{.rig = place().rig, .wheels = place().wheels}});
    };
    const auto see = [&] { own.road.see({&car}, it, built, place().ground); };
    see();
    const auto& seat = own.road.seats().at(0);
    const auto drive = own.road.forDrive();
    REQUIRE(drive.size() == 1);
    CHECK(drive[0].body.mass == 778.0);
    CHECK(drive[0].body.yawInertia == 1120.0);
    CHECK(drive[0].body.height == car.position.y);
    CHECK(drive[0].body.turning == -0.4);
    CHECK(drive[0].wake.speed == doctest::Approx(20.0));
    REQUIRE(seat.car);
    CHECK(seat.car->place.lateral == doctest::Approx(1.5).epsilon(0.02));
    CHECK(seat.car->place.turning == 0.4);
    // Its wheels have rolled as far as it has gone, whatever the player's own did
    const double turned = seat.car->pose.wheels[0].spin;
    CHECK(turned != 0.0);
    state.pose.wheels[0].spin = 1.0;
    see();
    CHECK(seat.car->pose.wheels[0].spin == doctest::Approx(2.0 * turned));

    // Fast and straight ahead its flaps are taken to be open
    CHECK(seat.car->pose.flaps[1] == 0.0);
    car.speedKmh = 260.0;
    see();
    CHECK(seat.car->pose.flaps[1] == 1.0);
    car.steering = 0.06;
    see();
    CHECK(seat.car->pose.flaps[1] == 0.0);
    car.steering = 0.0;
    car.speedKmh = 72.0;

    // The car says what model it is: with its own inertia
    car.info.vehicle = "nissan-r33-jgtc";
    see();
    CHECK(own.road.forDrive().at(0).body.yawInertia == lcd::ownCar("nissan-r33-jgtc").chassis.yawInertia);
    // Known by its own data, where it is that very car
    lcd::CarData light = place().car;
    light.chassis.mass = 555.0;
    car.info.livery = "car-0123456789abcdef-0";
    own.road.see(
        {&car}, it,
        [&](std::size_t) {
            return std::optional(SharedRoad::Built{{.rig = place().rig, .wheels = place().wheels}, &light});
        },
        place().ground);
    CHECK(own.road.forDrive().at(0).body.mass == 555.0);

    // Who it is, once more each time that changes; its race's progress doesn't count
    const std::size_t last = own.road.seats().size() - 1;
    see();
    std::uint64_t changes = own.road.changes();
    car.info.race.emplace().distance = 12.0;
    see();
    CHECK(own.road.changes() == changes);
    CHECK(own.road.seats()[last].info.race->distance == 12.0);
    for (const auto& change : {std::function<void()>([&] { car.info.code = "BBB"; }),
                               {[&] { car.info.colour = "#123456"; }},
                               {[&] { car.info.name = "Somebody"; }}}) {
        change();
        see();
        CHECK(own.road.changes() == ++changes);
    }
    CHECK(own.road.seats()[last].info.code == "BBB");

    // Touches count for whom they were with, once each
    state.touched = {.times = 2, .speed = 3.0, .car = static_cast<int>(last) + 1};
    see();
    see();
    CHECK(own.road.seats()[last].touches == 2);
    CHECK(own.road.seats()[last].car->touches == 2);
    state.touched.times = 3;
    see();
    CHECK(own.road.seats()[last].touches == 3);
}

TEST_CASE("shared road: a car in the pits, off the road and on the grid") {
    Player own("own", 100.0, 30.0);
    lcd::DriveState state = stateOf(own.car);
    SharedRoad::Own it{.car = state, .pose = state.pose, .now = 1000.0, .seconds = 0.016};
    state.place.offTrack = true;
    CHECK(own.road.tell(it).offTrack);
    CHECK_FALSE(own.road.tell(it).inPits);
    state.place.pit.emplace();
    CHECK(own.road.tell(it).inPits);
    CHECK(own.road.lets() == lcd::OwnSafety::Why::Pits);
    state.place.pit.reset();
    // Nobody is let through on a grid, though the cars were just put there
    it.heldOnGrid = true;
    (void)own.road.tell(it);
    CHECK(own.road.lets() == lcd::OwnSafety::Why::None);
    it.heldOnGrid = false;
    (void)own.road.tell(it);
    CHECK(own.road.lets() == lcd::OwnSafety::Why::None);
}

TEST_CASE("shared road: a car that waits for its driver is told of where it stands, and that it does") {
    Player own("own", 640.0, 30.0, 25.0);
    double now = 0.0;
    go({&own}, now, 0.5);
    lcd::DriveState state = stateOf(own.car);
    state.throttle = 0.7;
    state.place.pit.emplace();
    REQUIRE(state.place.offTrack);
    const CarPacket goes = own.road.tell({.car = state, .pose = state.pose});
    const CarPacket waits = own.road.tell({.car = state, .pose = state.pose, .parked = true});
    CHECK(goes.speedKmh > 10.0);
    CHECK(goes.throttle == 0.7);
    CHECK(waits.position == goes.position);
    CHECK(waits.turn == goes.turn);
    CHECK(waits.along == goes.along);
    CHECK(waits.along > 600.0);
    CHECK(waits.inPits);
    CHECK(waits.offTrack);
    CHECK(waits.speedKmh == 0.0);
    CHECK(waits.throttle == 0.0);
    CHECK(waits.velocity == std::array{0.0, 0.0, 0.0});
}
