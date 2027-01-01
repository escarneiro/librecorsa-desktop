#include "net/state_relay.hpp"

#include <algorithm>
#include <utility>

// Ported from the web version's src/lib/net/state-relay.ts, and src/lib/sim/multiplayer-sync.ts (update's
// schedule)

namespace lcd::net {

namespace {

constexpr double kInfoEvery = 250.0;
constexpr int kInfoRepeats = 3;

} // namespace

bool SendTimes::due(double now, double interval) {
    if (now < next_ - interval / 4.0)
        return false;
    next_ = now - next_ >= interval ? now + interval : next_ + interval;
    return true;
}

bool InfoTimes::with(const CarInfo& info, double now) {
    CarInfo said = info;
    // (That goes with every packet)
    if (said.race)
        said.race->distance = 0.0;
    if (!sent_ || said != last_) {
        last_ = std::move(said);
        sent_ = true;
        repeats_ = kInfoRepeats;
    }
    if (repeats_ == 0 && now - at_ < kInfoEvery)
        return false;
    repeats_ = std::max(0, repeats_ - 1);
    at_ = now;
    return true;
}

void StateRelay::put(std::string_view from, const CarPacket& packet, bool withInfo) {
    const auto found =
        std::ranges::find_if(waiting_, [&](const One& one) { return one.packet.peer == packet.peer; });
    if (found == waiting_.end()) {
        waiting_.push_back({std::string(from), packet, withInfo});
        return;
    }
    if (packet.number < found->packet.number && found->from == from)
        return;
    *found = {std::string(from), packet, withInfo || found->info};
}

void StateRelay::drop(std::string_view peer) {
    std::erase_if(waiting_, [&](const One& one) { return one.packet.peer == peer; });
}

void StateRelay::flush(const std::vector<std::string>& to,
                       const std::function<void(const std::string&, const std::vector<std::uint8_t>&)>& send,
                       const std::function<bool(const std::string&, const std::string&)>& goes) {
    std::vector<std::vector<std::uint8_t>> encoded;
    for (const One& one : waiting_)
        encoded.push_back(encodePacket(one.packet, one.info));
    for (const std::string& one : to) {
        std::vector<std::vector<std::uint8_t>> its;
        for (std::size_t i = 0; i < waiting_.size(); i++)
            if (goes(one, waiting_[i].from))
                its.push_back(encoded[i]);
        for (const std::vector<std::uint8_t>& bundle : encodeBundles(its))
            send(one, bundle);
    }
    waiting_.clear();
}

} // namespace lcd::net
