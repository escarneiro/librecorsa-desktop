#include "sim/car_particles.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

// How quickly a mark darkens as the tyre starts to slide and fades out again, and its smoke (s)
constexpr double kMarkRises = 0.03;
constexpr double kMarkFalls = 0.08;
constexpr double kSmokeRises = 0.05;
constexpr double kSmokeFalls = 0.18;
/// From one wheel at full smoke (1/s)
constexpr double kPuffs = 40.0;
/// Over the ground, so that the two don't fight for which is nearer (m)
constexpr double kMarkLift = 0.035;
/// A car or a load under these leaves no marks (m/s, N)
constexpr double kMarkSpeed = 2.5;
constexpr double kMarkLoad = 250.0;
/// Squared: a mark is no shorter than this, and one longer would be a jump (m)
constexpr double kShortest = 0.12;
constexpr double kLongest = 16.0;
/// Half as wide as they are (m)
constexpr double kFrontMark = 0.14;
constexpr double kRearMark = 0.18;
constexpr std::array<float, 3> kRubber{0.06F, 0.06F, 0.07F};
constexpr std::array<float, 3> kGrassFurrow{0.28F, 0.2F, 0.12F};
constexpr std::array<float, 3> kGravelFurrow{0.2F, 0.18F, 0.15F};
/// Not as fast as a wheel goes from one frame to the next, but put somewhere else (m/s)
constexpr double kJump = 150.0;
/// 0xdfe2e5, linear
constexpr std::array<double, 3> kSmoke{0.7379104088, 0.7605245047, 0.7835377915};
/// Of a tyre, for how fast its tread goes (m)
constexpr double kTreadRadius = 0.33;
constexpr double kThrowLoad = 100.0;

/// From `level` towards `target`, quickly up and slowly down
double eased(double level, double target, double seconds, double rises, double falls) {
    return level + (target - level) * (1.0 - js::exp(-seconds / (target > level ? rises : falls)));
}

/// Even without a load
Under underfoot(Surface surface) {
    return underWheel(surface, std::numeric_limits<double>::infinity());
}

} // namespace

void CarParticles::set(const Amount& amount) {
    amount_ = amount;
    puffs_.setMost(amount.puffs);
    chunks_.setMost(amount.chunks);
}

void CarParticles::clear() {
    puffs_.clear();
    chunks_.clear();
    marks_.clear();
    nextMark_ = 0;
    trails_ = {};
    followed_ = false;
    puffs_.advance(0.0);
    chunks_.advance(0.0);
}

void CarParticles::advance(double seconds, const Car* car, double wet) {
    if (car != nullptr) {
        for (std::size_t i = 0; i < trails_.size(); i++)
            markGround(i, seconds, *car);
        if (seconds > 0.0) {
            for (std::size_t i = 0; i < trails_.size(); i++)
                smoke(i, seconds, *car, wet);
            followed_ = true;
        }
        for (std::size_t i = 0; i < trails_.size(); i++)
            throwUp(i, seconds, *car, wet);
    } else {
        for (Trail& trail : trails_) {
            trail.mark = trail.smoke = trail.owed = 0.0;
            trail.marked.reset();
        }
        followed_ = false;
    }
    puffs_.advance(seconds);
    chunks_.advance(seconds);
}

void CarParticles::markGround(std::size_t i, double seconds, const Car& car) {
    const Wheel& wheel = car.wheels[i];
    Trail& trail = trails_[i];
    const Under on = underfoot(surfaceOf(wheel));
    const bool loose = on == Under::Grass || on == Under::Gravel;
    const bool keptElsewhere = !amount_.marksRoad && underfoot(wheel.surface) == Under::Road;
    trail.mark = eased(trail.mark, loose || keptElsewhere ? 0.0 : markLevel(wheel.slide), seconds, kMarkRises,
                       kMarkFalls);
    if (keptElsewhere || !(car.speed > kMarkSpeed) || !(wheel.slide.load > kMarkLoad) ||
        !(loose || trail.mark > 0.04)) {
        trail.marked.reset();
        return;
    }
    const Vector3 here{wheel.at.x, wheel.ground + kMarkLift, wheel.at.z};
    if (!trail.marked) {
        trail.marked = here;
        return;
    }
    const Vector3 from = *trail.marked;
    const double way = lengthSquared(from - here);
    if (way >= kLongest)
        trail.marked = here;
    if (!(way > kShortest && way < kLongest))
        return;
    trail.marked = here;

    const Vector3 beside = car.left * (i < 2 ? kFrontMark : kRearMark);
    const auto single = [](const Vector3& v) {
        return std::array{static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
    };
    GroundMark mark;
    mark.corners = {single(from - beside), single(from + beside), single(here - beside),
                    single(here + beside)};
    mark.colour = !loose ? kRubber : on == Under::Gravel ? kGravelFurrow : kGrassFurrow;
    const double dark = loose ? js::min(0.85, (wheel.slide.slip - 0.62) * 1.1) : 0.12 + 0.73 * trail.mark;
    mark.alpha = static_cast<float>(clamp(dark, 0.12, 0.85));
    if (marks_.size() < kMostMarks)
        marks_.push_back(mark);
    else
        marks_[nextMark_++ % kMostMarks] = mark;
}

void CarParticles::smoke(std::size_t i, double seconds, const Car& car, double wet) {
    const Wheel& wheel = car.wheels[i];
    Trail& trail = trails_[i];
    const Vector3 went{(wheel.at.x - trail.at.x) / seconds, (wheel.at.y - trail.at.y) / seconds,
                       (wheel.at.z - trail.at.z) / seconds};
    trail.speed = !followed_ || lengthSquared(went) > kJump * kJump
                      ? car.ahead * car.speed
                      : lerp(trail.speed, went, 1.0 - js::exp(-seconds / 0.1));
    trail.at = wheel.at;

    const Under on = underfoot(surfaceOf(wheel));
    const bool paved = on == Under::Road || on == Under::Kerb || on == Under::Paved;
    // A wet road throws up spray, not smoke
    const double dry = 1.0 - smoothStep(wet, 0.05, 0.2);
    const double least = forced_.smoke && i >= 2 ? 1.0 : 0.0;
    trail.smoke = eased(trail.smoke, js::max(least, paved ? dry * smokeLevel(wheel.slide) : 0.0), seconds,
                        kSmokeRises, kSmokeFalls);
    const double level = trail.smoke;
    if (level < 0.02) {
        trail.owed = 0.0;
        return;
    }
    trail.owed = js::min(3.0, trail.owed + seconds * kPuffs * level);
    for (; trail.owed >= 1.0; trail.owed--) {
        // The wheel drags some air along, whichever way the car points
        Vector3 speed = trail.speed * 0.25;
        speed.x += (random_() - 0.5) * 1.2;
        speed.y += 0.5 + random_() * 0.9;
        speed.z += (random_() - 0.5) * 1.2;
        puffs_.add({.at = {wheel.at.x, wheel.ground + 0.15, wheel.at.z},
                    .speed = speed,
                    .starts = 0.35 + 0.25 * level,
                    .ends = 1.8 + 2.2 * level,
                    .life = 0.8 + 1.2 * level,
                    .colour = kSmoke,
                    .alpha = 0.1 + 0.3 * level},
                   random_);
    }
}

void CarParticles::throwUp(std::size_t i, double seconds, const Car& car, double wet) {
    /// Into the two pools, as many chunks and as large as the quality has them
    class Pools final : public WheelDebris::Sink {
    public:
        explicit Pools(CarParticles& to) : to_(to) {}
        void add(const Puff& puff) override { to_.puffs_.add(puff, to_.random_); }
        void add(const Chunk& chunk) override {
            Chunk first = chunk;
            first.size *= to_.amount_.chunkSize;
            const auto& random = to_.random_;
            to_.chunks_.add(first, random);
            for (int n = 1; n < to_.amount_.pieces; n++) {
                Chunk more = first;
                more.at.x += (random() - 0.5) * 0.2;
                more.at.z += (random() - 0.5) * 0.2;
                more.speed.x += (random() - 0.5) * 1.6;
                more.speed.y *= 0.7 + 0.6 * random();
                more.speed.z += (random() - 0.5) * 1.6;
                more.size *= 0.6 + 0.6 * random();
                to_.chunks_.add(more, random);
            }
        }

    private:
        CarParticles& to_;
    };

    const Wheel& wheel = car.wheels[i];
    Trail& trail = trails_[i];
    const double level = js::hypot(car.ahead.x, car.ahead.z);
    const double flat = level == 0.0 ? 1.0 : level;
    const bool slides = forced_.slide && i >= 2;
    const double rolling = js::hypot(trail.speed.x, trail.speed.z);
    Pools pools(*this);
    trail.debris.advance(
        {.x = wheel.at.x,
         .z = wheel.at.z,
         .ground = wheel.ground,
         .on = wheel.slide.load > kThrowLoad ? underfoot(surfaceOf(wheel)) : Under::Nothing,
         .speedX = trail.speed.x,
         .speedZ = trail.speed.z,
         .aheadX = car.ahead.x / flat,
         .aheadZ = car.ahead.z / flat,
         .slide = slides ? 1.0 : js::min(1.0, wheel.slide.speed / 8.0),
         .spin = slides ? 12.0 : js::max(0.0, std::abs(wheel.spin) * kTreadRadius - rolling)},
        seconds, wet, amount_.rates, random_, pools);
}

} // namespace lcd
