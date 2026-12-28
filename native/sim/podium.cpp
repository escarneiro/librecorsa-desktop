#include "sim/podium.hpp"

#include "core/matrix.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
constexpr double kDegrees = 180.0 / std::numbers::pi;
constexpr Vector3 kUp{0.0, 1.0, 0.0};

// Between the cars' middles, less on a narrow road, and the least that three of them need (m)
constexpr double kApart = 4.2;
constexpr double kLeastApart = 2.7;
constexpr double kEdge = 1.2;

// A place with more bank than this is left for one nearby that is flat enough, or, without any, for the
// flattest if it tilts less than this share as much (degrees, m)
constexpr double kMostBank = 3.0;
constexpr double kFlatEnough = 2.0;
constexpr double kFlatter = 0.5;
constexpr double kSearch = 800.0;
constexpr double kSearchStep = 10.0;
/// Measured at the cars and ahead of them, where the camera is (m)
constexpr std::array kAhead{0.0, 9.0, 18.0};
constexpr double kMostTurn = 6.0;

// About where a car's wheels are (m), and what no road tilts it by (degrees)
constexpr double kHalfTrack = 0.8;
constexpr double kHalfBase = 1.4;
constexpr double kMostTilt = 40.0;

constexpr double kFieldOfView = 38.0;
/// Of the road either side of the first car, that is always in the picture (m)
constexpr double kFramed = 7.0;
constexpr double kClear = 0.6;

std::optional<double> heightAt(Ground& ground, double x, double z, double from) {
    GroundHit hit;
    if (!ground.at({x, z}, from, hit) || !std::isfinite(hit.height))
        return std::nullopt;
    return hit.height;
}

/// The ground about a place: how high it is, and how it rises to the left and ahead (m a metre)
struct Slope {
    double height;
    double across;
    double along;
    /// The steeper of its front and its rear to the left: a bank may begin under it
    double steepest;

    double tilt() const { return js::atan(js::hypot(steepest, along)) * kDegrees; }
};

/// From the corners of a rectangle about it
std::optional<Slope> slopeAt(Ground& ground, const Vector3& middle, const Vector3& forward,
                             const Vector3& left, double halfAcross, double halfAlong) {
    // A bank rises with the width: looked for from higher, the farther out
    const double from = middle.y + (4.0 + halfAcross + halfAlong);
    const auto at = [&](double across, double along) {
        return heightAt(ground, middle.x + left.x * across + forward.x * along,
                        middle.z + left.z * across + forward.z * along, from);
    };
    const std::optional<double> fl = at(halfAcross, halfAlong);
    const std::optional<double> fr = at(-halfAcross, halfAlong);
    const std::optional<double> rl = at(halfAcross, -halfAlong);
    const std::optional<double> rr = at(-halfAcross, -halfAlong);
    if (!fl || !fr || !rl || !rr)
        return std::nullopt;
    const double front = (*fl - *fr) / (2.0 * halfAcross);
    const double rear = (*rl - *rr) / (2.0 * halfAcross);
    return Slope{(*fl + *fr + *rl + *rr) / 4.0, (front + rear) / 2.0,
                 (*fl + *fr - *rl - *rr) / (4.0 * halfAlong),
                 std::abs(front) > std::abs(rear) ? front : rear};
}

/// The road at a place of the lap, and level along it and to the cars' left
struct Road {
    TrackSample sample;
    Vector3 forward;
    Vector3 left;
    double yaw;

    double apart() const { return js::min(kApart, sample.width / 2.0 - kEdge); }
};

std::optional<Road> roadAt(const Track& track, double s) {
    const double lap = track.length();
    Road out{.sample = track.sampleAt(std::fmod(std::fmod(s, lap) + lap, lap)),
             .forward = {},
             .left = {},
             .yaw = 0.0};
    out.forward = {out.sample.tangent.x, 0.0, out.sample.tangent.z};
    if (!(lengthSquared(out.forward) > 1e-6))
        return std::nullopt;
    out.forward = normalized(out.forward);
    out.yaw = js::atan2(out.forward.x, out.forward.z);
    out.left = rotated({1.0, 0.0, 0.0}, aroundAxis(kUp, out.yaw));
    return out;
}

/// A car on the ground at a place: as high and as tilted as that is under its wheels
PodiumSet::Slot seated(Ground& ground, Vector3 at, const Road& road) {
    Quaternion turn = aroundAxis(kUp, road.yaw);
    const std::optional<Slope> slope = slopeAt(ground, at, road.forward, road.left, kHalfTrack, kHalfBase);
    if (slope && slope->tilt() <= kMostTilt) {
        at.y = slope->height;
        if (slope->across != 0.0 || slope->along != 0.0) {
            const Vector3 z = normalized(road.forward + kUp * slope->along);
            const Vector3 y = normalized(cross(z, road.left + kUp * slope->across));
            const Vector3 x = cross(y, z);
            turn =
                rotationOf({x.x, x.y, x.z, 0.0, y.x, y.y, y.z, 0.0, z.x, z.y, z.z, 0.0, 0.0, 0.0, 0.0, 1.0});
        }
    } else if (const std::optional<double> height = heightAt(ground, at.x, at.z, at.y + 4.0)) {
        at.y = *height;
    }
    return {at, turn};
}

double poleOf(const Track& track, double without) {
    const std::vector<GridSlot>& grid = track.data().grid;
    return grid.empty() || !std::isfinite(grid[0].s) ? without : grid[0].s;
}

} // namespace

std::vector<PodiumPlace> podiumPlaces(std::span<const RaceResult> results, bool closed) {
    const auto finished = [](const RaceResult& it) { return it.time && !it.out; };
    const std::span<const RaceResult> first = results.first(std::min<std::size_t>(results.size(), 3));
    std::vector<PodiumPlace> out;
    if (!closed && !std::ranges::all_of(first, finished))
        return out;
    for (std::size_t i = 0; i < first.size(); i++)
        if (finished(first[i]))
            out.push_back({static_cast<int>(i) + 1, first[i].car, first[i].player});
    return out;
}

void PodiumFlow::update(std::span<const RaceResult> results, bool closed, double seconds, bool board,
                        const std::function<bool(const std::vector<PodiumPlace>&)>& stand) {
    boardWanted_ = board;
    if (results.empty()) {
        *this = {};
        return;
    }
    // Out of the race: the page at once, not a wait for the others
    if (stage_ == Stage::None)
        stage_ = std::ranges::any_of(results, [](const RaceResult& it) { return it.player && it.out; })
                     ? Stage::Done
                     : Stage::Waits;
    switch (stage_) {
    case Stage::Waits:
        waited_ += seconds;
        if (const std::vector<PodiumPlace> places = podiumPlaces(results, closed); !places.empty()) {
            if (stand(places))
                stage_ = Stage::Shot;
            else
                toBoard();
        } else if (waited_ > kWaits) {
            stage_ = Stage::Done;
        }
        break;
    case Stage::Shot:
        shot_ = js::min(kShot, shot_ + seconds);
        if (shot_ >= kShot)
            toBoard();
        break;
    case Stage::Board:
        board_ = js::min(kBoard, board_ + seconds);
        if (!board || board_ >= kBoard)
            stage_ = Stage::Done;
        break;
    case Stage::None:
    case Stage::Done:
        break;
    }
}

bool PodiumFlow::skip() {
    if (stage_ == Stage::Shot)
        toBoard();
    else if (stage_ == Stage::Board)
        stage_ = Stage::Done;
    else
        return false;
    return true;
}

void PodiumFlow::toBoard() {
    stage_ = boardWanted_ ? Stage::Board : Stage::Done;
}

std::optional<PodiumStretch> podiumStretch(const Track& track, Ground& ground, double s) {
    PodiumStretch out;
    std::optional<Vector3> first;
    for (const double ahead : kAhead) {
        const std::optional<Road> road = roadAt(track, s + ahead);
        if (!road)
            return std::nullopt;
        const double apart = road->apart();
        if (!(apart >= kLeastApart))
            return std::nullopt;
        if (!first)
            first = road->forward;
        else if (dot(*first, road->forward) < js::cos(kMostTurn * kPerDegree))
            return std::nullopt;
        const std::optional<Slope> slope = slopeAt(ground, road->sample.position, road->forward, road->left,
                                                   apart + kHalfTrack, 2.0 * kHalfBase);
        if (!slope)
            return std::nullopt;
        if (ahead == 0.0)
            out.bank = js::atan(slope->across) * kDegrees;
        out.tilt = js::max(out.tilt, slope->tilt());
    }
    return out;
}

double podiumDistance(const Track& track, Ground& ground, double pole) {
    const std::optional<PodiumStretch> here = podiumStretch(track, ground, pole);
    if (!here || std::abs(here->bank) <= kMostBank)
        return pole;
    const double reach = js::min(kSearch, track.length() / 4.0);
    std::optional<double> best;
    double least = 0.0;
    for (double d = kSearchStep; d <= reach; d += kSearchStep)
        // Past the line first: the cars have just crossed it
        for (const double s : {pole + d, pole - d}) {
            const std::optional<PodiumStretch> stretch = podiumStretch(track, ground, s);
            if (!stretch)
                continue;
            if (stretch->tilt <= kFlatEnough)
                return s;
            if (!best || stretch->tilt < least) {
                best = s;
                least = stretch->tilt;
            }
        }
    return best && least < kFlatter * here->tilt ? *best : pole;
}

std::optional<PodiumSet> podiumSet(const Track& track, Ground& ground) {
    const std::optional<Road> road =
        roadAt(track, podiumDistance(track, ground, poleOf(track, track.length() - 30.0)));
    if (!road)
        return std::nullopt;
    const double apart = road->apart();
    if (!(apart >= kLeastApart))
        return std::nullopt;
    PodiumSet out;
    for (const auto& [slot, side] : {std::pair{0U, 0.0}, {1U, -1.0}, {2U, 1.0}}) {
        out.stands[slot] = seated(ground, road->sample.position + road->left * (side * apart), *road);
        const Vector3& at = out.stands[slot].position;
        if (!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
            return std::nullopt;
    }
    out.forward = rotated({0.0, 0.0, 1.0}, out.stands[0].turn);
    out.left = rotated({1.0, 0.0, 0.0}, out.stands[0].turn);
    return out;
}

ShowView podiumView(const PodiumSet& set, double share, double aspect) {
    const double e = share <= 0.0 ? 0.0 : share >= 1.0 ? 1.0 : share * share * (3.0 - 2.0 * share);
    // Farther off in a narrow picture, so that all three are in it
    const double half = js::atan(js::tan(kFieldOfView / 2.0 * kPerDegree) * js::max(0.2, aspect));
    const double fit = js::max(1.0, kFramed / js::tan(half) / 13.0);
    const Vector3& middle = set.stands[0].position;
    return {middle + set.forward * ((16.0 - 4.0 * e) * fit) + set.left * (-3.8 + 7.6 * e) +
                kUp * (1.3 + 0.9 * e),
            middle + kUp * 0.7, kFieldOfView};
}

void liftOverGround(Vector3& camera, Ground& ground) {
    const std::optional<double> height = heightAt(ground, camera.x, camera.z, camera.y + 30.0);
    if (height && camera.y < *height + kClear)
        camera.y = *height + kClear;
}

void Podium::setCircuit(const Track* track, Ground* ground) {
    track_ = track;
    ground_ = ground;
    flow_ = {};
    places_.clear();
    set_.reset();
    tour_.reset();
}

void Podium::update(const RaceState* race, double seconds, bool board) {
    const Stage before = stage();
    if (race == nullptr || track_ == nullptr || ground_ == nullptr)
        flow_ = {};
    else
        flow_.update(race->results, race->closed, seconds, board,
                     [&](const std::vector<PodiumPlace>& places) {
                         set_ = podiumSet(*track_, *ground_);
                         places_ = places;
                         return set_.has_value();
                     });
    settle(before);
}

bool Podium::skip() {
    const Stage before = stage();
    if (!flow_.skip())
        return false;
    settle(before);
    return true;
}

void Podium::settle(Stage before) {
    if (!shot()) {
        set_.reset();
        places_.clear();
    }
    if (stage() == Stage::Board && before != Stage::Board) {
        // From the start, where they stood
        if (!tour_)
            tour_.emplace(*track_);
        tour_->restart(poleOf(*track_, 0.0));
    }
}

const PodiumSet::Slot* Podium::slotOf(std::size_t car) const {
    for (std::size_t i = 0; set_ && i < places_.size(); i++)
        if (places_[i].car == car)
            return &set_->stands[i];
    return nullptr;
}

std::optional<ShowView> Podium::view(double aspect, double haze) {
    if (shot() && set_) {
        ShowView out = podiumView(*set_, flow_.shotTime() / PodiumFlow::kShot, aspect);
        liftOverGround(out.position, *ground_);
        return out;
    }
    // Its two first shots, and no more
    if (stage() == Stage::Board && tour_)
        return tour_->view(js::min(flow_.boardTime(), 2.0 * AerialTour::kShot - 0.01), aspect, haze);
    return std::nullopt;
}

} // namespace lcd
