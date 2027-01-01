#include "sim/traffic.hpp"

#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"

#include <utility>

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
    : track_(track), ground_(ground), walls_(walls), edges_(std::move(edges)), field_(track),
      apart_(wish.apart) {
    if (wish.kinds.empty() || track.data().pointToPoint)
        return;
    const std::span<const DriverProfile> profiles =
        wish.drivers.empty() ? driverProfiles() : std::span<const DriverProfile>(wish.drivers);
    for (std::size_t i = 0; i < wish.cars; i++) {
        cars_.push_back(
            std::make_unique<DrivenCar>(wish.kinds[i % wish.kinds.size()], track, ground, walls, edges_));
        cars_.back()->usePhysics(otherPhysicsFor(wish.kinds[i % wish.kinds.size()], false));
        field_.add(*cars_.back(), profiles[i % profiles.size()], wish.skill);
    }
}

void Traffic::start(DrivenCar& player, std::uint32_t seed, DamageLevel damage) {
    race_.reset();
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
    field_.start(seed, false, damage, weather, &player);
    player_ = &player;
}

void Traffic::startRace(DrivenCar& player, std::uint32_t seed, const RaceSetup& setup,
                        const std::optional<Qualified>& qualified) {
    if (cars_.empty())
        return;
    if (!race_)
        race_.emplace(field_, track_);
    for (const auto& driver : field_.drivers())
        driver->setSkill(setup.skill);
    player_ = &player;
    race_->start(setup, seed, player.weather() ? &*player.weather() : nullptr, player_,
                 qualified);
}

void Traffic::startRoom(DrivenCar& player, const CarData& car, const RoomComputers::Start& start) {
    leaveRoom();
    const std::span<const DriverProfile> profiles = driverProfiles();
    for (std::size_t i = 0; i < start.places.size(); i++) {
        cars_.push_back(std::make_unique<DrivenCar>(car, track_, ground_, walls_, edges_));
        cars_.back()->usePhysics(otherPhysicsFor(car, false));
        cars_.back()->vehicle().realism = player.vehicle().realism;
        field_.add(*cars_.back(), profiles[i % profiles.size()], start.skill);
    }
    player_ = &player;
    room_.emplace(field_, track_);
    room_->start(start, player, player.weather() ? &*player.weather() : nullptr);
}

void Traffic::driveRoom(double seconds, const RoomComputers::Now& now, std::span<const OnlineCar> others,
                        double since, std::optional<double> wall) {
    field_.playerWall = wall;
    room_->drive(seconds, now, others, since, player_->weather() ? &*player_->weather() : nullptr);
}

void Traffic::leaveRoom() {
    race_.reset();
    room_.reset();
    field_.clear();
    field_.shared.reset();
    field_.stops.reset();
    cars_.clear();
    player_ = nullptr;
}

void Traffic::setRealism(const Realism& realism) {
    for (const auto& car : cars_)
        car->vehicle().realism = realism;
}

void Traffic::drive(double seconds, std::optional<double> wall) {
    field_.playerWall = wall;
    if (race_)
        race_->drive(seconds, player_->weather() ? &*player_->weather() : nullptr);
    else if (player_ != nullptr)
        field_.drive(seconds, player_->weather() ? &*player_->weather() : nullptr);
}

void Traffic::goBack(double seconds, std::span<const std::optional<DriverField::Before>> cars) {
    if (race_)
        race_->goBack(seconds, cars);
    else if (player_ != nullptr)
        field_.goBack(seconds, cars);
}

} // namespace lcd
