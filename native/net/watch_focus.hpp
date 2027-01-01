#pragma once

#include "net/remote_cars.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd::net {

/// Whom somebody sees who watches a room without a car of their own: the driver they picked, or by itself the
/// closest fight, else the leader (the web's `watchTargetOf`)
class WatchFocus {
public:
    /// A driver, or none for the camera's own choice
    /// @returns whether that changed anything
    bool pick(std::optional<std::string> peer);
    /// To the one so many places further down the order that `follow` last saw
    void step(int places);
    bool isAuto() const { return !picked_; }

    /// @param race only those who are in it; empty for all
    /// @param now (ms)
    /// @returns none while there is nobody
    const std::optional<std::string>& follow(std::span<const RemoteCar* const> cars, std::string_view race,
                                             double now);
    const std::optional<std::string>& followed() const { return followed_; }

private:
    const std::optional<std::string>& show(const std::string& peer);

    std::optional<std::string> picked_;
    std::optional<std::string> chosen_;
    double chosenAt_ = 0.0;
    std::optional<std::string> followed_;
    std::vector<std::string> order_;
};

} // namespace lcd::net
