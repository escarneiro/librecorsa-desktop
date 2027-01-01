#include "sim/other_physics.hpp"

#include <atomic>

namespace lcd {

namespace {

std::atomic<OtherPhysicsMaker> inUse{nullptr};
std::atomic<bool> forced{false};

} // namespace

void useOtherPhysics(OtherPhysicsMaker maker) {
    if (!forced)
        inUse = maker;
}

void forceOtherPhysics(OtherPhysicsMaker maker) {
    inUse = maker;
    forced = true;
}

bool otherPhysicsInUse() {
    return inUse.load() != nullptr;
}

std::unique_ptr<OtherPhysics> otherPhysicsFor(const CarData& car, bool player) {
    const OtherPhysicsMaker maker = inUse.load();
    return maker != nullptr ? maker(car, player) : nullptr;
}

} // namespace lcd
