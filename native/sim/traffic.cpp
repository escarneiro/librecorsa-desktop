#include "sim/traffic.hpp"

#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"

namespace lcd {

namespace {

/// The nearest one ahead of the player's (m), with room to get going
constexpr double kNearest = 60.0;
/// They begin at this share of what their car does there, or no slower than the other (m/s)
constexpr double kRolling = 0.7;
constexpr double kSlowest = 8.0;

} // namespace

Traffic::Traffic(const Wish& wish, const Track& track, Ground* ground, const Walls* walls,
                 std::shared_ptr<const AutopilotEdges> edges)
    : track_(track), field_(track), apart_(wish.apart) {
    if (wish.kinds.empty() || track.data().pointToPoint)
        return;
    const std::span<const DriverProfile> profiles = driverProfiles();
    for (std::size_t i = 0; i < wish.cars; i++) {
        cars_.push_back(
            std::make_unique<DrivenCar>(wish.kinds[i % wish.kinds.size()], track, ground, walls, edges));
        field_.add(*cars_.back(), profiles[i % profiles.size()], wish.skill);
    }
}

void Traffic::start(DrivenCar& player, std::uint32_t seed, DamageLevel damage) {
    if (cars_.empty())
        return;
    const double length = track_.length();
    const auto count = static_cast<double>(cars_.size());
    const double nearest = js::min(kNearest, apart_.value_or(kNearest));
    const double even = (length - 2.0 * kNearest) / count;
    const double apart = js::min(even, apart_.value_or(even));
    for (std::size_t i = 0; i < cars_.size(); i++) {
        DrivenCar& car = *cars_[i];
        const double s = wrap(player.place().s + nearest + static_cast<double>(i) * apart, length);
        const OwnLine& line = car.autopilot().line();
        const double usual = line.speedAt(s) * kRolling;
        // New tyres and fuel
        car.toGrid();
        car.toPlace(s, js::max(kSlowest, apart_ ? js::min(player.place().forwards, usual) : usual),
                    lineOffset(track_.sampleAt(s), drivenLine(car.vehicle().car())));
    }
    Weather* weather = player.weather() ? &*player.weather() : nullptr;
    field_.start(seed, false, damage, weather);
    started_ = true;
}

void Traffic::drive(double seconds, DrivenCar& player) {
    if (started_)
        field_.drive(seconds, player.weather() ? &*player.weather() : nullptr, &player);
}

} // namespace lcd
