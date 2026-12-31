#include "net/remote_cars.hpp"
#include "net/state_relay.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

// The others' cars next to where the web version draws them (tools/remote-cars-reference.ts)

namespace {

namespace net = lcd::net;
using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;

const Json& reference() {
    static const Json all = [] {
        const char* other = std::getenv("LCD_REMOTE_CARS_REFERENCE");
        const std::string file =
            other != nullptr ? other : LCD_REPOSITORY "/native/tests/remote_cars_reference.json";
        std::ifstream in(file, std::ios::binary);
        REQUIRE_MESSAGE(in, file);
        return Json::parse(in);
    }();
    return all;
}

Bytes unhex(const std::string& text) {
    Bytes out;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        std::uint8_t byte = 0;
        std::from_chars(text.data() + i, text.data() + i + 2, byte, 16);
        out.push_back(byte);
    }
    return out;
}

class Hash {
public:
    void add(double x) {
        const std::uint64_t bits = std::isnan(x) ? 0x7ff8000000000000U : std::bit_cast<std::uint64_t>(x);
        for (const auto word : {static_cast<std::uint32_t>(bits >> 32U), static_cast<std::uint32_t>(bits)}) {
            value = (value ^ word) * 0x01000193U;
            value ^= value >> 15U;
        }
    }
    std::uint32_t value = 0x811c9dc5U;
};

void say(const net::RemoteCar& car, Hash& hash) {
    for (const double x :
         {car.position.x, car.position.y, car.position.z, car.turn.x, car.turn.y, car.turn.z, car.turn.w,
          car.velocity.x, car.velocity.y, car.velocity.z, car.yawRate, car.steering, car.throttle, car.brake})
        hash.add(x);
    for (const double x : car.wheelSpeeds)
        hash.add(x);
    hash.add(car.along);
    hash.add(car.speedKmh);
    for (const bool flag : {car.solid, car.silent, car.faltering, car.hazard, car.inPits, car.offTrack,
                            car.flashing, car.computer})
        hash.add(flag ? 1.0 : 0.0);
    hash.add(car.info.race ? car.info.race->distance : -1.0);
}

} // namespace

TEST_CASE("the others' cars are drawn where the web version draws them, whatever the network does") {
    std::size_t frames = 0;
    std::size_t silent = 0;
    std::size_t solid = 0;
    std::size_t hidden = 0;
    std::size_t faltering = 0;
    for (const Json& network : reference().at("networks")) {
        const std::string name = network.at("name");
        CAPTURE(name);
        std::vector<Bytes> packets;
        for (const Json& packet : network.at("packets"))
            packets.push_back(unhex(packet));
        net::RemoteCars cars;
        cars.timeBy("peer_0", false);
        net::CarInfoMemory memory;
        std::size_t wrong = 0;
        std::size_t ever = 0;
        for (const Json& event : network.at("log")) {
            const double at = event[0];
            const std::string kind = event[1];
            if (kind == "t") {
                cars.measured(event[2].get<std::string>(), event[3], at);
            } else if (kind == "f") {
                Hash hash;
                const auto& drawn = cars.frame(at);
                for (const net::RemoteCar* car : drawn) {
                    say(*car, hash);
                    hash.add(cars.quality(car->peer)->loss);
                    hash.add(cars.quality(car->peer)->jitter);
                    silent += car->silent ? 1 : 0;
                    solid += car->solid ? 1 : 0;
                    faltering += car->faltering ? 1 : 0;
                }
                ever = std::max(ever, drawn.size());
                hidden += drawn.size() < ever ? 1 : 0;
                frames++;
                if ((hash.value != event[2].get<std::uint32_t>() ||
                     drawn.size() != event[3].get<std::size_t>()) &&
                    ++wrong <= 3) {
                    FAIL_CHECK("at " << at << ": " << drawn.size() << " cars, there " << event[3].dump());
                }
            } else {
                const net::DecodedPacket got =
                    net::decodePacket(packets.at(event[2].get<std::size_t>()), memory);
                if (got.result != net::DecodedPacket::Result::Good)
                    continue;
                if (got.brought)
                    memory.keep(got.packet.peer, *got.brought);
                if (kind == "s")
                    cars.takeFromServer(got.packet, at);
                else
                    cars.take(got.packet, at);
            }
        }
        CHECK(wrong == 0);
    }
    MESSAGE(frames << " frames; cars silent in " << silent << ", faltering in " << faltering << ", solid in "
                   << solid << ", missing in " << hidden);
    CHECK(silent > 100);
    CHECK(solid > 1000);
    CHECK(hidden > 100);
    CHECK(faltering > 100);
}

TEST_CASE("cars are passed on as the web version does, the newest of each") {
    for (const Json& steps : reference().at("relays")) {
        net::StateRelay relay;
        for (const Json& step : steps) {
            CAPTURE(step.dump());
            for (const Json& put : step.at("puts")) {
                const net::DecodedPacket got = net::decodePacket(unhex(put[1]), {});
                REQUIRE(got.result == net::DecodedPacket::Result::Good);
                relay.put(put[0].get<std::string>(), got.packet, put[2]);
            }
            if (!step.at("drop").is_null())
                relay.drop(step.at("drop").get<std::string>());
            CHECK(relay.size() == step.at("size").get<std::size_t>());
            std::vector<std::pair<std::string, Bytes>> out;
            relay.flush(
                {"link_0", "link_1", "link_7"},
                [&](const std::string& to, const Bytes& bytes) { out.emplace_back(to, bytes); },
                [](const std::string& to, const std::string& from) {
                    return to != from && !(to == "link_7" && from == "server");
                });
            REQUIRE(out.size() == step.at("out").size());
            for (std::size_t i = 0; i < out.size(); i++) {
                CHECK(out[i].first == step.at("out")[i][0].get<std::string>());
                CHECK(out[i].second == unhex(step.at("out")[i][1]));
            }
            CHECK(relay.size() == 0);
        }
    }
}

TEST_CASE("states leave at an even pace at any frame rate, and never in a burst") {
    for (const double fps : {30.0, 60.0, 75.0, 144.0, 240.0}) {
        CAPTURE(fps);
        net::SendTimes times;
        int sent = 0;
        for (int i = 0; i < static_cast<int>(fps) * 10; i++)
            sent += times.due(1000.0 + i * 1000.0 / fps, 1000.0 / 60.0) ? 1 : 0;
        CHECK(sent == doctest::Approx(std::min(fps, 60.0) * 10.0).epsilon(0.01));
    }
    net::SendTimes times;
    CHECK(times.due(0.0, 50.0));
    CHECK_FALSE(times.due(37.0, 50.0));
    CHECK(times.due(38.0, 50.0));
    // Due at 100 again, not at 88
    CHECK_FALSE(times.due(87.0, 50.0));
    CHECK(times.due(88.0, 50.0));
    // After a pause one goes, and the next an interval later
    CHECK(times.due(1000.0, 50.0));
    CHECK_FALSE(times.due(1001.0, 50.0));
    CHECK(times.due(1050.0, 50.0));
    times.reset();
    CHECK(times.due(1051.0, 50.0));
}

TEST_CASE("who drives a car is told four times a second, and three times when it changes") {
    net::InfoTimes times;
    net::CarInfo info;
    std::vector<double> told;
    const auto run = [&](double from, double to) {
        told.clear();
        for (double t = from; t < to; t += 10.0)
            if (times.with(info, t))
                told.push_back(t - from);
    };
    run(0.0, 600.0);
    CHECK(told == std::vector<double>{0, 10, 20, 270, 520});
    info.race = net::RaceProgress();
    info.race->distance = 100.0;
    run(600.0, 700.0);
    CHECK(told == std::vector<double>{0, 10, 20});
    // How far it has come is said each time anyway
    info.race->distance = 200.0;
    run(700.0, 800.0);
    CHECK(told.empty());
    info.race->best = 80'000.0;
    run(800.0, 850.0);
    CHECK(told == std::vector<double>{0, 10, 20});
}

TEST_CASE("a car may be asked after and forgotten") {
    net::RemoteCars cars;
    net::CarPacket packet;
    packet.peer = "a";
    packet.at = 1.0;
    cars.take(packet, 100.0);
    CHECK(cars.frame(110.0).size() == 1);
    REQUIRE(cars.quality("a"));
    CHECK(cars.quality("a")->loss == 0.0);
    CHECK_FALSE(cars.quality("b"));
    CHECK(cars.car("a") != nullptr);
    CHECK(cars.car("b") == nullptr);
    CHECK_FALSE(cars.roundTrip("a", 200.0));
    cars.measured("a", 80.0, 200.0);
    cars.measured("a", 60.0, 300.0);
    CHECK(cars.roundTrip("a", 400.0) == 60.0);
    CHECK(cars.roundTrip("a", 60'250.0) == 60.0);
    CHECK_FALSE(cars.roundTrip("a", 60'300.0));
    CHECK_FALSE(cars.roundTrip("c", 400.0));
    // All by one way: the host's stands for everybody's
    cars.timeBy("a", true);
    CHECK(cars.roundTrip("c", 400.0) == 60.0);
    cars.forgetRoundTrips();
    CHECK_FALSE(cars.roundTrip("a", 400.0));
    cars.forget("a");
    CHECK(cars.frame(120.0).empty());
    cars.takeFromServer(packet, 130.0);
    cars.forget("a");
    CHECK(cars.frame(140.0).empty());
    cars.take(packet, 150.0);
    cars.clear();
    CHECK(cars.frame(160.0).empty());
}
