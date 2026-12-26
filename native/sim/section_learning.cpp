#include "sim/section_learning.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <utility>

namespace lcd {

namespace {

constexpr double kMostReserve = 0.15;
constexpr double kLeastSpeed = -0.05;
constexpr double kMostSpeed = 0.015;

} // namespace

std::optional<std::size_t> SectionLearning::sectionAt(double s) const {
    for (std::size_t i = 0; i < sections_.size(); i++)
        if (sections_[i].has(s, length_))
            return i;
    return std::nullopt;
}

SpeedChange SectionLearning::at(double s) const {
    const auto i = sectionAt(s);
    return i ? SpeedChange{corners_[*i].brakeReserve, 1.0 + corners_[*i].speed} : SpeedChange{};
}

bool SectionLearning::watch(const Moment& now) {
    const auto here = sectionAt(now.s);
    const bool placed = std::exchange(placed_, false);
    bool judged = false;
    if (here != now_) {
        if (now_)
            judged = judge(corners_[*now_]);
        now_ = here;
        if (here) {
            Corner& next = corners_[*here];
            next = {.brakeReserve = next.brakeReserve, .speed = next.speed, .disturbed = placed};
        }
    }
    if (!here)
        return judged;
    Corner& corner = corners_[*here];
    corner.frames++;
    corner.offRoad = corner.offRoad || now.offRoad;
    corner.locked = corner.locked || now.locked;
    corner.away = js::max(corner.away, now.away);
    corner.slip = js::max(corner.slip, now.slip);
    corner.disturbed = corner.disturbed || now.touched || std::abs(now.aside) > 0.8;
    return judged;
}

void SectionLearning::interrupt() {
    if (now_)
        corners_[*now_].disturbed = true;
    placed_ = true;
}

bool SectionLearning::judge(Corner& corner) {
    if (corner.disturbed || corner.frames < 10)
        return false;
    const auto learn = [&corner](double reserve, double speed) {
        corner.brakeReserve = js::min(kMostReserve, js::max(0.0, corner.brakeReserve + reserve));
        corner.speed = js::min(kMostSpeed, js::max(kLeastSpeed, corner.speed + speed));
        return true;
    };
    if (corner.offRoad || corner.away > 2.5 || corner.locked)
        return learn(0.03, -0.012);
    if (corner.away < 1.0 && corner.slip < 1.0)
        return learn(-0.006, 0.003);
    return false;
}

} // namespace lcd
