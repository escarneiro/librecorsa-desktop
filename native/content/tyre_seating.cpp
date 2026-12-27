#include "content/tyre_seating.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

using Four = TyreShape::Four;

/// The road is looked for from this far over where a wheel should stand (m)
constexpr double kLookFrom = 0.6;
/// Looked for again where the first place found has moved the wheel along the road by more than this (m)
constexpr double kMoved = 0.003;

// Across and along the tread the road is sampled out to these shares of its half width and its radius, from
// this far over the plane under the hub (m), and counts no higher or lower than this
constexpr double kAcross = 0.9;
constexpr double kAlong = 0.45;
constexpr double kSampleFrom = 0.25;
constexpr double kHighest = 0.08;
constexpr double kLowest = -0.05;
/// So far off the plane there is a kerb's edge on the way (m): it is looked for by halves, and drawn this
/// wide
constexpr double kStep = 0.006;
constexpr int kHalvings = 3;
constexpr double kEdge = 0.002;

/// As tyre_shape.glsl's TYRE_MOST_PRESSED
constexpr double kMostPressed = 0.45;
/// The pull is shown this much stronger than it is, up to this far (m)
constexpr double kPullShown = 1.4;
constexpr double kMostPulled = 0.025;
/// It ends over this much of the tread beside the road (m)
constexpr double kPullEnds = 0.12;
/// The pressing follows within this time (s), a 30 Hz low-pass; but not over a longer gap between two
/// pictures
constexpr double kFollows = 1.0 / (2.0 * std::numbers::pi * 30.0);
constexpr double kLongestGap = 0.25;

// The dark patch: as long as what lies on the road and this much more at each end (m), wider than the tread,
// darkest with the tyre pressed in by this much (m)
constexpr double kPatchEnds = 0.18;
constexpr double kPatchWider = 1.3;
constexpr double kPatchLoaded = 0.004;

constexpr Vector3 kUp{0.0, 1.0, 0.0};

/// A direction, not a place
Vector3 along(const Vector3& v, const Matrix& m) {
    return {m[0] * v.x + m[4] * v.y + m[8] * v.z, m[1] * v.x + m[5] * v.y + m[9] * v.z,
            m[2] * v.x + m[6] * v.y + m[10] * v.z};
}

/// How a plane faces, taken back from where `m` leads to: by its transpose
Vector3 facingBack(const Vector3& v, const Matrix& m) {
    return {dot(column(m, 0), v), dot(column(m, 1), v), dot(column(m, 2), v)};
}

struct Profile {
    Four below;
    Four above;
    Four ends;
};

Profile level(double reach) {
    const Four half{reach / 3.0, 0.0, 2.0 * reach / 3.0, 0.0};
    return {half, half, {reach, 0.0, reach, 0.0}};
}

/// One wheel while it is seated. All is in the car's axes but what says otherwise.
class Seat {
public:
    Seat(const CarPose& car, Ground& ground) : car_(car), back_(inverted(car.orientation)), ground_(ground) {}

    double up() const { return js::max(0.5, rotated(kUp, car_.orientation).y); }
    Vector3 toWorld(const Vector3& at) const { return rotated(at, car_.orientation) + car_.position; }

    /// The road's height at (x, z), from a first guess of it
    /// @param facing set to the road's normal there, when it is found
    double roadHeight(double x, double z, double guess, std::optional<Vector3>& facing) {
        const auto look = [&](const Vector3& from, GroundHit& hit) {
            return ground_.at({from.x, from.z}, from.y + kLookFrom, hit);
        };
        const Vector3 first = toWorld({x, guess, z});
        GroundHit hit;
        if (!look(first, hit))
            return guess;
        double height = guess + (hit.height - first.y) / up();
        // On a leaning car, higher is also a little to the side
        const Vector3 second = toWorld({x, height, z});
        if (std::abs(second.x - first.x) > kMoved || std::abs(second.z - first.z) > kMoved)
            if (look(second, hit))
                height += (hit.height - second.y) / up();
        facing = rotated(hit.normal, back_);
        return height;
    }

    /// The road on both sides of a place on it
    /// @param way along the road
    /// @param plane, toWheel of the wheel's own space
    /// @param z whether it is along the wheel's z, else its x
    Profile profile(const Vector3& foot, const Vector3& way, double reach, const Four& plane,
                    const Matrix& toWheel, bool z) {
        struct Sample {
            /// Of the wheel's axis, without its sign
            double away;
            double height;
        };
        const auto onAxis = [&](const Vector3& at) { return z ? at.z : at.x; };
        const auto sample = [&](double s) -> std::optional<Sample> {
            const Vector3 from = toWorld(foot + way * s);
            GroundHit hit;
            if (!ground_.at({from.x, from.z}, from.y + kSampleFrom, hit))
                return std::nullopt;
            const Vector3 at =
                transformed(rotated(Vector3{from.x, hit.height, from.z} - car_.position, back_), toWheel);
            return Sample{std::abs(onAxis(at)),
                          std::clamp(plane[0] * at.x + plane[1] * at.y + plane[2] * at.z - plane[3], kLowest,
                                     kHighest)};
        };
        Profile out = level(reach);
        for (const double side : {-1.0, 1.0}) {
            // The wheel's own axis may point the other way
            const bool below = onAxis(transformed(foot + way * (side * reach), toWheel)) < 0.0;
            const std::optional<Sample> end = sample(side * reach);
            if (!end)
                continue;
            out.ends[below ? 0 : 2] = end->away;
            out.ends[below ? 1 : 3] = end->height;
            Four& places = below ? out.below : out.above;
            if (std::abs(end->height) <= kStep) {
                places = {end->away / 3.0, end->height / 3.0, 2.0 * end->away / 3.0, 2.0 * end->height / 3.0};
                continue;
            }
            double near = 0.0;
            double far = side * reach;
            Sample low{0.0, 0.0};
            Sample high = *end;
            for (int i = 0; i < kHalvings; i++) {
                const double middle = 0.5 * (near + far);
                const std::optional<Sample> found = sample(middle);
                if (!found)
                    break;
                // The edge is in the half that changes more
                if (std::abs(found->height - low.height) >= std::abs(high.height - found->height)) {
                    far = middle;
                    high = *found;
                } else {
                    near = middle;
                    low = *found;
                }
            }
            // The tread lies over the higher side of the edge
            const double edge = std::min(kEdge, std::max(0.0, high.away - low.away));
            if (high.height >= low.height)
                places = {low.away, low.height, low.away + edge, high.height};
            else
                places = {std::max(low.away, high.away - edge), low.height, std::max(low.away, high.away),
                          high.height};
        }
        return out;
    }

private:
    const CarPose& car_;
    Quaternion back_;
    Ground& ground_;
};

/// The slopes from one tyre's foot to another's
double slope(double high, double low, double run) {
    return std::abs(run) > 0.5 ? (high - low) / run : 0.0;
}

/// How the road faces under a wheel, from the four tyres alone
Vector3 facingOf(const std::array<TyreStand, kWheels>& stands, std::size_t wheel) {
    const bool front = wheel < 2;
    const bool left = wheel % 2 == 0;
    const TyreStand& l = stands[front ? kLeftFront : kLeftRear];
    const TyreStand& r = stands[front ? kRightFront : kRightRear];
    const TyreStand& f = stands[left ? kLeftFront : kRightFront];
    const TyreStand& b = stands[left ? kLeftRear : kRightRear];
    const double across = l.onRoad && r.onRoad ? slope(l.foot.y, r.foot.y, l.foot.x - r.foot.x) : 0.0;
    const double ahead = f.onRoad && b.onRoad ? slope(f.foot.y, b.foot.y, f.foot.z - b.foot.z) : 0.0;
    return normalized(Vector3{-across, 1.0, -ahead});
}

double shown(double pull) {
    return kMostPulled * js::tanh(pull * kPullShown / kMostPulled);
}

} // namespace

TyreSeating::Seated TyreSeating::seat(const CarPose& car, double middle, Ground& ground, double seconds) {
    Seated out{car, {}, {}};
    std::array<TyreStand, kWheels> stands;
    for (std::size_t i = 0; i < kWheels; i++) {
        if (!car.wheels[i].stand)
            return out;
        stands[i] = *car.wheels[i].stand;
    }
    Seat seat(car, ground);
    for (std::size_t i = 0; i < kWheels; i++) {
        if (!wheels_[i])
            continue;
        const Wheel& wheel = *wheels_[i];
        const TyreStand& stand = stands[i];
        const double x = wheel.centre.x;
        const double z = wheel.centre.z + middle;
        const double radius = wheel.tyre.radius;
        const Vector3& front = stands[i % 2 == 0 ? kLeftFront : kRightFront].foot;
        const Vector3& rear = stands[i % 2 == 0 ? kLeftRear : kRightRear].foot;
        const Vector3& left = stands[i < 2 ? kLeftFront : kLeftRear].foot;
        const Vector3& right = stands[i < 2 ? kRightFront : kRightRear].foot;

        // The physics' hub, moved along the road to where the model has its own, and higher by as much as its
        // tyre is larger
        const double ahead = slope(front.y, rear.y, front.z - rear.z);
        const double hub = stand.hub.y + ahead * (z - stand.hub.z) +
                           slope(left.y, right.y, left.x - right.x) * (x - stand.hub.x) +
                           (stand.radius > 0.1 ? radius - stand.radius : 0.0);

        const double guess =
            std::abs(front.z - rear.z) > 0.5 ? front.y + ahead * (z - front.z) : (i < 2 ? front.y : rear.y);
        std::optional<Vector3> found;
        const double road = seat.roadHeight(x, z, guess, found);
        const bool onRoad = found || stand.onRoad;
        const Vector3 facing = found.value_or(facingOf(stands, i));

        const double tall = wheel.tyre.crown - wheel.tyre.bead;
        const double pressed =
            onRoad ? std::clamp(radius - (hub - road) * js::max(0.5, facing.y), 0.0, kMostPressed * tall)
                   : 0.0;
        std::optional<double>& followed = pressed_[i];
        if (!followed || seconds > kLongestGap || !(seconds >= 0.0))
            followed = pressed;
        else
            *followed += (pressed - *followed) * (1.0 - js::exp(-seconds / kFollows));

        // Steered, but not turning
        const Matrix steered = placement({x, hub, z}, aroundAxis(kUp, car.wheels[i].steer));
        const Matrix toCar = multiply(steered, wheel.frame);
        const Matrix toWheel = inverted(toCar);
        const Vector3 foot{x, road, z};
        const Vector3 pointing = rotated({1.0, 0.0, 0.0}, aroundAxis(kUp, car.wheels[i].steer));
        const Vector3 sideways = normalized(pointing - facing * dot(pointing, facing));
        const Vector3 forwards = cross(sideways, facing);

        const Vector3 up = normalized(facingBack(facing, toCar));
        TyreShape& shape = out.shapes[i].emplace();
        shape.road = {up.x, up.y, up.z, dot(up, transformed(foot, toWheel))};
        const double wide = kAcross * wheel.tyre.halfWidth;
        const double longer = kAlong * radius;
        const Profile across =
            onRoad ? seat.profile(foot, sideways, wide, shape.road, toWheel, false) : level(wide);
        const Profile lengthways =
            onRoad ? seat.profile(foot, forwards, longer, shape.road, toWheel, true) : level(longer);
        shape.acrossBelow = across.below;
        shape.acrossAbove = across.above;
        shape.acrossEnds = across.ends;
        shape.alongBelow = lengthways.below;
        shape.alongAbove = lengthways.above;
        shape.alongEnds = lengthways.ends;

        // The tread goes with the road's force: against the slide, and ahead of a wheel that drives
        const double crown = wheel.tyre.crown;
        const Vector3 lean = along(sideways, toWheel) * shown(-stand.pulledSideways);
        const Vector3 rolling = along(forwards, toWheel);
        const double upright = js::hypot(up.y, up.z);
        const double size = upright > 0.0 ? upright : 1.0;
        const double wound =
            shown(stand.pulledAlong) * (rolling.y * (up.z / size) - rolling.z * (up.y / size)) / crown;
        shape.turn = {car.wheels[i].spin, *followed, wound, onRoad ? 1.0 : 0.0};
        shape.section = {wheel.tyre.bead, wheel.tyre.shoulder, crown,
                         js::acos(std::clamp((crown - *followed) / crown, -1.0, 1.0))};
        shape.lean = {lean.x, lean.y, lean.z, kPullEnds / crown};

        const double under = car.position.y + rotated({x, 0.0, z}, car.orientation).y;
        out.car.wheels[i].hubHeight = under + hub * seat.up();

        const double darkness = std::clamp(stand.pressed / kPatchLoaded, 0.0, 1.0);
        if (!onRoad || !(pressed > 0.0 || stand.onRoad) || !(darkness > 0.02))
            continue;
        const double lying = std::sqrt(js::max(0.0, 2.0 * radius * pressed - pressed * pressed));
        const Matrix inCar{sideways.x, sideways.y, sideways.z, 0.0, facing.x, facing.y, facing.z, 0.0,
                           forwards.x, forwards.y, forwards.z, 0.0, foot.x,   foot.y,   foot.z,   1.0};
        out.patches[i] =
            TyrePatch{multiply(placement(car.position, car.orientation), inCar),
                      2.0 * wheel.tyre.halfWidth * kPatchWider, 2.0 * (lying + kPatchEnds), darkness};
    }
    return out;
}

} // namespace lcd
