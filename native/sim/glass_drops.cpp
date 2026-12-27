#include "sim/glass_drops.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
constexpr std::size_t kNone = static_cast<std::size_t>(-1);

/// Larger drops run off (m)
constexpr double kLargest = 0.0068;
/// Beads smaller than this aren't left behind, and dry within seconds (m)
constexpr double kFine = 0.0006;
/// What is smaller has dried (m)
constexpr double kSmallest = 0.00012;
constexpr double kFineDries = 0.00006;
constexpr double kVisorDries = 0.0004;
/// A drop of 1 mm holds on against this acceleration (m/s²), and larger ones less by their radius squared
constexpr double kHolds = 40.0;
/// Of the air at 1 m/s on a drop of 1 mm (m/s²)
constexpr double kAirPushes = 0.05;
/// m/s for each m/s² over what holds it, for each millimetre
constexpr double kSlides = 0.04;
constexpr double kFastest = 1.6;

/// After this long without water glass begins to dry, and this much later it dries as fast as it can (s)
constexpr double kDriesAfter = 10.0;
constexpr double kDriesOver = 20.0;
constexpr double kFilmDries = 0.04;

double cubed(double x) {
    return js::pow(x, 3.0);
}

/// Round a pivot, in the turn that holds a blade's whole stroke (rad)
double angleFrom(double x, double y) {
    const double angle = js::atan2(y, x);
    return angle < -std::numbers::pi / 2.0 ? angle + std::numbers::pi * 2.0 : angle;
}

std::size_t cellsOver(double length, double cell) {
    return static_cast<std::size_t>(std::max(1.0, std::ceil(length / cell)));
}

} // namespace

GlassDrying glassDrying(double secondsDry) {
    const double share = smoothStep(secondsDry, kDriesAfter, kDriesAfter + kDriesOver);
    return {kFineDries * share, kFilmDries * share};
}

GlassDrops::GlassDrops(On on, std::size_t most, double width, double height) : on_(on), most_(most) {
    drops_.reserve(most);
    gone_.reserve(most);
    cellOf_.reserve(most);
    resize(width, height);
}

void GlassDrops::resize(double width, double height) {
    width_ = std::max(0.05, width);
    height_ = std::max(0.05, height);
    // As wide as the farthest that two drops still touch
    cell_ = on_ == On::Visor ? 0.05 : 0.014;
    columns_ = cellsOver(width_, cell_);
    rows_ = cellsOver(height_, cell_);
    cellStart_.assign(columns_ * rows_ + 1, 0);
}

bool GlassDrops::anyFasterThan(double speed) const {
    return std::ranges::any_of(drops_, [&](const GlassDrop& d) {
        const double x = d.alongX;
        const double y = d.alongY;
        return x * x + y * y > speed * speed;
    });
}

double GlassDrops::chance() {
    seed_ = static_cast<std::uint32_t>(std::uint64_t{seed_} * 1664525U + 1013904223U);
    return seed_ / 4294967296.0;
}

void GlassDrops::append(const GlassDrop& drop) {
    drops_.push_back(drop);
    gone_.push_back(false);
}

bool GlassDrops::add(double x, double y, double radius) {
    if (const std::size_t hit = overlapping(x, y, radius, kNone); hit != kNone) {
        absorb(hit, x, y, radius);
        return true;
    }
    if (drops_.size() >= most_)
        return false;
    append({.x = static_cast<float>(x),
            .y = static_cast<float>(y),
            .radius = static_cast<float>(radius),
            .pin = static_cast<float>(0.6 + 0.8 * chance())});
    return true;
}

void GlassDrops::absorb(std::size_t into, double x, double y, double radius) {
    GlassDrop& d = drops_[into];
    const double own = cubed(d.radius);
    const double other = cubed(radius);
    const double both = own + other;
    d.x = static_cast<float>((d.x * own + x * other) / both);
    d.y = static_cast<float>((d.y * own + y * other) / both);
    d.radius = static_cast<float>(std::min(kLargest, js::cbrt(both)));
}

void GlassDrops::sort() {
    std::ranges::fill(cellStart_, 0);
    cellOf_.resize(drops_.size());
    inCells_.resize(drops_.size());
    const double perMetre = 1.0 / cell_;
    const auto place = [&](double at, std::size_t cells) {
        return static_cast<std::size_t>(
            std::clamp(std::floor(at * perMetre), 0.0, static_cast<double>(cells - 1)));
    };
    for (std::size_t i = 0; i < drops_.size(); i++) {
        cellOf_[i] = place(drops_[i].y, rows_) * columns_ + place(drops_[i].x, columns_);
        cellStart_[cellOf_[i] + 1]++;
    }
    for (std::size_t c = 1; c < cellStart_.size(); c++)
        cellStart_[c] += cellStart_[c - 1];
    cellNext_.assign(cellStart_.begin(), cellStart_.end() - 1);
    for (std::size_t i = 0; i < drops_.size(); i++)
        inCells_[cellNext_[cellOf_[i]]++] = i;
}

std::size_t GlassDrops::overlapping(double x, double y, double radius, std::size_t self) const {
    const auto columns = static_cast<double>(columns_);
    const auto rows = static_cast<double>(rows_);
    const double column = std::floor(x / cell_);
    const double row = std::floor(y / cell_);
    for (double j = std::max(0.0, row - 1.0); j <= std::min(rows - 1.0, row + 1.0); j++)
        for (double i = std::max(0.0, column - 1.0); i <= std::min(columns - 1.0, column + 1.0); i++) {
            const auto c = static_cast<std::size_t>(j * columns + i);
            for (std::size_t k = cellStart_[c]; k < cellStart_[c + 1]; k++) {
                const std::size_t other = inCells_[k];
                if (other == self || other >= drops_.size() || gone_[other])
                    continue;
                const double dx = drops_[other].x - x;
                const double dy = drops_[other].y - y;
                const double reach = (drops_[other].radius + radius) * 0.85;
                if (dx * dx + dy * dy < reach * reach)
                    return other;
            }
        }
    return kNone;
}

void GlassDrops::step(double seconds, double landing, double size, const DropForces& forces,
                      const WiperSweep* sweep, double dries) {
    const auto wipeAll = [&] {
        if (sweep != nullptr)
            for (const BladeArc& arc : *sweep)
                wipe(arc);
    };
    if (seconds <= 0.0) {
        if (sweep != nullptr) {
            wipeAll();
            tidy(0.0, 0.0);
        }
        return;
    }
    sort();
    double lands = std::floor(landing);
    if (chance() < landing - lands)
        lands++;
    // Mostly fine drops, with a few larger ones
    for (; lands > 0.0; lands--) {
        const double s = chance();
        const double radius =
            (on_ == On::Visor ? 0.0015 + 0.0035 * s * s : 0.0014 + 0.002 * s * s * s) * size;
        const double x = chance() * width_;
        const double y = chance() * height_;
        add(x, y, radius);
    }
    const std::size_t sorted = drops_.size();
    for (std::size_t i = 0; i < sorted; i++)
        if (!gone_[i])
            run(i, seconds, forces, sorted);
    wipeAll();
    tidy((on_ == On::Visor ? kVisorDries : kFineDries) * seconds, dries * seconds);
}

void GlassDrops::run(std::size_t i, double seconds, const DropForces& forces, std::size_t sorted) {
    const bool visor = on_ == On::Visor;
    const double x = drops_[i].x;
    const double y = drops_[i].y;
    const double r = drops_[i].radius;
    const double mm = r * 1000.0;
    double ax = forces.across;
    double ay = forces.up;
    if (forces.air > 0.5) {
        const double push = kAirPushes * forces.air * forces.air / (mm > 0.2 ? mm : 0.2);
        if (visor) {
            // Away from the middle, and up
            const double dx = x - width_ * 0.5;
            const double dy = y - height_ * 0.45;
            const double far = std::sqrt(dx * dx + dy * dy) + 0.02;
            ax += push * (dx / far) * 0.8;
            ay += push * ((dy / far) * 0.8 + 0.35);
        } else {
            // Up, and out towards the pillars
            const double side = (x / width_ - 0.5) * 2.0;
            const double up = y / height_;
            ax += push * side * (0.22 + 0.65 * up);
            ay += push;
        }
    }
    const double pull = ax * ax + ay * ay;
    const bool moving = drops_[i].alongX != 0.0F || drops_[i].alongY != 0.0F;
    const double holds = (kHolds * drops_[i].pin * (moving ? 0.76 : 1.0)) / (mm * mm);
    if (!(pull > holds * holds)) {
        drops_[i].alongX = drops_[i].alongY = 0.0F;
        return;
    }
    const double a = std::sqrt(pull);
    double speed = std::min(kFastest, kSlides * (a - holds) * mm);
    if (visor)
        speed = std::min(kFastest * 2.0, speed * 3.0);
    const double ux = ax / a;
    const double uy = ay / a;
    // It wanders on its way
    const double along = y * 4.2 + static_cast<double>(i) * 0.17;
    const double wander = (std::abs((along - std::floor(along)) * 2.0 - 1.0) - 0.5) * 0.28;
    const double vx = (ux - uy * wander) * speed;
    const double vy = (uy + ux * wander) * speed;
    drops_[i].alongX = static_cast<float>(vx);
    drops_[i].alongY = static_cast<float>(vy);
    drops_[i].x = static_cast<float>(x + vx * seconds);
    drops_[i].y = static_cast<float>(y + vy * seconds);
    const double moved = speed * seconds;
    drops_[i].ran = static_cast<float>(drops_[i].ran + moved);
    const double bead = r * (0.28 + 0.16 * chance());
    if (!visor && drops_[i].ran > 3.2 * r && bead > kFine && drops_.size() < most_) {
        drops_[i].ran = 0.0F;
        append({.x = static_cast<float>(x),
                .y = static_cast<float>(y),
                .radius = static_cast<float>(bead),
                .pin = static_cast<float>(0.8 + 0.8 * chance())});
        drops_[i].radius = static_cast<float>(js::cbrt(std::max(0.0, cubed(r) - cubed(bead))));
    }
    // The glass holds it more or less as it goes on
    if (chance() < moved * 60.0)
        drops_[i].pin = static_cast<float>(0.6 + 0.8 * chance());
    const std::size_t hit = overlapping(drops_[i].x, drops_[i].y, drops_[i].radius, i);
    if (hit != kNone && hit < sorted) {
        absorb(i, drops_[hit].x, drops_[hit].y, drops_[hit].radius);
        gone_[hit] = true;
    }
}

void GlassDrops::tidy(double fineDries, double dries) {
    std::size_t kept = 0;
    for (std::size_t i = 0; i < drops_.size(); i++) {
        if (gone_[i])
            continue;
        const double x = drops_[i].x;
        const double y = drops_[i].y;
        double r = drops_[i].radius;
        r -= r < kFine || on_ == On::Visor ? std::max(fineDries, dries) : dries;
        if (r < kSmallest || x < -r || x > width_ + r || y < -r || y > height_ + r)
            continue;
        drops_[kept] = drops_[i];
        drops_[kept].radius = static_cast<float>(r);
        kept++;
    }
    drops_.resize(kept);
    gone_.assign(kept, false);
}

void GlassDrops::wipe(const BladeArc& arc) {
    const double from = arc.fromDeg * kPerDegree;
    const double to = arc.toDeg * kPerDegree;
    if (std::abs(to - from) < 1e-5)
        return;
    const double low = std::min(from, to);
    const double high = std::max(from, to);
    const double way = js::sign(to - from);
    // About once a stroke, a drop on the blade leaves a trace
    const double leaves = std::min(0.5, (0.03 * std::abs(arc.toDeg - arc.fromDeg)) / 4.0);
    // Those on the same few millimetres of the blade become one
    constexpr double kStretch = 0.005;
    std::map<double, std::size_t> onBlade;
    const std::size_t end = drops_.size();
    for (std::size_t i = 0; i < end; i++) {
        if (gone_[i])
            continue;
        const double dx = drops_[i].x - arc.pivot[0];
        const double dy = drops_[i].y - arc.pivot[1];
        const double far = std::sqrt(dx * dx + dy * dy);
        if (far < arc.inner - 0.01 || far > arc.outer + drops_[i].radius)
            continue;
        const double aside = turnedAside(arc.beside, far);
        const double angle = angleFrom(dx, dy) - aside;
        if (angle < low - 0.002 || angle > high + 0.002)
            continue;
        if (chance() < leaves && drops_[i].radius > kFine && drops_.size() < most_) {
            const double trace = std::min(0.00035, drops_[i].radius * 0.3);
            append({.x = drops_[i].x, .y = drops_[i].y, .radius = static_cast<float>(trace), .pin = 1.4F});
            drops_[i].radius = static_cast<float>(js::cbrt(cubed(drops_[i].radius) - cubed(trace)));
        }
        // Just ahead of the blade
        const double lead = to + way * (0.01 + drops_[i].radius / std::max(0.05, far));
        const double reach = std::min(far, arc.outer);
        const double there = lead + aside;
        drops_[i].x = static_cast<float>(arc.pivot[0] + js::cos(there) * reach);
        drops_[i].y = static_cast<float>(arc.pivot[1] + js::sin(there) * reach);
        drops_[i].alongX = drops_[i].alongY = 0.0F;
        const auto [first, isFirst] = onBlade.try_emplace(std::floor(far / kStretch), i);
        if (!isFirst) {
            absorb(first->second, drops_[i].x, drops_[i].y, drops_[i].radius);
            gone_[i] = true;
        }
    }
}

GlassFilm::GlassFilm(double width, double height, double cell) {
    resize(width, height, cell);
}

void GlassFilm::resize(double width, double height, double cell) {
    width_ = width;
    height_ = height;
    cell_ = cell;
    columns_ = cellsOver(width, cell);
    rows_ = cellsOver(height, cell);
    wet_.assign(columns_ * rows_, 0.0F);
    wiped_.assign(columns_ * rows_, 0);
    patches_.assign(columns_ * rows_, 0);
    polar_.clear();
    wettest_ = 0.0;
}

void GlassFilm::clear() {
    std::ranges::fill(wet_, 0.0F);
    wettest_ = 0.0;
}

const GlassFilm::Polar& GlassFilm::from(const std::array<double, 2>& pivot) {
    if (const auto known = std::ranges::find(polar_, pivot, &Polar::pivot); known != polar_.end())
        return *known;
    Polar out{pivot, {}, {}};
    const double wide = width_ / static_cast<double>(columns_);
    const double tall = height_ / static_cast<double>(rows_);
    for (std::size_t j = 0; j < rows_; j++)
        for (std::size_t i = 0; i < columns_; i++) {
            const double dx = (static_cast<double>(i) + 0.5) * wide - pivot[0];
            const double dy = (static_cast<double>(j) + 0.5) * tall - pivot[1];
            out.distance.push_back(static_cast<float>(js::hypot(dx, dy)));
            out.angle.push_back(static_cast<float>(angleFrom(dx, dy)));
        }
    return polar_.emplace_back(std::move(out));
}

void GlassFilm::step(double seconds, double gains, double loses, const WiperSweep* sweep) {
    const double add = gains * seconds;
    const double keep = js::exp(-(loses + 0.01) * seconds);
    for (float& wet : wet_)
        wet = static_cast<float>(std::min(1.0, wet * keep + add));
    if (sweep == nullptr)
        return;
    const double margin = cell_ * 0.7;
    for (const BladeArc& arc : *sweep) {
        const Polar& polar = from(arc.pivot);
        const double low = std::min(arc.fromDeg, arc.toDeg) * kPerDegree;
        const double high = std::max(arc.fromDeg, arc.toDeg) * kPerDegree;
        for (std::size_t k = 0; k < wet_.size(); k++) {
            const double far = polar.distance[k];
            if (far < arc.inner - margin || far > arc.outer + margin)
                continue;
            const double beside = margin / std::max(0.05, far);
            const double angle = polar.angle[k] - turnedAside(arc.beside, far);
            if (angle < low - beside || angle > high + beside)
                continue;
            if (wet_[k] > 0.02)
                wiped_[k]++;
            wet_[k] = 0.0F;
        }
    }
}

void GlassFilm::pack() {
    float most = 0.0F;
    for (std::size_t k = 0; k < wet_.size(); k++) {
        most = std::max(most, wet_[k]);
        patches_[k] = static_cast<std::uint32_t>(wet_[k] * 255.0 + 0.5) | std::uint32_t{wiped_[k]} << 8U;
    }
    wettest_ = most;
}

} // namespace lcd
