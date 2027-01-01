#include "net/steward/driving_standards.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lcd::net {

namespace {

constexpr double kStretch = 25.0;
constexpr double kHard = 0.6;

int stretchOf(const CarMoment& it) {
    return static_cast<int>(std::floor(it.along / kStretch));
}

/// How often it has changed direction, each time by more than it sways
/// @param x and `z`: where the road goes
int movesAcross(std::span<const CarMoment> moments, double x, double z) {
    constexpr double kMove = 1.5;
    int moves = 0;
    double side = 0.0;
    double farthest = 0.0;
    for (const CarMoment& it : moments) {
        const double across = (it.x - moments[0].x) * z + (it.z - moments[0].z) * -x;
        if (side == 0.0) {
            if (std::abs(across) >= kMove) {
                side = js::sign(across);
                moves = 1;
                farthest = across;
            }
        } else if (side > 0.0 ? across > farthest : across < farthest) {
            farthest = across;
        } else if (std::abs(across - farthest) >= kMove) {
            side = -side;
            moves++;
            farthest = across;
        }
    }
    return moves;
}

} // namespace

void BrakeMap::note(std::size_t car, const CarMoment& moment) {
    if (moment.inPits || !moment.distance)
        return;
    const int at = stretchOf(moment);
    passed_[at].insert(car);
    if (moment.brake >= kHard)
        braked_[at].try_emplace(car, moment.at);
}

bool BrakeMap::isUnexpected(std::size_t car, const CarHistory& history, double at) const {
    constexpr double kLooksBack = 2000.0;
    constexpr std::size_t kOthers = 2;
    // Not all begin at the same place
    constexpr int kBefore = 6;
    constexpr int kAfter = 2;
    /// It did so itself on an earlier lap (ms)
    constexpr double kEarlier = 15'000.0;
    const auto lately = history.between(at - kLooksBack, at);
    const auto hard =
        std::ranges::find_if(lately, [](const CarMoment& it) { return it.brake >= kHard && !it.inPits; });
    if (hard == lately.end())
        return false;
    const int here = stretchOf(*hard);
    const auto passed = passed_.find(here);
    if (passed == passed_.end() || passed->second.size() - passed->second.count(car) < kOthers)
        return false;
    for (auto it = braked_.lower_bound(here - kBefore); it != braked_.end() && it->first <= here + kAfter;
         ++it)
        for (const auto& [who, when] : it->second)
            if (who != car || when < hard->at - kEarlier)
                return false;
    return true;
}

bool weaves(const CarHistory& front, const CarHistory& behind, double at) {
    constexpr double kWindow = 4000.0;
    constexpr double kEvery = 1000.0;
    constexpr std::size_t kFewest = 10;
    constexpr double kStraight = 0.06;
    constexpr double kClose = 25.0;
    constexpr double kBeside = 3.0;
    constexpr int kMoves = 3;
    const auto a = front.between(at - kWindow, at);
    const auto b = behind.between(at - kWindow, at);
    if (a.size() < kFewest || b.size() < kFewest)
        return false;
    double x = 0.0;
    double z = 0.0;
    for (const auto& car : {a, b}) {
        double turning = 0.0;
        for (const CarMoment& it : car) {
            turning += std::abs(it.turning);
            x += it.vx;
            z += it.vz;
        }
        if (turning / static_cast<double>(car.size()) > kStraight)
            return false;
    }
    const double length = js::hypot(x, z);
    if (length < 1e-3)
        return false;
    x /= length;
    z /= length;
    for (double back = 0.0; back <= kWindow; back += kEvery) {
        const auto p = front.at(at - back, 300.0);
        const auto q = behind.at(at - back, 300.0);
        if (!p || !q)
            return false;
        const double ahead = (p->x - q->x) * x + (p->z - q->z) * z;
        const double beside = std::abs((p->x - q->x) * z - (p->z - q->z) * x);
        if (ahead < 0.0 || ahead > kClose || beside > kBeside)
            return false;
    }
    return movesAcross(a, x, z) >= kMoves;
}

} // namespace lcd::net
