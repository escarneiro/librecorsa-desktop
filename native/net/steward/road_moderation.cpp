#include "net/steward/road_moderation.hpp"

#include <algorithm>

namespace lcd::net {

void RoadModeration::Count::update(bool on, std::vector<Action>& out) {
    /// To the pits, before it is enough
    constexpr int kTrips = 2;
    if (!on) {
        seconds = 0;
        warned = false;
        return;
    }
    seconds++;
    const CallKind next = trips < kTrips ? CallKind::ToPits : CallKind::Removed;
    if (seconds > allowed) {
        out.push_back({.kind = next, .reason = reason});
        if (next == CallKind::ToPits) {
            trips++;
            seconds = 0;
            warned = false;
        }
    } else if (!warned && seconds > allowed / 2) {
        warned = true;
        out.push_back(
            {.kind = CallKind::Warning, .reason = reason, .next = next, .in = allowed - seconds + 1});
    }
}

std::vector<RoadModeration::Action> RoadModeration::update(bool wrongWay, bool blocking) {
    std::vector<Action> out;
    if (removed_)
        return out;
    wrongWay_.update(wrongWay, out);
    blocking_.update(blocking, out);
    removed_ = std::ranges::find(out, CallKind::Removed, &Action::kind) != out.end();
    return out;
}

} // namespace lcd::net
