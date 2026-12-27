#include "sim/race_stops.hpp"

#include "core/jsmath.hpp"
#include "sim/race_order.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

void CompoundsUsed::add(CompoundSlot compound) {
    if (!has(compound))
        used_.push_back(compound);
}

bool CompoundsUsed::has(CompoundSlot compound) const {
    return std::ranges::find(used_, compound) != used_.end();
}

bool CompoundsUsed::satisfied() const {
    return used_.size() >= 2 ||
           std::ranges::any_of(used_, [](CompoundSlot tyres) { return kindOf(tyres) != TyreKind::Slick; });
}

int possibleStops(int wanted, int laps, int minutes) {
    return std::min(wanted, minutes > 0 ? minutes / 10 : std::max(0, laps - 2));
}

int lapsIn(int minutes, double lap) {
    if (!(lap > 0.0) || !std::isfinite(lap))
        return 1;
    return static_cast<int>(js::max(1.0, js::min(kMostTimedLaps, std::floor(minutes * 60.0 / lap) + 1.0)));
}

} // namespace lcd
