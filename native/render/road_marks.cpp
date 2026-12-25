#include "render/road_marks.hpp"

#include "core/jsmath.hpp"
#include "sim/tyre_marks.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lcd {

namespace {

/// A square's side (m), more on a circuit so long that its squares don't fit the picture
constexpr double kSide = 16.0;
/// Past the road's edge (m): the gutters, and wheels a little wide
constexpr double kMargin = 4.0;

// What one tyre adds as it passes: laid rubber, the darkest mark, dirt
constexpr double kRubberPass = 10.0;
constexpr double kMarkPass = 210.0;
constexpr double kDirtPass = 150.0;
/// And the marbles of a car cornering as hard as it can
constexpr double kMarblePass = 14.0;
/// Braking hard without sliding, by the front and rear tyres: many laps of it darken a braking zone
constexpr double kBrakePassFront = 14.0;
constexpr double kBrakePassRear = 7.0;
constexpr double kHardBraking = 0.75;
constexpr double kBrakingSpeed = 18.0;
/// And on a wet road, how much of its water a tyre pushes away
constexpr double kDryingPass = 60.0;
/// The road counts as wet from the first on, and as dry again below the second
constexpr double kWetFrom = 0.08;
constexpr double kDryBelow = 0.03;
/// How long each of rubber, marks, dirt and marbles takes to fade by one of 255 steps (s)
constexpr std::array<double, 4> kFade{2.0, 1.2, 0.25, 4.0};
/// And the tracks in the water, in the heaviest rain and without any
constexpr double kTracksInRain = 0.6;
constexpr double kTracksAfter = 3.0;
/// Fading alone is drawn this often (1/s)
constexpr double kFadesDrawn = 30.0;
/// The road (m) over which a tyre loses most of its dirt
constexpr double kDirtCarried = 22.0;
/// A wheel lays a piece once it has gone this far (m); farther than the other it was put elsewhere
constexpr double kLeastPiece = 0.3;
constexpr double kMostPiece = 4.0;
/// How fast a mark sets in and ends (s), so that a wavering slide doesn't leave dashes
constexpr double kMarkRises = 0.03;
constexpr double kMarkFalls = 0.08;
constexpr double kFrontHalfWidth = 0.15;
constexpr double kRearHalfWidth = 0.18;
constexpr double kMarblesHalfWidth = 0.9;

/// A tyre's pass is as strong as this at each of these places across it
constexpr std::array<double, 4> kAcross{-1.0, -0.4, 0.4, 1.0};
constexpr std::array<double, 4> kStrength{0.0, 1.0, 1.0, 0.0};

double smooth(double low, double high, double x) {
    const double t = js::min(1.0, js::max(0.0, (x - low) / (high - low)));
    return t * t * (3.0 - 2.0 * t);
}

template <typename Corner> double along(const Corner& c, bool x) {
    return x ? c.x : c.z;
}

/// Leaves of a polygon what is on one side of a line along x or z
template <typename Corner>
std::vector<Corner> cutAt(const std::vector<Corner>& polygon, bool x, double at, double side) {
    std::vector<Corner> out;
    if (polygon.size() < 3)
        return out;
    for (std::size_t i = 0; i < polygon.size(); i++) {
        const Corner& a = polygon[i];
        const Corner& b = polygon[(i + 1) % polygon.size()];
        const double inA = side * (along(a, x) - at);
        const double inB = side * (along(b, x) - at);
        if (inA >= 0.0)
            out.push_back(a);
        if ((inA >= 0.0) != (inB >= 0.0)) {
            const double t = inA / (inA - inB);
            Corner c{a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, {}};
            for (std::size_t k = 0; k < 4; k++)
                c.adds[k] = a.adds[k] + (b.adds[k] - a.adds[k]) * t;
            out.push_back(c);
        }
    }
    return out;
}

} // namespace

Image RoadTiles::index() const {
    Image out{across, down, std::vector<std::uint8_t>(places.size() * 4, 0)};
    for (std::size_t i = 0; i < places.size(); i++) {
        if (places[i] < 0)
            continue;
        out.pixels[i * 4] = static_cast<std::uint8_t>(places[i] % placesInRow);
        out.pixels[i * 4 + 1] = static_cast<std::uint8_t>(places[i] / placesInRow);
        out.pixels[i * 4 + 2] = 255;
        out.pixels[i * 4 + 3] = 255;
    }
    return out;
}

std::optional<RoadTiles> roadTiles(std::span<const TrackSample> road, int pixels, int most) {
    if (road.size() < 2)
        return std::nullopt;
    constexpr double inf = std::numeric_limits<double>::infinity();
    double lowX = inf;
    double highX = -inf;
    double lowZ = inf;
    double highZ = -inf;
    for (const TrackSample& s : road) {
        const double reach = s.width * 0.5 + kMargin;
        lowX = js::min(lowX, s.position.x - reach);
        highX = js::max(highX, s.position.x + reach);
        lowZ = js::min(lowZ, s.position.z - reach);
        highZ = js::max(highZ, s.position.z + reach);
    }
    if (!std::isfinite(lowX))
        return std::nullopt;
    const int perSide = most / pixels;
    double side = kSide;
    for (int attempt = 0; attempt < 8; attempt++) {
        RoadTiles out;
        out.side = side;
        out.pixels = pixels;
        out.x = lowX;
        out.z = lowZ;
        out.across = static_cast<int>(std::ceil((highX - lowX) / side)) + 1;
        out.down = static_cast<int>(std::ceil((highZ - lowZ) / side)) + 1;
        out.places.assign(static_cast<std::size_t>(out.across) * static_cast<std::size_t>(out.down), -1);
        const auto mark = [&](double x, double z) {
            const double column = std::floor((x - lowX) / side);
            const double row = std::floor((z - lowZ) / side);
            if (!(column >= 0.0 && row >= 0.0 && column < out.across && row < out.down))
                return;
            int& place = out.places[static_cast<std::size_t>(row * out.across + column)];
            if (place < 0)
                place = out.used++;
        };
        const double step = side / 4.0;
        for (std::size_t i = 0; i < road.size(); i++) {
            const TrackSample& a = road[i];
            const TrackSample& b = road[i + 1 < road.size() ? i + 1 : i];
            const double length = js::hypot(b.position.x - a.position.x, b.position.z - a.position.z);
            // Where an open road ends, the way back to its start is no road
            const int parts =
                length > 0.0 && length < 8.0 * side ? static_cast<int>(std::ceil(length / step)) : 1;
            for (int j = 0; j < parts; j++) {
                const double t = static_cast<double>(j) / parts;
                const double x = a.position.x + (b.position.x - a.position.x) * t;
                const double z = a.position.z + (b.position.z - a.position.z) * t;
                const double rightX = a.binormal.x + (b.binormal.x - a.binormal.x) * t;
                const double rightZ = a.binormal.z + (b.binormal.z - a.binormal.z) * t;
                const double reach = (a.width + (b.width - a.width) * t) * 0.5 + kMargin;
                const int places = std::max(1, static_cast<int>(std::ceil((2.0 * reach) / step)));
                for (int k = 0; k <= places; k++) {
                    const double lateral = -reach + (2.0 * reach * k) / places;
                    mark(x + rightX * lateral, z + rightZ * lateral);
                }
            }
        }
        if (out.used > perSide * perSide) {
            side *= std::sqrt(static_cast<double>(out.used) / (perSide * perSide)) * 1.04;
            continue;
        }
        out.placesInRow = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(out.used))));
        out.width = out.placesInRow * pixels;
        out.height = (out.used + out.placesInRow - 1) / out.placesInRow * pixels;
        return out;
    }
    return std::nullopt;
}

RoadMarks::RoadMarks(RoadTiles tiles, std::function<double()> random)
    : tiles_(std::move(tiles)), random_(std::move(random)) {}

void RoadMarks::clear() {
    trail_.reset();
    waiting_.clear();
    clears_ = true;
    clocks_.fill(0.0);
    sinceDrawn_ = 0.0;
}

void RoadMarks::lay(double seconds, const Car* car, double wetness) {
    if (const bool drying = wetness > (drying_ ? kDryBelow : kWetFrom); drying != drying_) {
        drying_ = drying;
        clearsAlpha_ = true;
    }
    if (car == nullptr) {
        trail_.reset();
        return;
    }
    if (!trail_)
        trail_ = Trail{};
    const double time = js::min(0.1, js::max(0.0, seconds));
    for (std::size_t i = 0; i < 4; i++)
        layWheel(i, time, *car);
    layMarbles(time, *car);
}

void RoadMarks::layWheel(std::size_t i, double seconds, const Car& car) {
    const Wheel& wheel = car.wheels[i];
    Trail& t = *trail_;
    if (wheel.on == Under::Nothing) {
        t.touching[i] = false;
        return;
    }
    // Paved run-off isn't on these pictures, nor does it stick to the tyre
    const bool onRoad = wheel.on == Under::Road || wheel.on == Under::Kerb;
    const bool loose = wheel.on == Under::Grass || wheel.on == Under::Gravel;
    const double wanted = onRoad ? wheel.mark : 0.0;
    const double before = t.mark[i];
    t.mark[i] = static_cast<float>(
        before + (wanted - before) * (1.0 - js::exp(-seconds / (wanted > before ? kMarkRises : kMarkFalls))));
    if (loose && car.speed > 2.0)
        t.dirt[i] = 1.0F;
    const auto start = [&] {
        t.x[i] = wheel.x;
        t.z[i] = wheel.z;
    };
    if (!t.touching[i]) {
        start();
        t.touching[i] = true;
        return;
    }
    const double length = js::hypot(wheel.x - t.x[i], wheel.z - t.z[i]);
    // A fast car goes farther in a long frame
    if (length > js::max(kMostPiece, 1.5 * car.speed * seconds)) {
        start();
        return;
    }
    if (length < kLeastPiece)
        return;
    if (onRoad) {
        const bool front = i < 2;
        const bool braking = !drying_ && car.brake > kHardBraking && car.speed > kBrakingSpeed;
        const double mark = t.mark[i] > 0.04 ? t.mark[i] : 0.0;
        const double dirt = t.dirt[i] > 0.03 ? t.dirt[i] : 0.0;
        const double brakes = braking ? (front ? kBrakePassFront : kBrakePassRear) : 0.0;
        strip(t.x[i], t.z[i], wheel.x, wheel.z, front ? kFrontHalfWidth : kRearHalfWidth,
              {kRubberPass / 255.0, (mark * kMarkPass + brakes) / 255.0, (dirt * kDirtPass) / 255.0,
               drying_ ? kDryingPass / 255.0 : 0.0});
        t.dirt[i] = static_cast<float>(t.dirt[i] * js::exp(-length / kDirtCarried));
    }
    start();
}

void RoadMarks::layMarbles(double seconds, const Car& car) {
    Trail& t = *trail_;
    if (drying_) {
        t.marbles = false;
        return;
    }
    const double sideways = std::abs(car.turning * car.speed);
    const double amount = smooth(10.0, 30.0, sideways) * smooth(12.0, 25.0, car.speed);
    if (amount <= 0.02) {
        t.marbles = false;
        return;
    }
    double x = 0.0;
    double z = 0.0;
    for (const Wheel& wheel : car.wheels) {
        x += wheel.x * 0.25;
        z += wheel.z * 0.25;
    }
    // Off the car's outer side
    const double side = (car.turning > 0.0 ? 1.0 : -1.0) * (1.9 + 1.2 * random_());
    x += car.leftX * side;
    z += car.leftZ * side;
    const double length = js::hypot(x - t.marblesX, z - t.marblesZ);
    const bool far = length > js::max(kMostPiece, 1.5 * car.speed * seconds);
    if (t.marbles && !far) {
        if (length < kLeastPiece)
            return;
        strip(t.marblesX, t.marblesZ, x, z, kMarblesHalfWidth,
              {0.0, 0.0, 0.0, (amount * kMarblePass) / 255.0});
    }
    t.marblesX = x;
    t.marblesZ = z;
    t.marbles = true;
}

void RoadMarks::strip(double x0, double z0, double x1, double z1, double halfWidth,
                      const std::array<double, 4>& adds) {
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = js::hypot(dx, dz);
    if (!(length > 0.0))
        return;
    const double acrossX = -dz / length;
    const double acrossZ = dx / length;
    const auto corner = [&](double x, double z, std::size_t edge) {
        const double off = kAcross[edge] * halfWidth;
        Corner c{x + acrossX * off, z + acrossZ * off, adds};
        for (double& v : c.adds)
            v *= kStrength[edge];
        return c;
    };
    for (std::size_t s = 0; s + 1 < kAcross.size(); s++)
        polygon({corner(x0, z0, s), corner(x1, z1, s), corner(x1, z1, s + 1), corner(x0, z0, s + 1)});
}

void RoadMarks::polygon(const std::array<Corner, 4>& corners) {
    const auto [lowX, highX] = std::ranges::minmax(corners, {}, &Corner::x);
    const auto [lowZ, highZ] = std::ranges::minmax(corners, {}, &Corner::z);
    const auto square = [&](double at, double from, int most) {
        return static_cast<int>(
            std::clamp(std::floor((at - from) / tiles_.side), -1.0, static_cast<double>(most)));
    };
    const int lastColumn = std::min(tiles_.across - 1, square(highX.x, tiles_.x, tiles_.across));
    const int lastRow = std::min(tiles_.down - 1, square(highZ.z, tiles_.z, tiles_.down));
    for (int row = std::max(0, square(lowZ.z, tiles_.z, tiles_.down)); row <= lastRow; row++)
        for (int column = std::max(0, square(lowX.x, tiles_.x, tiles_.across)); column <= lastColumn;
             column++) {
            const int place =
                tiles_.places[static_cast<std::size_t>(row) * static_cast<std::size_t>(tiles_.across) +
                              static_cast<std::size_t>(column)];
            if (place < 0)
                continue;
            const double x = tiles_.x + column * tiles_.side;
            const double z = tiles_.z + row * tiles_.side;
            std::vector<Corner> cut(corners.begin(), corners.end());
            if (lowX.x < x || highX.x > x + tiles_.side || lowZ.z < z || highZ.z > z + tiles_.side) {
                cut = cutAt(cut, true, x, 1.0);
                cut = cutAt(cut, true, x + tiles_.side, -1.0);
                cut = cutAt(cut, false, z, 1.0);
                cut = cutAt(cut, false, z + tiles_.side, -1.0);
                if (cut.size() < 3)
                    continue;
            }
            write(cut, place, x, z);
        }
}

void RoadMarks::write(std::span<const Corner> polygon, int place, double x, double z) {
    const std::size_t triangles = polygon.size() - 2;
    if (waiting_.size() + triangles * 3 > kMostVertices)
        return;
    const double pixelsPerMetre = tiles_.pixels / tiles_.side;
    const double left = place % tiles_.placesInRow * tiles_.pixels;
    const double top = place / tiles_.placesInRow * tiles_.pixels;
    const double acrossPixel = 1.0 / tiles_.width;
    const double downPixel = 1.0 / tiles_.height;
    for (std::size_t t = 0; t < triangles; t++)
        for (const std::size_t i : {std::size_t{0}, t + 1, t + 2}) {
            const Corner& c = polygon[i];
            Vertex v{{static_cast<float>((left + (c.x - x) * pixelsPerMetre) * acrossPixel),
                      static_cast<float>((top + (c.z - z) * pixelsPerMetre) * downPixel)},
                     {}};
            std::ranges::transform(c.adds, v.adds.begin(), [](double a) { return static_cast<float>(a); });
            waiting_.push_back(v);
        }
}

std::optional<RoadMarks::Drawing> RoadMarks::draw(double seconds, double rain) {
    sinceDrawn_ += js::min(0.25, js::max(0.0, seconds));
    if (waiting_.empty() && !clears_ && !clearsAlpha_ && sinceDrawn_ < 1.0 / kFadesDrawn * 0.9)
        return std::nullopt;
    const double time = js::min(0.25, sinceDrawn_);
    sinceDrawn_ = 0.0;
    Drawing out;
    bool fades = false;
    std::array<double, 4> each = kFade;
    each[0] /= 1.0 + 3.0 * rain;
    if (drying_)
        each[3] = kTracksInRain + (1.0 - rain) * (kTracksAfter - kTracksInRain);
    for (std::size_t i = 0; i < clocks_.size(); i++) {
        clocks_[i] += time;
        const double steps = std::floor(clocks_[i] / each[i]);
        if (steps > 0.0) {
            clocks_[i] -= steps * each[i];
            out.fades[i] = static_cast<float>(js::min(255.0, steps) / 255.0);
            fades = true;
        }
    }
    if (std::exchange(clearsAlpha_, false)) {
        out.fades[3] = 1.0F;
        fades = true;
    }
    drawn_.clear();
    std::swap(drawn_, waiting_);
    if (!fades && drawn_.empty() && !clears_)
        return std::nullopt;
    out.clear = std::exchange(clears_, false);
    out.triangles = drawn_;
    return out;
}

} // namespace lcd
