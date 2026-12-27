#include "content/crowd.hpp"

#include "content/marshal_stations.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "core/seeded_chance.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <tuple>
#include <utility>

namespace lcd {

namespace {

using Kind = Spectator::Kind;

/// How many seats, flashes and marshals a circuit has at most
constexpr std::size_t kMostSeats = 16000;
constexpr std::size_t kMostFlashes = 3000;
constexpr std::size_t kMostMarshals = 160;
/// One flash's place stands for several people
constexpr double kFlashesThere = 5.0;
/// So many triangles, or so much of their area (m²), are a crowd; less is a prop
constexpr std::size_t kCrowdTriangles = 1500;
constexpr double kCrowdArea = 150.0;
constexpr std::size_t kMarshalTriangles = 300;

/// Whites, darks, teams' colours, fans' bright ones
constexpr std::array<std::array<double, 3>, 16> kShirts{{{0.8, 0.8, 0.78},
                                                         {0.75, 0.74, 0.7},
                                                         {0.02, 0.02, 0.025},
                                                         {0.05, 0.05, 0.06},
                                                         {0.55, 0.02, 0.02},
                                                         {0.03, 0.08, 0.45},
                                                         {0.01, 0.02, 0.12},
                                                         {0.75, 0.5, 0.01},
                                                         {0.02, 0.3, 0.06},
                                                         {0.8, 0.22, 0.01},
                                                         {0.25, 0.25, 0.26},
                                                         {0.25, 0.5, 0.75},
                                                         {0.6, 0.12, 0.3},
                                                         {0.5, 0.5, 0.48},
                                                         {0.9, 0.86, 0.6},
                                                         {0.01, 0.25, 0.3}}};
constexpr std::array<double, 3> kMarshalOrange{0.85, 0.2, 0.012};

/// What a material's name says of what it is on
struct Named {
    bool standIn = false;
    bool crowd = false;
    /// People can sit on it
    bool seat = false;
    /// Its upright faces are the seats' backs
    bool backs = false;
    bool marshal = false;
    bool post = false;
};

Named named(const std::string& name) {
    static const auto made = [](const char* pattern) {
        return std::regex(pattern, std::regex::ECMAScript | std::regex::icase | std::regex::optimize);
    };
    static const std::regex crowd = made("crowd|people|spectat|public");
    static const std::regex seat =
        made("seat|grandst|gstand|tribun|bleach|woodstand|stair|pstand|stand_crowd|^stand[ab]$");
    static const std::regex noSeat = made(
        "canopy|roof|dach|frame|scaffold|banner|metal|conc|rail|marsh|food|trailer|windmill|alpha|fence|barr|"
        "light|sign|number|post|flare");
    static const std::regex marshal = made("marshall?s?$|marshal\\d|dmarshal|^marsh_(or|p)\\d|^workers?$");
    static const std::regex back = made("seat");
    Named out;
    out.standIn = name == "Stand_Crowd";
    out.crowd = !out.standIn && std::regex_search(name, crowd);
    out.seat =
        out.standIn || (!out.crowd && std::regex_search(name, seat) && !std::regex_search(name, noSeat));
    out.backs = std::regex_search(name, back);
    out.marshal = std::regex_search(name, marshal);
    out.post = !out.marshal && isMarshalPost(name);
    return out;
}

/// A number of things on average: its fraction is the chance of one more
double about(SeededChance& chance, double count) {
    const double whole = std::floor(count);
    return whole + (chance() < count - whole ? 1.0 : 0.0);
}

double areaOf(const std::vector<ModelPiece>& pieces) {
    double area = 0.0;
    for (const ModelPiece& piece : pieces)
        piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
            area += length(cross(b - a, c - a)) / 2.0;
        });
    return area;
}

/// Somewhere on a triangle
Vector3 anywhereOn(const Vector3& a, const Vector3& ab, const Vector3& ac, SeededChance& chance) {
    double u = chance();
    double v = chance();
    if (u + v > 1.0) {
        u = 1.0 - u;
        v = 1.0 - v;
    }
    return a + ab * u + ac * v;
}

/// Where someone may sit: at most one in each half metre
struct Seat {
    Vector3 place;
    /// Which way the seat's back faces, or the other way, along x and z
    std::optional<std::array<double, 2>> back;
};

class Seats {
public:
    void add(const Vector3& place, std::optional<std::array<double, 2>> back = std::nullopt) {
        const std::tuple cell(js::round(place.x / 0.5), js::round(place.y / 0.5), js::round(place.z / 0.5));
        if (taken_.insert(cell).second)
            found_.push_back({place, back});
    }
    const std::vector<Seat>& found() const { return found_; }

private:
    std::set<std::tuple<double, double, double>> taken_;
    std::vector<Seat> found_;
};

void findSeats(const ModelPiece& piece, bool backs, SeededChance& chance, Seats& seats) {
    const bool turned = piece.turned();
    piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
        const Vector3 ab = b - a;
        const Vector3 ac = c - a;
        const Vector3 n = cross(ab, ac);
        const double size = length(n);
        if (size < 1e-6)
            return;
        const double way = turned ? -1.0 : 1.0;
        const double ny = n.y / size * way;
        if (backs && std::abs(ny) < 0.25) {
            // Only its back was modelled: someone sits before it, at its foot
            const double foot = js::min(js::min(a.y, b.y), c.y);
            const double count = about(chance, size / 2.0 * 1.2);
            for (double i = 0.0; i < count; i++) {
                Vector3 place = anywhereOn(a, ab, ac, chance);
                place.y = foot;
                seats.add(place, std::array{n.x / size, n.z / size});
            }
            return;
        }
        if (ny < 0.8)
            return;
        const double area = size / 2.0;
        // A slope holds people whatever its size. Of what is level, steps and seats do, but not wide decks
        // and roofs.
        const bool raked = ny < 0.96;
        const double longest = js::max(js::max(length(ab), length(ac)), distance(c, b));
        if (!raked && area > 1.5 && 2.0 * area / longest > 1.6)
            return;
        // In rows across the slope, 0.8 m apart
        const double nx = n.x / size * way;
        const double nz = n.z / size * way;
        const double level = js::hypot(nx, nz);
        const double dx = level > 1e-4 ? nx / level : 0.0;
        const double dz = level > 1e-4 ? nz / level : 0.0;
        const double count = about(chance, area * 1.6);
        for (double i = 0.0; i < count; i++) {
            Vector3 place = anywhereOn(a, ab, ac, chance);
            if (raked && level > 1e-4) {
                const double down = place.x * dx + place.z * dz;
                const double shift = (js::round(down / 0.8 - 0.5) + 0.5) * 0.8 - down;
                place.x += dx * shift;
                place.z += dz * shift;
                place.y = a.y - (nx * (place.x - a.x) + nz * (place.z - a.z)) / ny;
            }
            seats.add(place);
        }
    });
}

/// The people, each with their chances drawn in the web's order
class Placer {
public:
    Placer(const Track& track, SeededChance& chance, Crowd& to) : track_(track), chance_(chance), to_(to) {}

    void add(Spectator person) {
        person.seed = chance_() * 100.0;
        person.size = 0.92 + chance_() * 0.16;
        to_.people.push_back(person);
    }
    void flash(const Vector3& place) {
        add({.place = place, .kind = Kind::Flash, .flashes = kFlashesThere, .shirt = kShirts[0]});
        flashes_++;
    }
    std::size_t flashes() const { return flashes_; }

    /// On the seats, or flashes there for a circuit's own crowd, which may be painted on them
    void fill(const std::vector<Seat>& seats) {
        std::vector<std::size_t> order(seats.size());
        for (std::size_t i = 0; i < order.size(); i++)
            order[i] = i;
        for (std::size_t i = order.size(); i-- > 1;)
            std::swap(order[i],
                      order[static_cast<std::size_t>(std::floor(chance_() * static_cast<double>(i + 1)))]);
        std::size_t sitting = 0;
        for (const std::size_t i : order) {
            if (sitting >= kMostSeats || flashes_ >= kMostFlashes / 2)
                break;
            Vector3 place = seats[i].place;
            Track::Projection beside = track_.project(place.x, place.z);
            double yaw = towards(beside, place);
            if (const auto& back = seats[i].back) {
                const double level = js::hypot((*back)[0], (*back)[1]);
                const double by = level != 0.0 ? level : 1.0;
                const double side = (*back)[0] * js::sin(yaw) + (*back)[1] * js::cos(yaw) >= 0.0 ? 1.0 : -1.0;
                place.x += (*back)[0] / by * side * 0.3;
                place.z += (*back)[1] / by * side * 0.3;
                beside = track_.project(place.x, place.z);
                yaw = towards(beside, place);
            }
            // Off the road, near enough to see it, and not on a roof high over it
            const double away = std::abs(beside.lateral);
            if (away < beside.sample.width / 2.0 + 2.5 || away > 320.0 ||
                place.y - beside.sample.position.y > 45.0)
                continue;
            if (to_.ownCrowd) {
                flash({place.x, place.y + 1.2, place.z});
                continue;
            }
            Spectator person{.place = place, .kind = Kind::Seated};
            person.shirt = kShirts[static_cast<std::size_t>(
                std::floor(chance_() * static_cast<double>(kShirts.size())))];
            person.yaw = yaw + (chance_() - 0.5) * 0.3;
            person.trousers = chance_();
            person.keep = chance_();
            add(person);
            sitting++;
        }
    }

    void marshal(double x, double y, double z, double yaw) {
        if (marshals_ >= kMostMarshals)
            return;
        add({.place = {x, y, z},
             .yaw = yaw,
             .kind = Kind::Marshal,
             .flashes = 0.0,
             .shirt = kMarshalOrange,
             .trousers = 2.0});
        marshals_++;
    }

private:
    static double towards(const Track::Projection& beside, const Vector3& from) {
        const Vector3& road = beside.sample.position;
        return js::atan2(road.x - from.x, road.z - from.z);
    }

    const Track& track_;
    SeededChance& chance_;
    Crowd& to_;
    std::size_t flashes_ = 0;
    std::size_t marshals_ = 0;
};

void flashFrom(const std::vector<ModelPiece>& crowd, SeededChance& chance, Placer& placer) {
    const double each = js::min(1.0 / 3.0, static_cast<double>(kMostFlashes) / js::max(areaOf(crowd), 1.0));
    for (const ModelPiece& piece : crowd)
        piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
            if (placer.flashes() >= kMostFlashes)
                return;
            const Vector3 ab = b - a;
            const Vector3 ac = c - a;
            const double count = about(chance, length(cross(ab, ac)) / 2.0 * each);
            for (double i = 0.0; i < count && placer.flashes() < kMostFlashes; i++)
                placer.flash(anywhereOn(a, ab, ac, chance));
        });
}

} // namespace

std::size_t Crowd::count(Kind kind) const {
    return static_cast<std::size_t>(std::ranges::count(people, kind, &Spectator::kind));
}

Crowd placeCrowd(const Model& model, const Track& track, Ground* ground, std::uint32_t seed) {
    std::vector<Named> names;
    for (const Material& material : model.materials)
        names.push_back(named(material.name));

    Crowd out;
    std::vector<ModelPiece> crowd;
    /// And whether its upright faces are the seats' backs
    std::vector<std::pair<ModelPiece, bool>> seated;
    std::vector<ModelPiece> posts;
    std::size_t people = 0;
    std::size_t marshals = 0;
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    tree.traverse([&](std::size_t at) {
        const ThreeObject& object = tree.objects[at];
        if (!object.mesh || !object.node)
            return;
        const Mesh& mesh = model.meshes[*object.mesh];
        const MeshPart& part = mesh.parts[object.part];
        const Named what = part.material ? names[*part.material] : Named{};
        const ModelPiece piece{&part, object.world, *object.node};
        // One that shares its node with others would take them along
        if (what.standIn && mesh.parts.size() == 1)
            out.standIns.push_back(piece.node);
        if (what.crowd) {
            people += piece.triangles();
            crowd.push_back(piece);
        }
        if (what.seat)
            seated.emplace_back(piece, what.backs);
        if (what.marshal)
            marshals += piece.triangles();
        if (what.post)
            posts.push_back(piece);
    });
    out.ownCrowd = people >= kCrowdTriangles || areaOf(crowd) >= kCrowdArea;
    out.ownMarshals = marshals >= kMarshalTriangles;

    SeededChance chance(seed);
    Placer placer(track, chance, out);
    Seats seats;
    for (const auto& [piece, backs] : seated)
        findSeats(piece, backs, chance, seats);
    placer.fill(seats.found());
    if (out.ownCrowd)
        flashFrom(crowd, chance, placer);
    if (out.ownMarshals)
        return out;
    if (!posts.empty()) {
        for (const MarshalStation& post : postsOf(posts, track)) {
            out.posts++;
            const double x = js::sin(post.yaw);
            const double z = js::cos(post.yaw);
            for (const double side : {-1.0, 1.0})
                placer.marshal(post.foot.x + x * 2.0 + z * side * 1.1, post.foot.y,
                               post.foot.z + z * 2.0 - x * side * 1.1,
                               post.yaw + side * 0.25);
        }
    } else if (ground != nullptr) {
        for (const MarshalStation& at : stationsAlong(track, *ground))
            placer.marshal(at.foot.x, at.foot.y, at.foot.z, at.yaw);
    }
    return out;
}

std::uint32_t crowdSeed(const std::string& trackId) {
    if (trackId.empty())
        return 0;
    return static_cast<std::uint32_t>(trackId.size()) * 7919U + static_cast<unsigned char>(trackId.front());
}

} // namespace lcd
