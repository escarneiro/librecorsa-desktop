#include "sim/chunk_flight.hpp"

#include "core/quaternion.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

constexpr double kFalls = 9.81;
/// Of its life over which it shrinks away
constexpr double kShrinks = 0.2;
/// It lies this much of its size over the ground
constexpr double kRests = 0.6;
/// What it keeps of its level speed where it touches the ground
constexpr double kScrapes = 0.62;
/// It doesn't leave the ground any more when slower than this (m/s)
constexpr double kStays = 0.45;
constexpr double kLongestStep = 0.1;

std::array<float, 3> single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}
Vector3 wide(const std::array<float, 3>& v) {
    return {v[0], v[1], v[2]};
}
std::array<float, 3> single(const std::array<double, 3>& v) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])};
}
std::array<float, 4> single(const Quaternion& q) {
    return {static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z),
            static_cast<float>(q.w)};
}
Quaternion wide(const std::array<float, 4>& q) {
    return {q[0], q[1], q[2], q[3]};
}

} // namespace

std::vector<RockCorner> rockCorners() {
    // An icosahedron as Three.js has it
    const double t = (1.0 + std::sqrt(5.0)) / 2.0;
    std::array<Vector3, 12> corners{{{-1, t, 0},
                                     {1, t, 0},
                                     {-1, -t, 0},
                                     {1, -t, 0},
                                     {0, -1, t},
                                     {0, 1, t},
                                     {0, -1, -t},
                                     {0, 1, -t},
                                     {t, 0, -1},
                                     {t, 0, 1},
                                     {-t, 0, -1},
                                     {-t, 0, 1}}};
    constexpr std::array<std::size_t, 60> sides{
        11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 0, 5, 9, 1, 11, 4,  5, 10, 2,  11, 7, 6, 10, 1, 8, 7,
        9,  4, 3, 4, 2, 3, 2, 6, 3, 6, 8,  3, 8,  9,  3, 9, 5, 4, 4,  11, 2, 2,  10, 6,  6, 7, 8,  8, 1, 9};
    // Each pushed in or out, in the order they come up
    std::array<bool, 12> pushed{};
    std::int64_t seed = 7;
    std::vector<RockCorner> out;
    for (const std::size_t side : sides) {
        Vector3& corner = corners[side];
        if (!pushed[side]) {
            pushed[side] = true;
            seed = (seed * 16807) % 2147483647;
            const double by = 0.7 + 0.5 * (static_cast<double>(seed) / 2147483647.0);
            corner = normalized(corner);
            corner = {corner.x * by, corner.y * by * 0.75, corner.z * by};
        }
        out.push_back({single(corner), {}});
    }
    for (std::size_t i = 0; i < out.size(); i += 3) {
        const Vector3 a = wide(out[i].at);
        const Vector3 b = wide(out[i + 1].at);
        const Vector3 c = wide(out[i + 2].at);
        const std::array<float, 3> normal = single(normalized(cross(c - b, a - b)));
        out[i].normal = out[i + 1].normal = out[i + 2].normal = normal;
    }
    return out;
}

void ChunkFlight::setMost(std::size_t most) {
    most_ = most;
    if (chunks_.size() > most_)
        chunks_.resize(most_);
}

void ChunkFlight::add(const Chunk& chunk, const std::function<double()>& random) {
    if (most_ == 0)
        return;
    Flying f{};
    f.at = single(chunk.at);
    f.speed = single(chunk.speed);
    f.colour = single(chunk.colour);
    f.ground = static_cast<float>(chunk.ground);
    f.size = static_cast<float>(chunk.size);
    f.life = static_cast<float>(chunk.life);
    f.bounce = static_cast<float>(chunk.bounce);
    f.drag = static_cast<float>(chunk.drag);
    f.kind = chunk.kind;
    // One by one, in the web's order
    std::array<double, 4> turn{};
    for (double& part : turn)
        part = random() - 0.5;
    f.turn = single(normalized(Quaternion{turn[0], turn[1], turn[2], turn[3]}));
    const double tumble = chunk.kind == Chunk::Kind::Blade ? 18.0 : 10.0;
    for (float& part : f.tumble)
        part = static_cast<float>((random() - 0.5) * tumble);
    if (chunks_.size() < most_)
        chunks_.push_back(f);
    else
        chunks_[next_++ % most_] = f;
}

void ChunkFlight::advance(double seconds) {
    const double time = js::min(js::max(seconds, 0.0), kLongestStep);
    seen_.clear();
    for (std::size_t i = 0; i < chunks_.size();) {
        Flying& c = chunks_[i];
        const double age = double{c.age} + time;
        c.age = static_cast<float>(age);
        if (age >= double{c.life}) {
            c = chunks_.back();
            chunks_.pop_back();
            continue;
        }
        move(c, time);
        seen_.push_back(look(c, age));
        i++;
    }
}

void ChunkFlight::move(Flying& c, double time) {
    auto& [x, y, z] = c.at;
    auto& [vx, vy, vz] = c.speed;
    const auto keep = [](float& what, double value) { what = static_cast<float>(value); };
    const bool blade = c.kind == Chunk::Kind::Blade;
    const double keeps = js::exp(-double{c.drag} * time);
    keep(vx, double{vx} * keeps);
    keep(vz, double{vz} * keeps);
    // A blade of grass falls slowly
    keep(vy, double{vy} * (blade ? keeps : 1.0) - kFalls * time);
    keep(x, double{x} + double{vx} * time);
    keep(y, double{y} + double{vy} * time);
    keep(z, double{z} + double{vz} * time);
    const double rest = double{c.ground} + double{c.size} * kRests;
    bool rolls = false;
    if (double{y} < rest) {
        keep(y, rest);
        if (vy < 0.0F) {
            keep(vy, -double{vy} * double{c.bounce});
            keep(vx, double{vx} * kScrapes);
            keep(vz, double{vz} * kScrapes);
        }
        if (double{vy} < kStays) {
            vy = 0.0F;
            const bool stone = c.kind == Chunk::Kind::Stone;
            const double slows = js::exp(-(stone ? 3.0 : 8.0) * time);
            keep(vx, double{vx} * slows);
            keep(vz, double{vz} * slows);
            rolls = stone;
        }
    }
    if (rolls) {
        const double speed = js::hypot(vx, vz);
        if (speed > 0.02) {
            const Vector3 axis = Vector3{vz, 0.0, -double{vx}} / speed;
            c.turn = single(aroundAxis(axis, (speed / js::max(c.size, 0.005)) * time) * wide(c.turn));
        }
        c.tumble = {};
    } else if (double{y} > rest + 1e-3) {
        const Vector3 tumble = wide(c.tumble);
        const double rate = js::hypot(tumble.x, tumble.y, tumble.z);
        if (rate > 0.0)
            c.turn = single(aroundAxis({tumble.x / rate, tumble.y / rate, tumble.z / rate}, rate * time) *
                            wide(c.turn));
    }
}

SeenChunk ChunkFlight::look(const Flying& c, double age) {
    const double t = age / double{c.life};
    const double size = double{c.size} * (t > 1.0 - kShrinks ? (1.0 - t) / kShrinks : 1.0);
    const bool blade = c.kind == Chunk::Kind::Blade;
    return {c.at, single(Vector3{size, blade ? size * 0.18 : size, blade ? size * 0.5 : size}), c.turn,
            c.colour};
}

} // namespace lcd
