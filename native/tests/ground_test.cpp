#include "content/track_file.hpp"
#include "core/matrix.hpp"
#include "fingerprint.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/surface.hpp"
#include "sim/track.hpp"
#include "sim/track_ground.hpp"
#include "sim/walls.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

#include "ground_reference.inc"

using lcd::GroundPoint;
using lcd::Surface;
using lcd::Vector3;
using Results = std::vector<double>;

const std::filesystem::path kTestPadFile = LCD_REPOSITORY "/test-content/tracks/test_pad/track_data.json";
const std::filesystem::path kHillyFile = LCD_REPOSITORY "/native/tests/hilly_track.json";
/// Questions asked of each made-up circuit
constexpr std::uint32_t kAsked = 500;

// ---- The same inputs as in tools/ground-reference.ts. Statements take them in order: a function's arguments
// may come in any.

bool chance(Inputs& in, double share) {
    return in.within(0, 1) < share;
}
int count(Inputs& in, int low, int high) {
    return static_cast<int>(std::floor(in.within(low, high + 1)));
}

void addTraits(Results& out, const lcd::SurfaceTraits& t) {
    out.insert(out.end(), {t.grip, t.wetGrip, t.drag, t.bumpHeight, t.bumpLength, t.bumpRise, t.rumble,
                           t.onTrack ? 1.0 : 0.0, t.highest});
}
Results resultsOf(const lcd::SurfaceTable& table) {
    Results out;
    for (const lcd::SurfaceTraits& traits : table.kinds)
        addTraits(out, traits);
    return out;
}
Results resultsOf(bool found, const lcd::GroundHit& h) {
    if (!found)
        return {0.0};
    Results out{1.0, h.height, h.normal.x, h.normal.y, h.normal.z, static_cast<double>(h.surface), h.grip};
    addTraits(out, h.traits);
    out.push_back(static_cast<double>(h.layer));
    return out;
}

struct Shape {
    std::vector<Vector3> corners;
    std::vector<std::array<double, 2>> texture;
};

Shape field(Inputs& in, const Vector3& from, int columns, int rows, double size, double rough) {
    std::vector<double> heights;
    for (int i = 0; i < (columns + 1) * (rows + 1); i++)
        heights.push_back(from.y + in.within(-rough, rough));
    constexpr std::array<std::array<int, 2>, 6> square{{{0, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 1}, {1, 0}}};
    Shape out;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < columns; c++) {
            for (const auto& [dc, dr] : square) {
                out.corners.push_back({from.x + (c + dc) * size,
                                       heights[static_cast<std::size_t>((r + dr) * (columns + 1) + c + dc)],
                                       from.z + (r + dr) * size});
                out.texture.push_back({(c + dc) * 0.37, static_cast<double>(r + dr) / rows});
            }
        }
    }
    return out;
}

Shape heap(Inputs& in, const Vector3& from, int triangles, double size, double rough) {
    Shape out;
    for (int i = 0; i < triangles; i++) {
        const bool thin = chance(in, 0.1);
        for (int k = 0; k < 3; k++) {
            Vector3 corner;
            const std::size_t first = static_cast<std::size_t>(3 * i);
            corner.x = thin && k == 2 ? out.corners[first].x : from.x + in.within(0, size);
            corner.y = from.y + in.within(-rough, rough);
            corner.z = thin && k == 2 ? out.corners[first].z : from.z + in.within(0, size);
            out.corners.push_back(corner);
            const double along = in.within(-3, 3);
            out.texture.push_back({along, in.within(-0.2, 1.2)});
        }
    }
    return out;
}

Shape pile(Inputs& in, const Vector3& from, int triangles, double size) {
    Shape out;
    for (int i = 0; i < triangles; i++) {
        for (int k = 0; k < 3; k++) {
            out.corners.push_back({from.x + (k == 1 ? size : 0.0) + in.within(-1, 1),
                                   from.y + in.within(-0.03, 0.03),
                                   from.z + (k == 2 ? size : 0.0) + in.within(-1, 1)});
            out.texture.push_back({static_cast<double>(k), k / 2.0});
        }
    }
    return out;
}

/// Rounds the corners as a model's file does, then puts them in the world
std::vector<Vector3> placed(Inputs& in, const Shape& shape) {
    lcd::Matrix matrix = lcd::placement({}, {});
    if (chance(in, 0.5)) {
        const Vector3 position{in.within(-3, 3), in.within(-0.02, 0.02), in.within(-3, 3)};
        const lcd::Quaternion turn{in.within(-0.01, 0.01), in.within(-1, 1), in.within(-0.01, 0.01),
                                   in.within(0.1, 1)};
        const Vector3 scale{in.within(0.8, 1.2), in.within(0.9, 1.1), in.within(0.8, 1.2)};
        matrix = lcd::placement(position, lcd::normalized(turn), scale);
    }
    std::vector<Vector3> out;
    for (const Vector3& c : shape.corners)
        out.push_back(lcd::transformed(
            {static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.z)}, matrix));
    return out;
}

lcd::MeshGround ground(Inputs& in, std::uint32_t number) {
    std::vector<lcd::GroundLayer> layers;
    const int total = count(in, 3, 14);
    for (int i = 0; i < total; i++) {
        lcd::GroundLayer layer;
        layer.name = "layer " + std::to_string(i);
        layer.coarseRoad = i == 0 || chance(in, 0.1);
        const auto kind = static_cast<Surface>(count(in, 0, 6));
        const bool raised = kind == Surface::Kerb || kind == Surface::Sausage;
        if ((!layer.coarseRoad || chance(in, 0.3)) && chance(in, 0.95))
            layer.surface = kind;
        if (chance(in, 0.3))
            layer.grip = in.within(0.3, 1.1);
        if (chance(in, 0.3))
            layer.highest = in.within(0, 0.2);
        if (chance(in, 0.3))
            layer.textureLength = in.within(-1, 12);
        layer.overrides = chance(in, 0.12);
        layer.fallback = chance(in, 0.1);
        const double level = chance(in, 0.2) ? in.within(-3, 6) : count(in, -1, 1) * 0.02;
        Vector3 from;
        from.x = in.within(-30, 0);
        from.z = in.within(-30, 0);
        from.y = level + (raised ? in.within(-0.04, 0.2) : 0.0);
        const double rough = chance(in, 0.4)   ? 0.0
                             : chance(in, 0.2) ? in.within(0, 5)
                                               : in.within(0, raised ? 0.15 : 0.04);
        Shape shape;
        if (chance(in, 0.15)) {
            const int triangles = count(in, 8, 30);
            shape = pile(in, from, triangles, in.within(20, 40));
        } else if (chance(in, 0.7)) {
            const int columns = count(in, 2, 14);
            const int rows = count(in, 2, 14);
            const double size = chance(in, 0.2) ? in.within(0.1, 0.5) : in.within(2, 5);
            shape = field(in, from, columns, rows, size, rough);
        } else {
            const int triangles = count(in, 1, 80);
            shape = heap(in, from, triangles, in.within(2, 30), rough * 4);
        }
        if (chance(in, 0.85))
            for (const auto& [along, across] : shape.texture)
                layer.texture.push_back({static_cast<float>(along), static_cast<float>(across)});
        layer.corners = placed(in, shape);
        layers.push_back(std::move(layer));
    }
    lcd::SurfaceTable surfaces = lcd::kUsualSurfaces;
    if (number % 2 == 1) {
        surfaces[Surface::Kerb].bumpHeight = 0.016;
        surfaces[Surface::Kerb].bumpLength = 0.8;
        surfaces[Surface::Kerb].bumpRise = 0.8125;
        surfaces[Surface::Sausage].highest = 0.08;
    }
    return lcd::MeshGround(layers, surfaces, number % 3 == 0);
}

lcd::Walls barriers(Inputs& in) {
    std::vector<Vector3> corners;
    const auto add = [&](const Shape& shape) {
        const std::vector<Vector3> more = placed(in, shape);
        corners.insert(corners.end(), more.begin(), more.end());
    };
    for (int run = count(in, 3, 9); run > 0; run--) {
        Shape shape;
        double x = in.within(-9, 9);
        double z = in.within(-9, 9);
        double way = in.within(-3, 3);
        const double bend = chance(in, 0.6) ? 0.3 : 2.5;
        const double low = in.within(-1, 0.5);
        const double high = low + in.within(0.3, 2);
        for (int piece = count(in, 1, 14); piece > 0; piece--) {
            way += in.within(-bend, bend);
            const double size = chance(in, 0.1) ? in.within(0, 0.1) : in.within(0.3, 7);
            const double nextX = x + lcd::js::cos(way) * size;
            const double nextZ = z + lcd::js::sin(way) * size;
            for (const Vector3& c :
                 {Vector3{x, low, z}, Vector3{nextX, low, nextZ}, Vector3{nextX, high, nextZ},
                  Vector3{x, low, z}, Vector3{nextX, high, nextZ}, Vector3{x, high, z}})
                shape.corners.push_back(c);
            x = nextX;
            z = nextZ;
        }
        add(shape);
    }
    const int loose = count(in, 0, 5);
    add(heap(in, {-8, 0.5, -8}, loose, 16, 1));
    return lcd::Walls(corners);
}

/// Faces near a place, as `near` gives them
struct Near {
    std::array<const lcd::WallFace*, 256> faces;
    std::size_t size;

    Near(const lcd::Walls& walls, double x, double z, double radius, std::size_t room = 256)
        : size(walls.near({x, z}, radius, std::span(faces).first(room))) {}
    operator lcd::NearWalls() const { return std::span(faces).first(size); }
};

std::vector<lcd::OutlineEdge> outline(Inputs& in) {
    std::vector<GroundPoint> points(static_cast<std::size_t>(count(in, 3, 14)));
    for (GroundPoint& p : points)
        p = {in.within(-1.2, 1.2), in.within(-2.6, 2.6)};
    points.insert(points.end(), {{1, 2}, {-1, 2}, {1, -2}, {-1, -2}});
    std::vector<GroundPoint> corners;
    for (const std::size_t i : lcd::convexHull(points))
        corners.push_back(points[i]);
    std::vector<lcd::OutlineEdge> edges(corners.size());
    lcd::outlineEdges(corners, edges);
    return edges;
}

lcd::SurfaceTraits randomTraits(Inputs& in) {
    lcd::SurfaceTraits out;
    out.drag = in.around(0, 0.6);
    out.bumpHeight = in.around(-0.001, 0.02);
    out.bumpLength = in.around(-0.1, 3);
    out.bumpRise = chance(in, 0.5) ? 0.0 : in.around(0, 1);
    return out;
}

std::string readText(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

using Function = std::function<Results(Inputs&, std::uint32_t)>;

Function once(lcd::SurfaceTable table) {
    return [table](Inputs&, std::uint32_t i) { return i == 0 ? resultsOf(table) : Results{}; };
}

/// A made-up circuit or barriers, new after every `kAsked` questions
template <typename Made> struct Current {
    std::optional<Made> made;
    template <typename Make> Made& at(std::uint32_t i, Make make) {
        if (i % kAsked == 0)
            made.emplace(make());
        return *made;
    }
};

Function samplesGround(const std::filesystem::path& file) {
    struct Drive {
        explicit Drive(const std::filesystem::path& from) : track(lcd::loadTrack(from)), ground(track) {}
        lcd::Track track;
        lcd::TrackGround ground;
        double s = 0.0;
    };
    const auto drive = std::make_shared<Drive>(file);
    return [drive](Inputs& in, std::uint32_t i) {
        double& s = drive->s;
        s = i % 100 == 0 ? in.within(0, drive->track.length()) : s + in.within(0, 2);
        const lcd::TrackSample p = drive->track.sampleAt(s);
        const double lateral = in.within(-25, 25) * (i % 3 == 0 ? 1.0 : 0.4);
        lcd::GroundHit hit;
        const bool found =
            drive->ground.at({p.position.x + p.binormal.x * lateral, p.position.z + p.binormal.z * lateral},
                             p.position.y + in.within(-1, 6), hit);
        return resultsOf(found, hit);
    };
}

std::map<std::string, Function> functions() {
    std::string odd = readText(kHillyFile);
    const std::string before = "\"metadata\":{";
    const std::size_t about = odd.find(before);
    REQUIRE(about != std::string::npos);
    odd.insert(about + before.size(), std::string("\"surfaceTable\":") + kOddSurfaces + ",");

    const auto circuit = std::make_shared<Current<lcd::MeshGround>>();
    const auto walls = std::make_shared<Current<lcd::Walls>>();
    const auto groundAt = [circuit](Inputs& in, std::uint32_t i) -> lcd::MeshGround& {
        return circuit->at(i, [&] { return ground(in, i / kAsked); });
    };
    const auto wallsAt = [walls](Inputs& in, std::uint32_t i) -> lcd::Walls& {
        return walls->at(i, [&] { return barriers(in); });
    };

    return {
        {"usualSurfaces", once(lcd::kUsualSurfaces)},
        {"oddSurfaces", once(lcd::parseTrack(odd, "odd").surfaces)},
        {"testPadSurfaces", once(lcd::loadTrack(kTestPadFile).surfaces)},
        {"ploughDrag",
         [](Inputs& in, std::uint32_t) -> Results {
             const lcd::SurfaceTraits traits = randomTraits(in);
             const double load = in.around(-100, 9000);
             return {lcd::ploughDrag(traits, load, in.around(-1, 70))};
         }},
        {"kerbHeight",
         [](Inputs& in, std::uint32_t) -> Results { return {lcd::kerbHeight(in.around(-0.5, 1.6))}; }},
        {"bumpAt",
         [](Inputs& in, std::uint32_t) -> Results {
             const lcd::SurfaceTraits traits = randomTraits(in);
             const double along = in.around(-50, 6000);
             return {lcd::bumpAt(traits, along, in.around(0, 1))};
         }},

        {"meshGround",
         [=](Inputs& in, std::uint32_t i) {
             lcd::MeshGround& made = groundAt(in, i);
             const GroundPoint place{in.around(-35, 35), in.around(-35, 35)};
             lcd::GroundHit hit;
             const bool found = made.at(place, in.around(-2, 8), hit);
             return resultsOf(found, hit);
         }},
        {"meshGroundEach",
         [=](Inputs& in, std::uint32_t i) {
             lcd::MeshGround& made = groundAt(in, i);
             const GroundPoint middle{in.within(-30, 30), in.within(-30, 30)};
             const double spread = i % 2 == 0 ? 0.3 : 6.0;
             std::vector<GroundPoint> places(static_cast<std::size_t>(count(in, 0, 8)));
             const auto full = static_cast<std::size_t>(count(in, 0, static_cast<int>(places.size())));
             for (GroundPoint& p : places)
                 p = {middle.x + in.around(-spread, spread), middle.z + in.around(-spread, spread)};
             std::vector<lcd::GroundHit> hits(places.size());
             const unsigned found = made.atEach(places, in.within(-2, 8), hits, full);
             Results out{static_cast<double>(found)};
             for (std::size_t k = 0; k < places.size(); k++) {
                 if ((found >> k & 1u) == 0)
                     continue;
                 const Results more = k < full ? resultsOf(true, hits[k]) : Results{hits[k].height};
                 out.insert(out.end(), more.begin(), more.end());
             }
             return out;
         }},
        {"groundWithoutKerbs",
         [=](Inputs& in, std::uint32_t i) {
             lcd::MeshGround& made = groundAt(in, i);
             const GroundPoint place{in.within(-32, 32), in.within(-32, 32)};
             lcd::GroundHit hit;
             const bool found = made.withoutKerbs(place, in.within(-2, 8), hit);
             return resultsOf(found, hit);
         }},
        {"testPadGround", samplesGround(kTestPadFile)},
        {"hillyGround", samplesGround(kHillyFile)},

        {"wallFaces",
         [](Inputs& in, std::uint32_t i) {
             Results out;
             if (i % kAsked != 0)
                 return out;
             const lcd::Walls made = barriers(in);
             for (const lcd::WallFace& f : made.faces())
                 out.insert(out.end(), {f.ax, f.az, f.bx, f.bz, f.low, f.high});
             return out;
         }},
        {"nearWalls",
         [=](Inputs& in, std::uint32_t i) {
             const lcd::Walls& made = wallsAt(in, i);
             const double x = in.around(-25, 25);
             const double z = in.around(-25, 25);
             const Near near(made, x, z, in.around(0, 8), i % 4 == 0 ? 3 : 256);
             Results out{static_cast<double>(near.size)};
             for (const lcd::WallFace* const face : lcd::NearWalls(near))
                 out.push_back(static_cast<double>(face - made.faces().data()));
             return out;
         }},
        {"convexHull",
         [](Inputs& in, std::uint32_t) {
             std::vector<GroundPoint> points(static_cast<std::size_t>(count(in, 0, 12)));
             for (GroundPoint& p : points) {
                 p.x = count(in, -3, 3) * 0.5;
                 p.z = in.within(-1, 1) < 0 ? count(in, -3, 3) : in.within(-3, 3);
             }
             Results out;
             for (const std::size_t i : lcd::convexHull(points))
                 out.push_back(static_cast<double>(i));
             return out;
         }},
        {"outlineEdges",
         [](Inputs& in, std::uint32_t) {
             Results out;
             for (const lcd::OutlineEdge& e : outline(in))
                 out.insert(out.end(), {e.normal.x, e.normal.z, e.distance});
             return out;
         }},
        {"cornerContact",
         [=](Inputs& in, std::uint32_t i) -> Results {
             const lcd::Walls& made = wallsAt(in, i);
             lcd::CornerPath path;
             path.carCentre = {in.within(-10, 10), in.within(-10, 10)};
             const auto [x, z] = path.carCentre;
             path.corner.x = x + in.within(-2.5, 2.5);
             path.corner.z = z + in.within(-2.5, 2.5);
             path.corner.y = in.within(-1.5, 3);
             const double step = i % 2 == 0 ? 0.2 : 2.0;
             path.before = {path.corner.x + in.within(-step, step), path.corner.z + in.within(-step, step)};
             const lcd::WallHit hit = lcd::cornerContact(Near(made, x, z, 4), path, 0.3);
             return hit.depth == 0.0 ? Results{0.0} : Results{hit.depth, hit.normal.x, hit.normal.z};
         }},
        {"endInOutline",
         [=](Inputs& in, std::uint32_t i) -> Results {
             const lcd::Walls& made = wallsAt(in, i);
             const std::vector<lcd::OutlineEdge> edges = outline(in);
             lcd::Outline car;
             car.edges = edges;
             car.radius = i % 5 == 0 ? 1.5 : 3.0;
             car.centre = {in.within(-10, 10), in.within(-10, 10)};
             car.height = in.within(-1.5, 3);
             const lcd::WallEndHit hit =
                 lcd::endInOutline(Near(made, car.centre.x, car.centre.z, 4), car, 0.3);
             return hit.depth == 0.0
                        ? Results{0.0}
                        : Results{hit.depth, hit.normal.x, hit.normal.z, hit.place.x, hit.place.z};
         }},
        {"firstCrossing",
         [=](Inputs& in, std::uint32_t i) -> Results {
             const lcd::Walls& made = wallsAt(in, i);
             const GroundPoint from{in.within(-10, 10), in.within(-10, 10)};
             const GroundPoint to{from.x + in.within(-4, 4), from.z + in.within(-4, 4)};
             const double height = in.within(-1.5, 3);
             const auto crossing = lcd::firstCrossing(Near(made, from.x, from.z, 4), from, to, height, 0.3);
             if (!crossing)
                 return {-1.0};
             const auto& [depth, normal] = crossing->hit;
             return {crossing->share, depth, normal.x, normal.z};
         }},
    };
}

} // namespace

TEST_CASE("the ground and the barriers give the web version's results") {
    const std::map<std::string, Function> all = functions();
    REQUIRE(all.size() == std::size(kReferences));
    for (const Reference& reference : kReferences) {
        const std::string name = reference.name;
        CAPTURE(name);
        const Function& function = all.at(name);
        Inputs in;
        Fingerprint fingerprint;
        for (std::uint32_t i = 0; i < kReferenceCount; i++)
            for (const double result : function(in, i))
                fingerprint.add(result);
        CHECK(fingerprint.matches(reference));
    }
}

TEST_CASE("without ground or barriers there is nothing") {
    lcd::MeshGround empty({}, lcd::kUsualSurfaces);
    lcd::GroundHit hit{.height = -99.0};
    CHECK_FALSE(empty.at({0.5, 0.5}, 10.0, hit));
    CHECK(hit.height == -99.0);
    const lcd::Walls none(std::vector<Vector3>{});
    CHECK(Near(none, 0.0, 0.0, 10.0).size == 0);
    CHECK(lcd::convexHull({}).empty());
    lcd::outlineEdges({}, {});
}

TEST_CASE("ground that goes on forever is refused, and broken triangles are left out") {
    lcd::GroundLayer road;
    road.surface = Surface::Road;
    road.corners = {{0, 0, 0}, {0, 0, 1e9}, {1e9, 0, 0}};
    CHECK_THROWS_AS(lcd::MeshGround({road}, lcd::kUsualSurfaces), std::runtime_error);

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    road.corners = {{0, 1, 0}, {0, 1, 9}, {9, 1, 0},   {0, nan, 0}, {0, 0, 9},
                    {9, 0, 0}, {0, 2, 0}, {0, 2, inf}, {9, 2, 0}};
    lcd::MeshGround ground({road}, lcd::kUsualSurfaces);
    lcd::GroundHit hit;
    REQUIRE(ground.at({1, 1}, 10.0, hit));
    CHECK(hit.height == 1.0);
    CHECK(ground.layerName(hit.layer).empty());

    const std::vector<Vector3> walls = {{0, 0, 0}, {nan, 0, 9}, {0, 1, 0},   {0, 0, 0}, {5, 0, 0},
                                        {5, 1, 0}, {0, 0, 0},   {inf, 0, 9}, {0, 1, 0}};
    CHECK(lcd::Walls(walls).faces().size() == 1);
}

TEST_CASE("more places than can share a pass are still all answered") {
    lcd::GroundLayer road;
    road.surface = Surface::Road;
    road.corners = {{0, 1, 0}, {0, 1, 40}, {40, 1, 0}};
    lcd::MeshGround ground({road}, lcd::kUsualSurfaces);
    const std::vector<GroundPoint> places(12, {2.0, 2.0});
    std::vector<lcd::GroundHit> hits(places.size());
    CHECK(ground.atEach(places, 10.0, hits, places.size()) == 0xfffu);
    CHECK(hits.back().height == 1.0);
}

TEST_CASE("flat ground is everywhere, but not over the place asked from") {
    lcd::FlatGround flat(2.0, Surface::Grass);
    lcd::GroundHit hit;
    REQUIRE(flat.at({1e6, -1e6}, 2.0, hit));
    CHECK(hit.height == 2.0);
    CHECK(hit.normal == Vector3{0.0, 1.0, 0.0});
    CHECK(hit.grip == 0.6);
    CHECK(hit.traits == lcd::kUsualSurfaces[Surface::Grass]);
    CHECK_FALSE(flat.at({0.0, 0.0}, 1.9, hit));
}
