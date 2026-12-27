#include "render/start_lamps_look.hpp"

#include "core/jsmath.hpp"
#include "core/matrix.hpp"

#include <cctype>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>

namespace lcd {

namespace {

// Before the first car's place, or where the line itself is before it (m)
constexpr double kBeforePole = 26.0;
constexpr double kAlong = 14.0;
/// Of ours in the air: over the road, right of its middle, before their board, and one from another (m)
constexpr double kHigh = 5.75;
constexpr double kRight = 2.2;
constexpr double kBoard = 0.3;
constexpr double kApart = 0.59;
/// Each a disc (m)
constexpr double kRadius = 0.17;
constexpr double kFront = 0.05 + 0.06;
constexpr int kSides = 16;
/// The circuit's own light up a little before their glass (m)
constexpr double kNearer = 0.02;

using Colour = std::array<float, 3>;

float linear(double sRgb) {
    const double c = sRgb / 255.0;
    return static_cast<float>(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
}

Colour lit(double r, double g, double b, float strength) {
    return {linear(r) * strength, linear(g) * strength, linear(b) * strength};
}

// 0xff1a0a, 0x22c55e and, of one of ours that is dark, 0x1a0505
const Colour kRed = lit(0xff, 0x1a, 0x0a, 3.2F);
const Colour kGreen = lit(0x22, 0xc5, 0x5e, 2.4F);
const Colour kDark = lit(0x1a, 0x05, 0x05, 1.0F);

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

/// Which of the five a circuit's node is, by Assetto Corsa's names
std::optional<std::size_t> redLamp(const std::string& name) {
    constexpr std::string_view kSemaphore = "ac_semaphore_red";
    constexpr std::string_view kStart = "ks_start_light_";
    const auto digit = [](std::string_view text, char from, char to) -> std::optional<std::size_t> {
        if (text.size() != 1 || text[0] < from || text[0] > to)
            return {};
        return static_cast<std::size_t>(text[0] - from);
    };
    if (name.starts_with(kSemaphore)) {
        std::string_view rest = std::string_view(name).substr(kSemaphore.size());
        if (rest.size() == 2 && rest[0] == '0')
            rest.remove_prefix(1);
        return digit(rest, '1', '5');
    }
    if (name.starts_with(kStart))
        return digit(std::string_view(name).substr(kStart.size()), '0', '4');
    return {};
}

double startOf(const Track& track) {
    const auto& grid = track.data().grid;
    if (!grid.empty() && grid[0].s > 0.0 && grid[0].s < track.length() * 0.5)
        return std::fmod(grid[0].s + kBeforePole, track.length());
    return kAlong;
}

std::array<float, 3> single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

} // namespace

StartLamps::StartLamps(const Track& track, const Model* circuit) {
    const TrackSample at = track.sampleAt(startOf(track));
    onGantry_ = circuit == nullptr;
    hang(at.position + at.normal * kHigh + at.binormal * kRight, kBoard, kApart, at);
    if (circuit == nullptr)
        return;

    const std::vector<Matrix> places = circuit->worldMatrices();
    // Each corner of what hangs from a node
    const auto corners = [&](std::size_t node, const auto& use) {
        const Node& it = circuit->nodes[node];
        if (!it.mesh)
            return;
        for (const MeshPart& part : circuit->meshes[*it.mesh].parts)
            for (const std::uint32_t i : part.indices) {
                const auto& p = part.vertices[i].position;
                use(transformed({p[0], p[1], p[2]}, places[node]));
            }
    };
    std::array<std::vector<Corners>, 5> own;
    std::optional<std::size_t> gantry;
    double least = 0.0;
    for (std::size_t i = 0; i < circuit->nodes.size(); i++) {
        const Node& node = circuit->nodes[i];
        if (node.name == "Prop_StartLights_0") {
            gantry = i;
            least = 0.0;
        } else if (node.name == "startlight_SUB1" && !gantry) {
            gantry = i;
            least = 0.28;
        }
        const std::string name = lower(node.name);
        const auto lamp = redLamp(name);
        if (!lamp && !name.starts_with("ac_semaphore_green"))
            continue;
        std::vector<Corners>& into = lamp ? own[*lamp] : green_;
        Corners piece{};
        std::size_t n = 0;
        corners(i, [&](const Vector3& p) {
            piece[n++] = single(p - at.tangent * kNearer);
            if (n < 3)
                return;
            piece[3] = piece[2];
            into.push_back(piece);
            n = 0;
        });
        own_ = own_ || (lamp && !into.empty());
    }
    if (gantry) {
        // How far it reaches along the road and across it, and the box around it
        constexpr double kNone = std::numeric_limits<double>::infinity();
        std::array<double, 2> along{kNone, -kNone};
        std::array<double, 2> across{kNone, -kNone};
        Vector3 low{kNone, kNone, kNone};
        Vector3 high{-kNone, -kNone, -kNone};
        const auto reach = [&](const auto& self, std::size_t node) -> void {
            corners(node, [&](const Vector3& p) {
                const double f = dot(p, at.tangent);
                const double r = dot(p, at.binormal);
                along = {js::min(along[0], f), js::max(along[1], f)};
                across = {js::min(across[0], r), js::max(across[1], r)};
                low = {js::min(low.x, p.x), js::min(low.y, p.y), js::min(low.z, p.z)};
                high = {js::max(high.x, p.x), js::max(high.y, p.y), js::max(high.z, p.z)};
            });
            for (const std::size_t child : circuit->nodes[node].children)
                self(self, child);
        };
        reach(reach, *gantry);
        if (along[0] <= along[1]) {
            // On the first red row of its columns of amber, green, red and red
            Vector3 middle = (low + high) * 0.5;
            middle.y -= (high.y - low.y) * 0.125;
            hang(middle, (along[1] - along[0]) * 0.5, js::max(least, (across[1] - across[0]) / 5.0), at);
            onGantry_ = true;
            own_ = false;
        }
    }
    if (own_)
        lamps_ = std::move(own);
}

void StartLamps::hang(const Vector3& middle, double inFront, double apart, const TrackSample& at) {
    const Vector3 face = middle - at.tangent * (inFront + kFront);
    const Vector3 up = cross(at.binormal, at.tangent);
    for (std::size_t lamp = 0; lamp < lamps_.size(); lamp++) {
        const Vector3 centre = face + at.binormal * ((static_cast<double>(lamp) - 2.0) * apart);
        const auto rim = [&](int i) {
            const double angle = i * 2.0 * std::numbers::pi / kSides;
            return single(centre + at.binormal * (kRadius * std::sin(angle)) +
                          up * (kRadius * std::cos(angle)));
        };
        lamps_[lamp].clear();
        // Slices from side to side
        for (int i = 0; i < kSides / 2; i++)
            lamps_[lamp].push_back({rim(i), rim(kSides - i), rim(i + 1), rim(kSides - i - 1)});
    }
}

void StartLamps::add(std::vector<LinePiece>& out, std::optional<int> red) const {
    const auto show = [&out](const std::vector<Corners>& pieces, const Colour& colour) {
        for (const Corners& corners : pieces)
            out.push_back({corners, {colour[0], colour[1], colour[2], 1.0F}});
    };
    if (!red) {
        show(green_, kGreen);
        if (!own_ && onGantry_)
            for (const auto& lamp : lamps_)
                show(lamp, kGreen);
        return;
    }
    for (std::size_t i = 0; i < lamps_.size(); i++)
        if (static_cast<int>(i) < *red)
            show(lamps_[i], kRed);
        else if (!own_)
            show(lamps_[i], kDark);
}

} // namespace lcd
