#include "sim/visible_cars.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace lcd {

namespace {

// Farther than the radar of the cars around shows them (m)
constexpr double kNearPlayer = 35.0;
constexpr double kNearCamera = 25.0;
/// One that is drawn counts as this much nearer
constexpr double kStays = 0.8;
/// None changes again before this is over (s)
constexpr double kHolds = 0.6;

void setDrawn(SeenCar& car, bool drawn, double now) {
    if (car.drawn == drawn)
        return;
    car.drawn = drawn;
    car.changed = now;
}

} // namespace

bool alwaysDrawn(const SeenCar& car) {
    return car.followed || car.toPlayer <= kNearPlayer || car.toCamera <= kNearCamera;
}

int chooseDrawn(std::span<SeenCar> cars, int most, double now) {
    const auto count = static_cast<int>(cars.size());
    if (most <= 0 || count <= most) {
        for (SeenCar& car : cars)
            setDrawn(car, true, now);
        return count;
    }
    std::vector<SeenCar*> others;
    int drawn = 0;
    for (SeenCar& car : cars) {
        if (alwaysDrawn(car)) {
            setDrawn(car, true, now);
            drawn++;
        } else {
            others.push_back(&car);
        }
    }
    std::ranges::stable_sort(
        others, {}, [](const SeenCar* car) { return car->toCamera * (car->drawn ? kStays : 1.0); });
    const int places = std::max(0, most - drawn);
    for (int rank = 0; SeenCar* car : others) {
        const bool wanted = rank++ < places;
        if (wanted == car->drawn || !(now - car->changed < kHolds))
            setDrawn(*car, wanted, now);
        drawn += car->drawn ? 1 : 0;
    }
    return drawn;
}

int usualMostCars(bool high) {
    return high ? 0 : 12;
}

} // namespace lcd
