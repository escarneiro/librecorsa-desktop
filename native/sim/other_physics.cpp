#include "sim/other_physics.hpp"

#include <atomic>

namespace lcd {

namespace {

std::atomic<OtherPhysicsMaker> inUse{nullptr};

} // namespace

void useOtherPhysics(OtherPhysicsMaker maker) {
    inUse = maker;
}

bool otherPhysicsInUse() {
    return inUse.load() != nullptr;
}

std::unique_ptr<OtherPhysics> otherPhysicsFor(const CarData& car) {
    const OtherPhysicsMaker maker = inUse.load();
    return maker != nullptr ? maker(car) : nullptr;
}

} // namespace lcd
