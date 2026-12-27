#include "sim/pit_run.hpp"

#include "core/jsmath.hpp"
#include "sim/pit_stop.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lcd {

namespace {

/// From where it left the road to the lane's middle (m)
constexpr double kBlendIn = 45.0;
/// Sideways into the box and out of it (m), and longer for a box far from the lane
constexpr double kIntoBox = 22.0;
constexpr double kOutOfBox = 20.0;
constexpr double kIntoBoxPerOffset = 2.4;
constexpr double kOutOfBoxPerOffset = 2.2;
// m/s²
constexpr double kBoxBraking = 4.5;
constexpr double kPullAway = 4.0;
constexpr double kExitPull = 7.0;
constexpr double kLeastEntryBraking = 2.0;
constexpr double kMostEntryBraking = 16.0;
/// Back to its physics so far past where the lane rejoins the road (m), at most so fast (m/s)
constexpr double kReleasePast = 25.0;
constexpr double kExitSpeed = 33.0;
/// The longest wait for others (s)
constexpr double kLongestHold = 8.0;
constexpr double kDamageStop = 0.35;

double smooth(double t) {
    const double u = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    return u * u * (3.0 - 2.0 * u);
}

double intoBoxOffset(const PitBox& box, double laneM) {
    const double run = js::max(kIntoBox, std::abs(box.offset) * kIntoBoxPerOffset);
    return laneM >= box.laneM - run ? box.offset * smooth((laneM - (box.laneM - run)) / run) : 0.0;
}

} // namespace

PitRun::PitRun(const PitLane& lane, const PitBox* box, double x, double z, double speed, const StopOrder& what,
               Dice& dice)
    : order(what), lane_(&lane), box_(box), dice_(&dice) {
    // Further on the lane may pass near the lap elsewhere
    const PitLane::Nearest near = lane.nearest(x, z, lane.leaveM + 60.0);
    startM_ = at_ = near.laneM;
    startOffset_ = near.offset;
    speed_ = js::max(0.0, speed);
    limit_ = lane.limitKmh / 3.6 * 0.97;
    const double room = js::max(8.0, lane.limitStartM - startM_ - 5.0);
    braking_ = js::min(kMostEntryBraking,
                       js::max(kLeastEntryBraking, (speed_ * speed_ - limit_ * limit_) / (2.0 * room)));
    releaseM_ = js::min(lane.length - 1.0, lane.rejoinM + kReleasePast);
}

double PitRun::offsetAt(double laneM) const {
    double out = startOffset_ * (1.0 - smooth((laneM - startM_) / kBlendIn));
    if (box_ == nullptr)
        return out;
    if (phase_ == Phase::Out) {
        const double run = js::max(kOutOfBox, std::abs(box_->offset) * kOutOfBoxPerOffset);
        if (laneM >= box_->laneM - 1.0)
            out += box_->offset * (1.0 - smooth((laneM - box_->laneM) / run));
    } else {
        out += intoBoxOffset(*box_, laneM);
    }
    return out;
}

PitRun::Place PitRun::placeAt(double laneM) const {
    const auto at = [this](double m) {
        const double aside = offsetAt(m);
        const PitLanePoint p = lane_->pointAt(m);
        return std::array{p.x - p.tz * aside, p.z + p.tx * aside, aside};
    };
    const auto [x, z, aside] = at(laneM);
    const double ahead = js::min(lane_->length, laneM + 1.5);
    const auto [ax, az, aheadAside] = at(ahead);
    const auto [bx, bz, backAside] = at(ahead - 1.5);
    return {.x = x, .z = z, .yaw = js::atan2(ax - bx, az - bz), .speed = speed_, .laneM = laneM, .offset = aside};
}

PitRun::Step PitRun::step(double seconds, bool clear) {
    if (phase_ == Phase::Service) {
        left_ = js::max(0.0, left_ - seconds);
        const bool served = left_ <= 0.0;
        if (served)
            phase_ = Phase::Out;
        return {.place = placeAt(at_), .served = served};
    }
    double v = speed_;
    if (phase_ == Phase::In) {
        v = at_ < lane_->limitStartM ? js::max(limit_, v - braking_ * seconds) : js::min(v, limit_);
        const double stop = box_ != nullptr ? box_->laneM : (lane_->limitStartM + lane_->limitEndM) / 2.0;
        const double left = stop - at_;
        v = js::min(v, std::sqrt(2.0 * kBoxBraking * js::max(0.0, left)));
        if (left <= 0.3 && v < 0.6) {
            at_ = stop;
            speed_ = 0.0;
            phase_ = Phase::Service;
            total_ = left_ = js::max(tyreChangeSeconds([this] { return (*dice_)(); }), order.repair);
            return {.place = placeAt(at_)};
        }
    } else {
        const double end = lane_->limitEndM;
        if (at_ < end - 5.0) {
            v = js::min(limit_, v + kPullAway * seconds);
        } else if (!clear && held_ < kLongestHold && at_ < end) {
            held_ += seconds;
            v = js::max(0.0, js::min(v, std::sqrt(2.0 * kBoxBraking * js::max(0.0, end - at_))));
        } else {
            v = js::min(kExitSpeed, v + kExitPull * seconds);
        }
    }
    speed_ = v;
    at_ = js::min(lane_->length, at_ + v * seconds);
    return {.place = placeAt(at_), .released = phase_ == Phase::Out && at_ >= releaseM_};
}

bool lanePassesLine(const PitLane& lane) {
    return lane.rejoinTrackS < lane.leaveTrackS;
}

std::vector<int> plannedStops(int laps, int stops, Dice& dice) {
    std::vector<int> out;
    if (stops <= 0 || laps < 3)
        return out;
    const double stint = static_cast<double>(laps) / (stops + 1);
    for (int i = 1; i <= stops; i++) {
        const double aside = js::round((dice() - 0.5) * 0.5 * stint);
        int lap = static_cast<int>(js::round(i * stint) + aside);
        lap = std::max(2, std::min(laps - 1, lap));
        while (std::ranges::find(out, lap) != out.end() && lap < laps - 1)
            lap++;
        out.push_back(lap);
    }
    std::ranges::sort(out);
    return out;
}

std::optional<StopReason> ownStop(double wear, std::optional<double> damage, int lapsLeft) {
    if (damage && *damage >= kDamageStop && lapsLeft >= 2)
        return StopReason::Damage;
    if (wear >= 1.0 && lapsLeft >= 3)
        return StopReason::Tyres;
    return std::nullopt;
}

std::size_t boxOf(const PitLane& lane, std::size_t slot, std::size_t cars) {
    const std::size_t n = lane.boxes.size();
    if (n == 0)
        return 0;
    const std::size_t count = std::max<std::size_t>(1, cars);
    const auto spot = [&](std::size_t car) {
        return count > 1 ? static_cast<std::size_t>(js::round(static_cast<double>(car * (n - 1)) /
                                                              static_cast<double>(count - 1)))
                         : n / 2;
    };
    const std::size_t mine = spot(count / 2);
    if (slot == 0)
        return mine;
    // Never the player's: with more cars than boxes the others share
    std::vector<std::size_t> rest;
    for (std::size_t car = 0; car < count; car++)
        if (car != count / 2 && spot(car) != mine)
            rest.push_back(spot(car));
    if (rest.empty())
        return n > 1 ? (mine + 1) % n : 0;
    return rest[(slot - 1) % rest.size()];
}

} // namespace lcd
