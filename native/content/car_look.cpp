#include "content/car_look.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Place = std::array<float, 2>;

double numberIn(const Json& value, const std::string& where, double low, double high) {
    if (!value.is_number())
        throw std::runtime_error(where + " must be a number");
    const double number = value.get<double>();
    if (!(number >= low && number <= high))
        throw std::runtime_error(where + " is out of range");
    return number;
}

double numberAt(const Json& from, const char* key, const std::string& where, double low, double high) {
    const std::string at = where + "." + key;
    if (!from.is_object() || !from.contains(key))
        throw std::runtime_error(at + " is missing");
    return numberIn(from.at(key), at, low, high);
}

/// Of the triangle's corners in the picture, moved into its 0 to 1
struct Corners {
    std::array<double, 3> x{};
    std::array<double, 3> y{};
};

Corners cornersOf(std::span<const Place> places, std::size_t triangle, bool shifted) {
    Corners out;
    for (std::size_t i = 0; i < 3; i++) {
        out.x[i] = double{places[triangle * 3 + i][0]};
        out.y[i] = double{places[triangle * 3 + i][1]};
    }
    if (shifted) {
        const double left = std::floor(std::ranges::min(out.x));
        const double top = std::floor(std::ranges::min(out.y));
        for (std::size_t i = 0; i < 3; i++) {
            out.x[i] -= left;
            out.y[i] -= top;
        }
    }
    return out;
}

bool inside(double px, double py, const Corners& c) {
    // A triangle without an area holds no point
    if (std::abs((c.x[1] - c.x[0]) * (c.y[2] - c.y[0]) - (c.x[2] - c.x[0]) * (c.y[1] - c.y[0])) <= 1e-12)
        return false;
    bool less = false;
    bool more = false;
    for (std::size_t i = 0; i < 3; i++) {
        const std::size_t next = (i + 1) % 3;
        const double side = (px - c.x[next]) * (c.y[i] - c.y[next]) - (c.x[i] - c.x[next]) * (py - c.y[next]);
        less = less || side < 0.0;
        more = more || side > 0.0;
    }
    return !(less && more);
}

double distanceToEdges(double px, double py, const Corners& c) {
    double nearest = INFINITY;
    for (std::size_t i = 0; i < 3; i++) {
        const std::size_t next = (i + 1) % 3;
        const double dx = c.x[next] - c.x[i];
        const double dy = c.y[next] - c.y[i];
        const double length = dx * dx + dy * dy;
        const double t =
            length > 0.0 ? std::clamp(((px - c.x[i]) * dx + (py - c.y[i]) * dy) / length, 0.0, 1.0) : 0.0;
        nearest = std::min(nearest, std::hypot(px - c.x[i] - t * dx, py - c.y[i] - t * dy));
    }
    return nearest;
}

} // namespace

CarLook carLookOf(std::string_view text) {
    const Json json = Json::parse(text, nullptr, false);
    if (!json.is_object())
        throw std::runtime_error("look must be an object");
    CarLook out;
    if (json.contains("lamps")) {
        const Json& from = json.at("lamps");
        const std::string at = "look.lamps";
        LampPlan& plan = out.lamps.emplace();
        plan.halfWidth = numberAt(from, "halfWidth", at, 0.0, 3.0);
        plan.height = numberAt(from, "height", at, 0.0, 3.0);
        plan.frontAt = numberAt(from, "frontAt", at, 0.0, 8.0);
        plan.flare = numberAt(from, "flare", at, 0.0, 3.0);
        plan.rearFlare = numberAt(from, "rearFlare", at, 0.0, 3.0);
        for (const Json& lamp : from.value("rear", Json::array())) {
            if (!lamp.is_array() || lamp.size() != 4)
                throw std::runtime_error(at + ".rear must have four numbers for each lamp");
            std::array<double, 4>& to = plan.rear.emplace_back();
            for (std::size_t i = 0; i < 4; i++)
                to[i] = numberIn(lamp[i], at + ".rear", -8.0, 8.0);
        }
        for (const Json& island : from.value("islands", Json::array())) {
            if (!island.is_array() || island.size() < 2 || island.size() > 3)
                throw std::runtime_error(at + ".islands must have two or three numbers each");
            plan.islands.push_back(
                {numberIn(island[0], at + ".islands", 0.0, 1.0),
                 numberIn(island[1], at + ".islands", 0.0, 1.0),
                 island.size() > 2 ? numberIn(island[2], at + ".islands", 0.0, 1.0) : 1.0});
        }
    }
    if (json.contains("overWheel")) {
        const Json& from = json.at("overWheel");
        const std::string at = "look.overWheel";
        const Json place = from.is_object() ? from.value("fromEye", Json()) : Json();
        if (!place.is_array() || place.size() != 3)
            throw std::runtime_error(at + ".fromEye must be three numbers");
        out.overWheel = CarLook::OverWheel{{numberIn(place[0], at + ".fromEye", -2.0, 2.0),
                                            numberIn(place[1], at + ".fromEye", -2.0, 2.0),
                                            numberIn(place[2], at + ".fromEye", -2.0, 2.0)},
                                           numberAt(from, "pitchDeg", at, -80.0, 80.0),
                                           numberAt(from, "fov", at, 10.0, 120.0)};
    }
    if (json.contains("cockpitForward"))
        out.cockpitForward = numberIn(json.at("cockpitForward"), "look.cockpitForward", -1.0, 1.0);
    return out;
}

std::vector<float> islandGlow(std::span<const Place> places, std::span<const LampIsland> islands) {
    const std::size_t triangles = places.size() / 3;
    std::vector<std::size_t> joined(triangles);
    std::iota(joined.begin(), joined.end(), std::size_t{0});
    const auto pieceOf = [&](std::size_t at) {
        while (joined[at] != at) {
            joined[at] = joined[joined[at]];
            at = joined[at];
        }
        return at;
    };
    // Corners this close are one
    constexpr double kSteps = 4096.0;
    std::map<std::pair<double, double>, std::size_t> first;
    for (std::size_t i = 0; i < triangles * 3; i++) {
        const std::pair corner{std::floor(double{places[i][0]} * kSteps + 0.5),
                               std::floor(double{places[i][1]} * kSteps + 0.5)};
        const auto [there, isNew] = first.try_emplace(corner, i / 3);
        if (!isNew)
            joined[pieceOf(there->second)] = pieceOf(i / 3);
    }
    std::vector<float> ofPiece(triangles, -1.0f);
    for (const LampIsland& island : islands)
        for (std::size_t t = 0; t < triangles; t++)
            // As it lies, or moved into the picture's 0 to 1
            if (inside(island.u, island.v, cornersOf(places, t, false)) ||
                inside(island.u, island.v, cornersOf(places, t, true))) {
                float& glow = ofPiece[pieceOf(t)];
                glow = std::max({glow, 0.0f, static_cast<float>(island.glow)});
            }
    std::vector<float> out(triangles);
    for (std::size_t t = 0; t < triangles; t++)
        out[t] = ofPiece[pieceOf(t)];
    return out;
}

std::optional<Image> islandMask(std::span<const Place> places, std::span<const LampIsland> islands,
                                int size) {
    const std::vector<float> glow = islandGlow(places, islands);
    if (std::ranges::none_of(glow, [](float g) { return g >= 0.0f; }))
        return std::nullopt;
    Image out;
    out.width = out.height = size;
    out.pixels.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4, 0);
    for (std::size_t i = 3; i < out.pixels.size(); i += 4)
        out.pixels[i] = 255;
    // A little over its edge, so that no dark line shows where two meet
    constexpr double kEdge = 0.75;
    for (std::size_t t = 0; t < glow.size(); t++) {
        if (glow[t] < 0.0f)
            continue;
        const auto level =
            static_cast<std::uint8_t>(std::lround(255.0 * std::clamp(double{glow[t]}, 0.0, 1.0)));
        Corners c = cornersOf(places, t, true);
        for (std::size_t i = 0; i < 3; i++) {
            c.x[i] *= size;
            c.y[i] *= size;
        }
        const auto from = [&](const std::array<double, 3>& along) {
            return static_cast<int>(
                std::clamp(std::floor(std::ranges::min(along) - kEdge), 0.0, double(size)));
        };
        const auto to = [&](const std::array<double, 3>& along) {
            return static_cast<int>(
                std::clamp(std::ceil(std::ranges::max(along) + kEdge), 0.0, double(size)));
        };
        for (int y = from(c.y); y < to(c.y); y++)
            for (int x = from(c.x); x < to(c.x); x++)
                if (inside(x + 0.5, y + 0.5, c) || distanceToEdges(x + 0.5, y + 0.5, c) <= kEdge) {
                    const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                                            static_cast<std::size_t>(x)) *
                                           4;
                    std::fill_n(out.pixels.begin() + static_cast<std::ptrdiff_t>(at), 3, level);
                }
    }
    return out;
}

} // namespace lcd
