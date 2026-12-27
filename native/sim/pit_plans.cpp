#include "sim/pit_plans.hpp"

#include <algorithm>

namespace lcd {

std::optional<std::size_t> matchingPlan(const PitPlans& plans, const PitOrders& orders) {
    for (std::size_t i = 0; i < plans.size(); i++)
        if (plans[i].compound == orders.compound && plans[i].repair == orders.repair)
            return i;
    return std::nullopt;
}

bool pitStep(PitRow row, int way, PitOrders& orders, PitPlans& plans) {
    const std::optional<std::size_t> at = matchingPlan(plans, orders);
    const PitOrders before = orders;
    switch (row) {
    case PitRow::Plan: {
        const int most = static_cast<int>(plans.size()) - 1;
        const int next = at ? std::clamp(static_cast<int>(*at) + way, 0, most) : way > 0 ? 0 : most;
        const PitPlan& plan = plans[static_cast<std::size_t>(next)];
        orders.compound = plan.compound;
        orders.repair = plan.repair;
        return orders != before;
    }
    case PitRow::Box:
        orders.boxing = way > 0;
        return orders != before;
    case PitRow::Tyres:
        orders.compound = static_cast<CompoundSlot>(
            std::clamp(static_cast<int>(orders.compound) + way, 0, static_cast<int>(kCompoundSlots) - 1));
        break;
    case PitRow::Repair:
        orders.repair = way > 0;
        break;
    }
    if (orders == before)
        return false;
    if (at)
        plans[*at] = {orders.compound, orders.repair};
    return true;
}

} // namespace lcd
