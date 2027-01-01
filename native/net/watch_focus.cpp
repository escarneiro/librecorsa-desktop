#include "net/watch_focus.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace lcd::net {

bool WatchFocus::pick(std::optional<std::string> peer) {
    if (picked_ == peer)
        return false;
    picked_ = std::move(peer);
    chosen_.reset();
    return true;
}

const std::optional<std::string>& WatchFocus::show(const std::string& peer) {
    followed_.emplace(peer);
    return followed_;
}

void WatchFocus::step(int places) {
    if (order_.empty())
        return;
    // Pressed twice within a picture, it goes on from the one just picked
    const std::optional<std::string>& from = picked_ ? picked_ : followed_;
    const auto at = from ? std::ranges::find(order_, *from) : order_.end();
    const int count = static_cast<int>(order_.size());
    const int next = at == order_.end() ? 0 : static_cast<int>(at - order_.begin()) + places;
    pick(order_[static_cast<std::size_t>(((next % count) + count) % count)]);
}

const std::optional<std::string>& WatchFocus::follow(std::span<const RemoteCar* const> cars,
                                                     std::string_view race, double now) {
    // It stays with a fight for so long (ms), and a fight is so close (s)
    constexpr double kHold = 10'000.0;
    constexpr double kFight = 1.2;
    const auto distanceOf = [](const RemoteCar& car) {
        return car.info.race ? car.info.race->distance : car.along;
    };
    std::vector<const RemoteCar*> field;
    for (const RemoteCar* const car : cars)
        if (race.empty() || (car->info.race && car->info.race->race == race))
            field.push_back(car);
    std::ranges::stable_sort(field, std::ranges::greater{},
                             [&](const RemoteCar* car) { return distanceOf(*car); });
    order_.clear();
    for (const RemoteCar* const car : field)
        order_.push_back(car->peer);
    followed_.reset();
    if (field.empty())
        return followed_;
    const auto isHere = [this](const std::optional<std::string>& peer) {
        return peer && std::ranges::find(order_, *peer) != order_.end();
    };
    if (isHere(picked_))
        return show(*picked_);
    if (isHere(chosen_) && now - chosenAt_ < kHold)
        return show(*chosen_);
    const RemoteCar* best = field.front();
    double closest = std::numeric_limits<double>::infinity();
    for (std::size_t i = 1; i < field.size(); i++) {
        const RemoteCar& ahead = *field[i - 1];
        const RemoteCar& behind = *field[i];
        const auto hasFinished = [](const RemoteCar& car) { return car.info.race && car.info.race->finish; };
        if (hasFinished(ahead) || hasFinished(behind) || behind.inPits)
            continue;
        const double gap = ((ahead.info.race ? ahead.info.race->distance : 0.0) -
                            (behind.info.race ? behind.info.race->distance : 0.0)) /
                           js::max(10.0, behind.speedKmh / 3.6);
        if (gap < closest) {
            closest = gap;
            best = &behind;
        }
    }
    if (closest > kFight)
        best = field.front();
    if (!chosen_ || *chosen_ != best->peer) {
        chosen_.emplace(best->peer);
        chosenAt_ = now;
    }
    return show(best->peer);
}

} // namespace lcd::net
