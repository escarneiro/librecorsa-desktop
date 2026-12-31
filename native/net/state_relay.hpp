#pragma once

#include "net/car_packet.hpp"

#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace lcd::net {

/// When something goes out so many times a second, whatever the pictures' pace
class SendTimes {
public:
    /// @param interval ms. A frame up to a quarter of it early counts; one more than it late begins anew,
    /// without a burst
    bool due(double now, double interval);
    void reset() { next_ = kNever; }

private:
    static constexpr double kNever = -std::numeric_limits<double>::infinity();
    double next_ = kNever;
};

/// What seldom changes goes along four times a second, and three times as soon as it does, should one get
/// lost
class InfoTimes {
public:
    bool with(const CarInfo& info, double now);

private:
    CarInfo last_;
    bool sent_ = false;
    double at_ = -std::numeric_limits<double>::infinity();
    int repeats_ = 0;
};

/// Passes cars on: the newest of each, all of a tick in one message to each player
class StateRelay {
public:
    /// @param from whose link it came by, or any other word for where it is from
    void put(std::string_view from, const CarPacket& packet, bool withInfo);
    void drop(std::string_view peer);
    std::size_t size() const { return waiting_.size(); }

    /// @param send a message to one of `to`
    /// @param goes whether what is from there goes to this one
    void flush(const std::vector<std::string>& to,
               const std::function<void(const std::string& to, const std::vector<std::uint8_t>&)>& send,
               const std::function<bool(const std::string& to, const std::string& from)>& goes);

private:
    struct One {
        std::string from;
        CarPacket packet;
        bool info = false;
    };
    std::vector<One> waiting_;
};

} // namespace lcd::net
