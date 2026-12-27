#include "content/car_fumes.hpp"

#include "content/extfx_values.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Colour = std::array<double, 3>;

constexpr Colour kBlue{0.62, 0.88, 1.0};
constexpr Colour kHot{1.0, 0.94, 0.78};
constexpr Colour kAmber{1.0, 0.34, 0.05};
constexpr Colour kSparkHot{1.7, 1.38, 0.65};
constexpr Colour kSparkCool{1.15, 0.32, 0.04};
/// Of a longer frame, no more goes by
constexpr double kLongestStep = 0.1;
/// Half as wide as the cones are at their widest, and how long, in a flame's size
constexpr double kFlameRadius = 0.42;
constexpr double kCoreRadius = 0.23;
constexpr double kCoreLength = 0.56;
/// A spark (m)
constexpr double kSparkWide = 0.016;
constexpr double kSparkLong = 0.15;
/// A disc hotter than this gives off sparks (°C)
constexpr double kSparksFrom = 420.0;
/// An engine smokes from a hit worse than this
constexpr double kSmokesFrom = 0.35;

double share(double v) {
    return v <= 0.0 ? 0.0 : v >= 1.0 ? 1.0 : v;
}

Colour towards(const Colour& from, const Colour& to, double t) {
    Colour out{};
    for (std::size_t i = 0; i < 3; i++)
        out[i] = from[i] + (to[i] - from[i]) * t;
    return out;
}
Colour times(const Colour& colour, double by) {
    return {colour[0] * by, colour[1] * by, colour[2] * by};
}
std::array<float, 3> single(const std::array<double, 3>& v) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])};
}
std::array<float, 3> single(const Vector3& v) {
    return single(std::array{v.x, v.y, v.z});
}
std::array<float, 4> single(const Quaternion& q) {
    return {static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z),
            static_cast<float>(q.w)};
}

/// The turn that takes one direction to another, both of length 1 (Three.js's `setFromUnitVectors`)
Quaternion turnTo(const Vector3& from, const Vector3& to) {
    const double r = dot(from, to) + 1.0;
    if (r < 1e-8)
        return normalized(std::abs(from.x) > std::abs(from.z) ? Quaternion{-from.y, from.x, 0.0, 0.0}
                                                              : Quaternion{0.0, -from.z, from.y, 0.0});
    const Vector3 axis = cross(from, to);
    return normalized(Quaternion{axis.x, axis.y, axis.z, r});
}

Vector3 vectorIn(const Json& entry, const char* key, const Vector3& usual) {
    const std::optional<std::array<double, 3>> v = threeIn(entry, key);
    return v ? Vector3{(*v)[0], (*v)[1], (*v)[2]} : usual;
}
Vector3 directionIn(const Json& entry, const Vector3& usual) {
    const Vector3 v = vectorIn(entry, "direction", usual);
    return normalized(lengthSquared(v) < 1e-8 ? usual : v);
}
/// No brighter than `most`, and never black
Colour colourIn(const Json& entry, const Colour& usual, double most) {
    std::optional<Colour> v = threeIn(entry, "color");
    if (!v)
        return usual;
    for (double& c : *v)
        c = js::max(0.0, c);
    const double peak = js::max((*v)[0], js::max((*v)[1], (*v)[2]));
    if (peak < 1e-4)
        return usual;
    return times(*v, peak > most ? most / peak : 1.0);
}

} // namespace

CarFumes::CarFumes(const Json& effects) {
    for (const Json& entry : entriesIn(effects, "exhaustFlames")) {
        Flame f;
        f.at = vectorIn(entry, "position", {0.0, 0.35, -2.0});
        f.turn = turnTo({0.0, 1.0, 0.0}, directionIn(entry, {0.0, 0.0, -1.0}));
        f.colour = colourIn(entry, {1.0, 0.48, 0.14}, 1.8);
        f.size = js::max(0.05, numberIn(entry, "sizeM").value_or(0.18));
        f.leastRpm = js::max(1200.0, numberIn(entry, "minRpm").value_or(4200.0));
        f.phase = static_cast<double>(flames_.size()) * 2.13;
        flames_.push_back(f);
    }
    for (const Json& entry : entriesIn(effects, "particles")) {
        const std::string kind = textIn(entry, "kind");
        Emitter e;
        Colour usual{0.68, 0.7, 0.74};
        if (kind == "brake_dust") {
            e.kind = Emitter::Kind::BrakeDust;
            usual = {0.22, 0.21, 0.2};
        } else if (kind == "brake_sparks") {
            e.kind = Emitter::Kind::BrakeSparks;
            usual = {1.0, 0.65, 0.18};
            ownSparks_ = true;
        } else if (kind == "engine_smoke") {
            e.kind = Emitter::Kind::EngineSmoke;
            usual = {0.76, 0.78, 0.82};
        } else if (kind != "exhaust_smoke") {
            continue;
        }
        e.at = vectorIn(entry, "position", {0.0, 0.35, -2.0});
        e.direction = directionIn(entry, {0.0, 0.15, -1.0});
        e.colour = colourIn(entry, usual, 1.5);
        e.intensity = js::max(0.05, numberIn(entry, "intensity").value_or(1.0));
        e.size = js::max(0.03, numberIn(entry, "sizeM").value_or(0.14));
        if (const std::optional<double> corner = numberIn(entry, "corner");
            corner && *corner >= 0.0 && *corner < static_cast<double>(kWheels))
            e.corner = static_cast<std::size_t>(*corner);
        emitters_.push_back(e);
    }
    puffs_.all.resize(kMostPuffs);
    sparks_.all.resize(kMostSparks);
}

double CarFumes::chance() {
    chance_ ^= chance_ << 13U;
    chance_ ^= chance_ >> 17U;
    chance_ ^= chance_ << 5U;
    return static_cast<double>(chance_) / 4294967296.0;
}

void CarFumes::Pool::add(const Flying& one) {
    all[next] = one;
    next = (next + 1) % all.size();
}

void CarFumes::clear() {
    for (Flame& f : flames_) {
        f.burns = f.lasts = f.strength = f.nextIn = 0.0;
        f.left = 0;
    }
    for (Emitter& e : emitters_)
        e.puffsOwed = e.sparksOwed = 0.0;
    for (Pool* pool : {&puffs_, &sparks_})
        for (Flying& one : pool->all)
            one.life = 0.0F;
    before_.reset();
    quiet_ = 0.0;
    seenFlames_.clear();
    seenCores_.clear();
    seenPuffs_.clear();
    seenSparks_.clear();
}

void CarFumes::advance(double seconds, const CarReadings& car) {
    if (!any() || !(seconds > 0.0))
        return;
    seconds_ += seconds;
    const double step = js::min(kLongestStep, seconds);
    if (!flames_.empty()) {
        const bool runs = car.rpm > 500.0 && !car.stalled;
        spit(step, car, runs);
        seenFlames_.clear();
        seenCores_.clear();
        if (runs)
            burn(step);
        else
            for (Flame& f : flames_) {
                f.lasts = 0.0;
                f.left = 0;
            }
    }
    for (Emitter& e : emitters_) {
        if (e.kind == Emitter::Kind::ExhaustSmoke)
            smoke(e, step, car);
        else if (e.kind == Emitter::Kind::EngineSmoke)
            engine(e, step, car);
        else
            brake(e, step, car);
    }
    showPuffs(step);
    showSparks(step);
    before_ = Before{share(car.throttle), js::max(0.0, car.rpm), car.gear};
}

void CarFumes::burst(double strength, double shortest, double longest, int more) {
    const double span = js::max(0.01, longest - shortest);
    for (Flame& f : flames_) {
        const double unlike = 0.85 + chance() * 0.3;
        f.burns = 0.0;
        f.lasts = clamp(shortest + chance() * span, 0.08, 0.24);
        f.strength = clamp(strength * unlike, 0.25, 1.4);
        if (more > 0) {
            f.left = more;
            f.nextIn = 0.08 + chance() * 0.07;
            f.nextStrength = f.strength * (0.6 + chance() * 0.25);
        }
    }
}

/// Whether something makes the exhausts spit now
void CarFumes::spit(double seconds, const CarReadings& car, bool runs) {
    double least = flames_.front().leastRpm;
    for (const Flame& f : flames_)
        least = std::min(least, f.leastRpm);
    if (quiet_ > 0.0)
        quiet_ = js::max(0.0, quiet_ - seconds);
    if (!runs || !before_)
        return;
    const double rpm = js::max(0.0, car.rpm);
    const double throttle = share(car.throttle);
    if (before_->throttle > 0.65 && throttle < 0.25 && rpm > least) {
        burst(0.85 + share((rpm - least) / 3500.0) * 0.45, 0.12, 0.23, rpm > least * 1.15 ? 2 : 1);
        quiet_ = 0.22;
    } else if (car.gear != before_->gear && car.gear > 0 && before_->gear > 0 && rpm > least * 0.85) {
        if (car.gear < before_->gear)
            burst(0.95, 0.09, 0.19, 1);
        else
            burst(1.1, 0.08, 0.16, 0);
        quiet_ = 0.16;
    } else if (quiet_ <= 0.0) {
        const bool limited = rpm > least * 1.3 && throttle > 0.85 && before_->rpm - rpm > 90.0;
        const bool overrun = throttle < 0.15 && rpm > least * 1.1 && car.speedKmh > 35.0;
        if (limited) {
            burst(1.05, 0.08, 0.14, 0);
            quiet_ = 0.09 + chance() * 0.06;
        } else if (overrun && chance() < seconds * 4.5) {
            const double strength = 0.65 + chance() * 0.35;
            burst(strength, 0.08, 0.17, 0);
            quiet_ = 0.18 + chance() * 0.28;
        } else if (forced_) {
            burst(1.0, 0.12, 0.23, 0);
            quiet_ = 0.12;
        }
    }
}

void CarFumes::burn(double seconds) {
    for (Flame& f : flames_) {
        if (f.lasts > 0.0) {
            f.burns += seconds;
            if (f.burns >= f.lasts)
                f.lasts = f.burns = 0.0;
        } else if (f.left > 0) {
            f.nextIn -= seconds;
            if (f.nextIn <= 0.0) {
                f.left--;
                f.burns = 0.0;
                f.lasts = 0.08 + chance() * 0.11;
                f.strength = f.nextStrength;
                f.nextIn = 0.08 + chance() * 0.09;
                f.nextStrength *= 0.78;
            }
        }
        if (f.lasts <= 0.0)
            continue;
        const double t = share(f.burns / f.lasts);
        // Quickly there, slowly gone
        const double there = t < 0.12 ? t / 0.12 : js::pow(1.0 - (t - 0.12) / 0.88, 1.35);
        const double flicker =
            0.74 + 0.26 * js::sin(seconds_ * 92.0 + f.phase) * js::cos(seconds_ * 57.0 + f.phase * 1.7);
        const double strength = there * flicker * f.strength;
        if (strength < 0.02)
            continue;
        const double tall = f.size * (0.55 + strength * 1.65);
        const double wide = f.size * (0.45 + strength * 0.95) * (1.0 - t * 0.3);
        const auto cone = [&](double radius, double length, double angle, const Colour& colour,
                              double alpha) {
            return SeenFume{single(f.at), single(Vector3{2.0 * radius, length, 2.0 * radius}),
                            single(f.turn * aroundAxis({0.0, 1.0, 0.0}, angle)), single(colour),
                            static_cast<float>(alpha)};
        };
        seenFlames_.push_back(cone(kFlameRadius * wide, tall, seconds_ * 14.0 + f.phase,
                                   times(towards(f.colour, kAmber, share(t * 1.15)), 0.75 + strength * 0.95),
                                   share(strength * 0.95)));
        // Hotter inside, and sooner gone
        const double core = js::max(0.0, 1.0 - t * 1.65) * strength;
        if (core > 0.04)
            seenCores_.push_back(
                cone(kCoreRadius * (wide * 0.62), kCoreLength * (tall * (0.55 + 0.35 * (1.0 - t))),
                     -seconds_ * 19.0 + f.phase,
                     times(towards(kBlue, kHot, share(t * 2.2)), 0.9 + core * 0.9), share(core * 1.15)));
    }
}

/// Damp at a crawl, and a haze under full throttle
void CarFumes::smoke(Emitter& from, double seconds, const CarReadings& car) {
    if (!(car.rpm > 350.0) || car.stalled) {
        from.puffsOwed = 0.0;
        return;
    }
    const double speed = js::max(0.0, car.speedKmh);
    const double throttle = share(car.throttle);
    const double idle = speed < 35.0 ? (1.0 - speed / 35.0) * 5.5 : 0.0;
    const double pulling = throttle > 0.7 && car.rpm > 3500.0 ? ((throttle - 0.7) / 0.3) * 11.0 : 0.0;
    from.puffsOwed = js::min(4.0, from.puffsOwed + seconds * ((idle + pulling) * from.intensity));
    const double jet = 1.6 + throttle * 3.8;
    const double wind = -js::min((speed / 3.6) * 0.42, 20.0);
    const double shade = pulling > idle ? 0.65 : 1.0;
    while (from.puffsOwed >= 1.0) {
        from.puffsOwed -= 1.0;
        // One by one, in the web's order
        Flying p;
        Vector3 at = from.at;
        at.x += (chance() - 0.5) * 0.04;
        at.y += (chance() - 0.5) * 0.04;
        at.z += (chance() - 0.5) * 0.04;
        Vector3 speeds;
        speeds.x = from.direction.x * jet + (chance() - 0.5) * 0.35;
        speeds.y = from.direction.y * jet + 0.35 + chance() * 0.45;
        speeds.z = from.direction.z * jet + wind + (chance() - 0.5) * 0.35;
        p.at = single(at);
        p.speed = single(speeds);
        p.life = static_cast<float>(0.38 + chance() * 0.32);
        p.size = static_cast<float>(from.size * (0.75 + chance() * 0.35));
        p.grows = 1.65F;
        p.rises = 0.45F;
        p.drag = 2.2F;
        p.colour = single(times(from.colour, shade));
        puffs_.add(p);
    }
}

/// Pale and thick, from under the bonnet, whether the engine runs or not
void CarFumes::engine(Emitter& from, double seconds, const CarReadings& car) {
    const double broken = js::max(car.brokenFront, car.broken * 0.8);
    if (broken <= kSmokesFrom) {
        from.puffsOwed = 0.0;
        return;
    }
    const double rate = share((broken - kSmokesFrom) / 0.65) * 14.0 * from.intensity;
    from.puffsOwed = js::min(4.0, from.puffsOwed + seconds * rate);
    const double wind = -js::min((js::max(0.0, car.speedKmh) / 3.6) * 0.48, 22.0);
    while (from.puffsOwed >= 1.0) {
        from.puffsOwed -= 1.0;
        Flying p;
        Vector3 at = from.at;
        at.x += (chance() - 0.5) * 0.14;
        at.y += (chance() - 0.5) * 0.05;
        at.z += (chance() - 0.5) * 0.14;
        Vector3 speeds;
        speeds.x = from.direction.x * 0.6 + (chance() - 0.5) * 0.65;
        speeds.y = from.direction.y * 1.1 + 0.8 + chance() * 0.6;
        speeds.z = from.direction.z * 0.6 + wind;
        p.at = single(at);
        p.speed = single(speeds);
        p.life = static_cast<float>(0.45 + chance() * 0.35);
        p.size = static_cast<float>(from.size * (1.1 + chance() * 0.5));
        p.grows = 2.1F;
        p.rises = 0.9F;
        p.drag = 1.8F;
        p.colour = single(from.colour);
        puffs_.add(p);
    }
}

void CarFumes::brake(Emitter& from, double seconds, const CarReadings& car) {
    const double speed = js::max(0.0, car.speedKmh);
    const double brake = share(car.brake);
    if (!(brake > 0.45 && speed > 40.0)) {
        from.puffsOwed = from.sparksOwed = 0.0;
        return;
    }
    const bool dusty = from.kind == Emitter::Kind::BrakeDust;
    const double heat = from.corner ? car.brakeTemps[*from.corner]
                                    : *std::max_element(car.brakeTemps.begin(), car.brakeTemps.end());
    const double hard = ((brake - 0.45) / 0.55) * share(speed / 160.0) * from.intensity;
    const double wind = -js::min((speed / 3.6) * 0.55, 26.0);
    const double out = from.at.x >= 0.0 ? 1.0 : -1.0;
    if (dusty) {
        from.puffsOwed = js::min(3.0, from.puffsOwed + seconds * (4.0 + hard * 12.0));
        while (from.puffsOwed >= 1.0) {
            from.puffsOwed -= 1.0;
            Flying p;
            Vector3 at = from.at;
            at.x += (chance() - 0.5) * 0.06;
            at.y += (chance() - 0.5) * 0.06;
            at.z += (chance() - 0.5) * 0.06;
            Vector3 speeds;
            speeds.x = from.direction.x * 1.1 + out * 0.55 + (chance() - 0.5) * 0.7;
            speeds.y = from.direction.y * 0.8 + 0.25 + chance() * 0.55;
            speeds.z = from.direction.z * 1.1 + wind * 0.85;
            p.at = single(at);
            p.speed = single(speeds);
            p.life = static_cast<float>(0.24 + chance() * 0.22);
            p.size = static_cast<float>(from.size * (0.7 + chance() * 0.4));
            p.grows = 1.4F;
            p.rises = -0.3F;
            p.drag = 2.8F;
            p.colour = single(from.colour);
            puffs_.add(p);
        }
    }
    if (!(heat > kSparksFrom) || (dusty && ownSparks_))
        return;
    from.sparksOwed =
        js::min(4.0, from.sparksOwed + seconds * (6.0 + hard * share((heat - kSparksFrom) / 380.0) * 26.0));
    while (from.sparksOwed >= 1.0) {
        from.sparksOwed -= 1.0;
        Flying p;
        Vector3 at = from.at;
        at.x += (chance() - 0.5) * 0.05;
        at.y += (chance() - 0.5) * 0.05;
        at.z += (chance() - 0.5) * 0.05;
        Vector3 speeds;
        const double sideways = from.direction.x * 2.2 + out * (0.6 + chance() * 1.4);
        speeds.x = sideways + (chance() - 0.5) * 1.1;
        speeds.y = from.direction.y * 1.8 + 0.8 + chance() * 2.1;
        speeds.z = from.direction.z * 2.4 + wind + (chance() - 0.5) * 2.2;
        p.at = single(at);
        p.speed = single(speeds);
        p.life = static_cast<float>(0.14 + chance() * 0.18);
        p.size = static_cast<float>(0.7 + chance() * 0.65);
        p.rises = -6.8F;
        p.drag = 1.2F;
        sparks_.add(p);
    }
}

/// @returns whether it is still there
bool CarFumes::fly(Flying& one, double seconds) {
    if (one.life <= 0.0F)
        return false;
    const double age = double{one.age} + seconds;
    if (age >= double{one.life}) {
        one.life = 0.0F;
        return false;
    }
    one.age = static_cast<float>(age);
    const double keeps = js::exp(-double{one.drag} * seconds);
    for (std::size_t i = 0; i < 3; i++) {
        const double push = i == 1 ? double{one.rises} * seconds : 0.0;
        one.speed[i] = static_cast<float>(double{one.speed[i]} * keeps + push);
        one.at[i] = static_cast<float>(double{one.at[i]} + double{one.speed[i]} * seconds);
    }
    return true;
}

void CarFumes::showPuffs(double seconds) {
    seenPuffs_.clear();
    for (std::size_t i = 0; i < puffs_.all.size(); i++) {
        Flying& p = puffs_.all[i];
        if (!fly(p, seconds))
            continue;
        const double t = double{p.age} / double{p.life};
        const double there = t < 0.12 ? t / 0.12 : t > 0.7 ? (1.0 - t) / 0.3 : 1.0;
        const auto size =
            static_cast<float>(js::max(0.001, double{p.size} * (1.0 + double{p.grows} * t) * there));
        // Each turned its own way: the web's are plain balls
        seenPuffs_.push_back({.at = p.at,
                              .size = size,
                              .colour = p.colour,
                              .alpha = 0.3F,
                              .turn = static_cast<float>(i) * 2.4F});
    }
}

void CarFumes::showSparks(double seconds) {
    seenSparks_.clear();
    for (Flying& p : sparks_.all) {
        if (!fly(p, seconds))
            continue;
        const double t = double{p.age} / double{p.life};
        const double fade = 1.0 - t;
        const Vector3 way{p.speed[0], p.speed[1], p.speed[2]};
        const double speed = length(way);
        const Quaternion turn = speed > 1e-4 ? turnTo({0.0, 0.0, 1.0}, way * (1.0 / speed)) : Quaternion{};
        const double wide = js::max(0.25, fade) * double{p.size};
        const double longer = js::min(3.2, 0.7 + speed * 0.1) * double{p.size};
        seenSparks_.push_back(
            {p.at, single(Vector3{wide * kSparkWide, wide * kSparkWide, longer * kSparkLong}), single(turn),
             single(times(towards(kSparkHot, kSparkCool, share(t * 1.4)), fade * fade)), 0.95F});
    }
}

} // namespace lcd
