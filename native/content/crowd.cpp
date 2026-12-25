#include "content/crowd.hpp"

#include "content/three_tree.hpp"
#include "core/jsmath.hpp"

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
    static const std::regex post =
        made("marshal.?(post|hut|box|orange)|marshbox|^marshh$|^marsh stand$|marshalhutt|v\\d+b_marshal");
    static const std::regex back = made("seat");
    Named out;
    out.standIn = name == "Stand_Crowd";
    out.crowd = !out.standIn && std::regex_search(name, crowd);
    out.seat =
        out.standIn || (!out.crowd && std::regex_search(name, seat) && !std::regex_search(name, noSeat));
    out.backs = std::regex_search(name, back);
    out.marshal = std::regex_search(name, marshal);
    out.post = !out.marshal && std::regex_search(name, post);
    return out;
}

/// The web's `mulberry32`
class Chance {
public:
    explicit Chance(std::uint32_t seed) : state_(seed) {}

    double operator()() {
        state_ += 0x6d2b79f5U;
        std::uint32_t t = state_;
        t = (t ^ (t >> 15U)) * (t | 1U);
        t ^= t + (t ^ (t >> 7U)) * (t | 61U);
        return static_cast<double>(t ^ (t >> 14U)) / 4294967296.0;
    }

    /// A number of things on average: its fraction is the chance of one more
    double about(double count) {
        const double whole = std::floor(count);
        return whole + ((*this)() < count - whole ? 1.0 : 0.0);
    }

private:
    std::uint32_t state_;
};

/// One material's triangles of a node, in the world
struct Piece {
    const MeshPart* part;
    Matrix world;
    std::size_t node;
    bool backs;

    /// Whether it is drawn as in a mirror
    bool turned() const { return dot(column(world, 0), cross(column(world, 1), column(world, 2))) < 0.0; }
    std::size_t triangles() const { return part->indices.size() / 3; }

    template <typename Visit> void each(Visit visit) const {
        const auto corner = [&](std::size_t i) {
            const std::array<float, 3>& p = part->vertices[part->indices[i]].position;
            return transformed({p[0], p[1], p[2]}, world);
        };
        for (std::size_t t = 0; t < triangles(); t++) {
            const Vector3 a = corner(3 * t);
            const Vector3 b = corner(3 * t + 1);
            visit(a, b, corner(3 * t + 2));
        }
    }
};

double areaOf(const std::vector<Piece>& pieces) {
    double area = 0.0;
    for (const Piece& piece : pieces)
        piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
            area += length(cross(b - a, c - a)) / 2.0;
        });
    return area;
}

/// Somewhere on a triangle
Vector3 anywhereOn(const Vector3& a, const Vector3& ab, const Vector3& ac, Chance& chance) {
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

void findSeats(const Piece& piece, Chance& chance, Seats& seats) {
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
        if (piece.backs && std::abs(ny) < 0.25) {
            // Only its back was modelled: someone sits before it, at its foot
            const double foot = js::min(js::min(a.y, b.y), c.y);
            const double count = chance.about(size / 2.0 * 1.2);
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
        const double count = chance.about(area * 1.6);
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

/// Where a marshal post stands, or a marshal
struct Station {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double yaw = 0.0;
};

/// The posts' triangles put together into posts: those in squares of 6 m that touch (the web's
/// `postsFromMeshes`)
std::vector<Station> postsOf(const std::vector<Piece>& pieces, const Track& track) {
    using Square = std::pair<double, double>;
    struct Heap {
        double x = 0.0;
        double z = 0.0;
        double count = 0.0;
        double lowest = std::numeric_limits<double>::infinity();
        bool seen = false;
    };
    std::map<Square, Heap> heaps;
    std::vector<Square> order;
    for (const Piece& piece : pieces)
        piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
            const double x = (a.x + b.x + c.x) / 3.0;
            const double z = (a.z + b.z + c.z) / 3.0;
            const Square square(std::floor(x / 6.0), std::floor(z / 6.0));
            const auto [at, isNew] = heaps.try_emplace(square);
            if (isNew)
                order.push_back(square);
            Heap& heap = at->second;
            heap.x += x;
            heap.z += z;
            heap.count++;
            heap.lowest = js::min(heap.lowest, js::min(js::min(a.y, b.y), c.y));
        });
    std::vector<Station> out;
    for (const Square& first : order) {
        if (heaps[first].seen)
            continue;
        heaps[first].seen = true;
        std::vector<Square> next{first};
        Heap post;
        while (!next.empty()) {
            const Square square = next.back();
            next.pop_back();
            const Heap& heap = heaps[square];
            post.x += heap.x;
            post.z += heap.z;
            post.count += heap.count;
            post.lowest = js::min(post.lowest, heap.lowest);
            for (double dx = -1.0; dx <= 1.0; dx++)
                for (double dz = -1.0; dz <= 1.0; dz++) {
                    const Square beside(square.first + dx, square.second + dz);
                    if (const auto at = heaps.find(beside); at != heaps.end() && !at->second.seen) {
                        at->second.seen = true;
                        next.push_back(beside);
                    }
                }
        }
        Station station{.x = post.x / post.count, .y = post.lowest, .z = post.z / post.count};
        const Track::Projection beside = track.project(station.x, station.z);
        const Vector3& road = beside.sample.position;
        station.yaw = js::atan2(road.x - station.x, road.z - station.z);
        if (std::abs(beside.lateral) <= 120.0)
            out.push_back(station);
    }
    return out;
}

/// Along a lap without posts: on both sides in turn, behind the barrier or the run-off
std::vector<Station> stationsAlong(const Track& track, Ground& ground) {
    std::vector<Station> out;
    const double step = js::max(250.0, track.length() / 24.0);
    double side = 1.0;
    for (double s = step * 0.5; s < track.length(); s += step, side = -side) {
        const TrackSample sample = track.sampleAt(s);
        const double away = sample.width / 2.0 + (side > 0.0 ? sample.wall.right : sample.wall.left) + 2.5;
        const double x = sample.position.x + sample.binormal.x * away * side;
        const double z = sample.position.z + sample.binormal.z * away * side;
        GroundHit hit;
        if (!ground.at({x, z}, sample.position.y + 6.0, hit) || hit.surface == Surface::Road)
            continue;
        out.push_back({x, hit.height, z, js::atan2(sample.position.x - x, sample.position.z - z)});
    }
    return out;
}

/// The people, each with their chances drawn in the web's order
class Placer {
public:
    Placer(const Track& track, Chance& chance, Crowd& to) : track_(track), chance_(chance), to_(to) {}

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
    Chance& chance_;
    Crowd& to_;
    std::size_t flashes_ = 0;
    std::size_t marshals_ = 0;
};

void flashFrom(const std::vector<Piece>& crowd, Chance& chance, Placer& placer) {
    const double each = js::min(1.0 / 3.0, static_cast<double>(kMostFlashes) / js::max(areaOf(crowd), 1.0));
    for (const Piece& piece : crowd)
        piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
            if (placer.flashes() >= kMostFlashes)
                return;
            const Vector3 ab = b - a;
            const Vector3 ac = c - a;
            const double count = chance.about(length(cross(ab, ac)) / 2.0 * each);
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
    std::vector<Piece> crowd;
    std::vector<Piece> seated;
    std::vector<Piece> posts;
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
        const Piece piece{&part, object.world, *object.node, what.backs};
        // One that shares its node with others would take them along
        if (what.standIn && mesh.parts.size() == 1)
            out.standIns.push_back(piece.node);
        if (what.crowd) {
            people += piece.triangles();
            crowd.push_back(piece);
        }
        if (what.seat)
            seated.push_back(piece);
        if (what.marshal)
            marshals += piece.triangles();
        if (what.post)
            posts.push_back(piece);
    });
    out.ownCrowd = people >= kCrowdTriangles || areaOf(crowd) >= kCrowdArea;
    out.ownMarshals = marshals >= kMarshalTriangles;

    Chance chance(seed);
    Placer placer(track, chance, out);
    Seats seats;
    for (const Piece& piece : seated)
        findSeats(piece, chance, seats);
    placer.fill(seats.found());
    if (out.ownCrowd)
        flashFrom(crowd, chance, placer);
    if (out.ownMarshals)
        return out;
    if (!posts.empty()) {
        for (const Station& post : postsOf(posts, track)) {
            out.posts++;
            const double x = js::sin(post.yaw);
            const double z = js::cos(post.yaw);
            for (const double side : {-1.0, 1.0})
                placer.marshal(post.x + x * 2.0 + z * side * 1.1, post.y, post.z + z * 2.0 - x * side * 1.1,
                               post.yaw + side * 0.25);
        }
    } else if (ground != nullptr) {
        for (const Station& at : stationsAlong(track, *ground))
            placer.marshal(at.x, at.y, at.z, at.yaw);
    }
    return out;
}

std::uint32_t crowdSeed(const std::string& trackId) {
    if (trackId.empty())
        return 0;
    return static_cast<std::uint32_t>(trackId.size()) * 7919U + static_cast<unsigned char>(trackId.front());
}

} // namespace lcd
