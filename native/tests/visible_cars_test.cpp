// Which of the other cars are drawn, against the web's own code (tools/visible-cars-reference.ts)
#include "sim/visible_cars.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace lcd;
using Json = nlohmann::json;

namespace {

const Json& reference() {
    static const Json all =
        Json::parse(std::ifstream(LCD_REPOSITORY "/native/tests/visible_cars_reference.json"));
    return all;
}

std::string drawnOf(const std::vector<SeenCar>& cars) {
    std::string out;
    for (const SeenCar& car : cars)
        out += car.drawn ? '1' : '0';
    return out;
}

double distance(const Json& of) {
    return of.is_null() ? std::numeric_limits<double>::infinity() : of.get<double>();
}

} // namespace

TEST_CASE("visible cars: the same are drawn as in the web, frame after frame") {
    REQUIRE(reference()["fields"].size() == 8);
    int changes = 0;
    for (const Json& field : reference()["fields"]) {
        std::vector<SeenCar> cars(field["frames"][0]["seen"].size());
        CAPTURE(field["most"].get<int>());
        std::string before = drawnOf(cars);
        for (const Json& frame : field["frames"]) {
            for (std::size_t i = 0; i < cars.size(); i++) {
                const Json& seen = frame["seen"][i];
                cars[i].toCamera = seen[0].get<double>();
                cars[i].toPlayer = distance(seen[1]);
                cars[i].followed = seen[2].get<int>() == 1;
            }
            const double now = frame["now"].get<double>();
            CAPTURE(now);
            CHECK(chooseDrawn(cars, field["most"].get<int>(), now) == frame["drawn"].get<int>());
            const std::string which = drawnOf(cars);
            CHECK(which == frame["which"].get<std::string>());
            changes += which != before ? 1 : 0;
            before = which;
        }
    }
    CHECK(changes > 50);
}

TEST_CASE("visible cars: close to the player or the camera a car is always drawn") {
    REQUIRE(reference()["edges"].size() == 4);
    for (const Json& edge : reference()["edges"]) {
        std::vector<SeenCar> cars;
        for (const Json& seen : edge["seen"])
            cars.push_back({.toCamera = seen[0].get<double>(),
                            .toPlayer = distance(seen[1]),
                            .followed = false,
                            .drawn = !cars.empty()});
        CHECK(chooseDrawn(cars, edge["most"].get<int>(), 5.0) == edge["drawn"].get<int>());
        CHECK(drawnOf(cars) == edge["which"].get<std::string>());
    }
}

TEST_CASE("visible cars: how many, by the graphics") {
    const Json& usual = reference()["usual"];
    CHECK(usualMostCars(true) == usual["high"].get<int>());
    CHECK(usualMostCars(false) == usual["medium"].get<int>());
    CHECK(usualMostCars(false) == usual["low"].get<int>());
}
