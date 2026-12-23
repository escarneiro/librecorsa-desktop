// A tool, not a check: a survey of a circuit of one's own as the program loads it (the model's ground and walls, the
// pit road, the drawn road laid on that ground), for the faults a car finds off the racing line. Does nothing unless
// given a circuit.
//
//   LCD_SURVEY_CIRCUIT=<package>/<layout>/track_data.json lcd_content_tests -tc="survey probe"
//
// Every LCD_SURVEY_STEP m (default 2) along the lap, out from the centre each side every 0.5 m to the first wall a car
// would meet (at most LCD_SURVEY_REACH m, default 40):
//   SUNK   the drawn ground stands over the ground the car drives on (the car sinks into it)
//   GHOST  something drawn stands over half a metre high where no wall is within 1 m (a car drives through it)
//   FLOAT  the ground the car drives on stands over the drawn ground (it hovers)
//   STEP   the ground jumps between two points 0.5 m apart, with no wall between
//   HOLE   no ground at all
// by more than LCD_SURVEY_GAP m (default 0.12; a step 0.25). Then
//   UNSEEN a wall face whose middle, 0.5 m up, has nothing drawn within 0.75 m (worst: how far), within reach
// and, unless LCD_SURVEY_DRIVE=0, the Scirocco driven every LCD_SURVEY_EVERY m (default 30) for 2.5 s at 14 m/s along
// lines from 1 m inside the road's edge out to 2.5 m short of the walls found there, steering to hold its line:
//   UNSEEN WALL   it met a wall with nothing drawn by it
//   WALL ON ROAD  it met a wall standing on road or kerb, 0.3 m or more inside the edge
//   JOLT   its body was thrown up or down harder than 3 g
//   AIR    no wheel touched the ground for over 0.15 s
//   STUCK  it fell under 3 m/s without meeting a wall
// Faults next to each other along the lap are told as one, with its worst. LCD_SURVEY_ONLY=<kinds> (e.g. "SUNK,WALL")
// keeps those; LCD_SURVEY_FROM/TO (m) a stretch of the lap; LCD_SURVEY_CSV=<file> every fault, one a line.
#include "content/car_file.hpp"
#include "content/model.hpp"
#include "content/pit_road.hpp"
#include "content/circuit_walls.hpp"
#include "content/three_tree.hpp"
#include "content/track_file.hpp"
#include "content/visual_road.hpp"
#include "core/matrix.hpp"
#include "sim/driven_car.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

double setting(const char* name, double fallback) {
    const char* given = std::getenv(name);
    return given ? std::atof(given) : fallback;
}

/// The drawn model's triangles under Track_Model, in the world, on a 4 m grid
class Drawn {
public:
    struct Tri {
        lcd::Vector3 a, b, c;
        bool up;
        std::string mesh;
    };

    explicit Drawn(const lcd::Model& model) {
        const lcd::ThreeTree tree = lcd::threeTree(model, "CircuitTrack");
        tree.traverse([&](std::size_t top) {
            if (tree.objects[top].name != "Track_Model")
                return;
            tree.traverse(top, [&](std::size_t o) {
                const lcd::ThreeObject& object = tree.objects[o];
                if (!object.mesh)
                    return;
                const lcd::MeshPart& part = model.meshes[*object.mesh].parts[object.part];
                const std::string material = part.material ? model.materials[*part.material].name : "";
                for (std::size_t t = 0; t + 2 < part.indices.size(); t += 3) {
                    lcd::Vector3 p[3];
                    for (std::size_t k = 0; k < 3; k++) {
                        const auto& v = part.vertices[part.indices[t + k]].position;
                        p[k] = lcd::transformed({v[0], v[1], v[2]}, object.world);
                    }
                    const double ex = p[1].x - p[0].x, ey = p[1].y - p[0].y, ez = p[1].z - p[0].z;
                    const double fx = p[2].x - p[0].x, fy = p[2].y - p[0].y, fz = p[2].z - p[0].z;
                    const double nx = ey * fz - ez * fy, ny = ez * fx - ex * fz, nz = ex * fy - ey * fx;
                    const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len < 1e-9)
                        continue;
                    tris_.push_back({p[0], p[1], p[2], std::abs(ny) / len > 0.7, object.name + "/" + material});
                }
            });
        });
        for (std::size_t i = 0; i < tris_.size(); i++) {
            const Tri& t = tris_[i];
            const long x0 = cell(std::min({t.a.x, t.b.x, t.c.x})), x1 = cell(std::max({t.a.x, t.b.x, t.c.x}));
            const long z0 = cell(std::min({t.a.z, t.b.z, t.c.z})), z1 = cell(std::max({t.a.z, t.b.z, t.c.z}));
            if (x1 - x0 > 50 || z1 - z0 > 50)
                continue;
            for (long x = x0; x <= x1; x++)
                for (long z = z0; z <= z1; z++)
                    cells_[{x, z}].push_back(i);
        }
    }

    /// The highest upward drawn surface within 1 m of `near` at (x, z), NaN for none
    double groundAt(double x, double z, double near, std::string* what = nullptr) const {
        double best = NAN;
        const auto found = cells_.find({cell(x), cell(z)});
        if (found == cells_.end())
            return best;
        for (const std::size_t i : found->second) {
            const Tri& t = tris_[i];
            if (!t.up)
                continue;
            const double d = (t.b.x - t.a.x) * (t.c.z - t.a.z) - (t.c.x - t.a.x) * (t.b.z - t.a.z);
            if (std::abs(d) < 1e-12)
                continue;
            const double u = ((x - t.a.x) * (t.c.z - t.a.z) - (t.c.x - t.a.x) * (z - t.a.z)) / d;
            const double w = ((t.b.x - t.a.x) * (z - t.a.z) - (x - t.a.x) * (t.b.z - t.a.z)) / d;
            if (u < 0 || w < 0 || u + w > 1)
                continue;
            const double y = t.a.y + u * (t.b.y - t.a.y) + w * (t.c.y - t.a.y);
            if (std::abs(y - near) > 1.0)
                continue;
            if (std::isnan(best) || y > best) {
                best = y;
                if (what)
                    *what = t.mesh;
            }
        }
        return best;
    }

    /// How far the nearest drawn triangle is from p, at most `most`
    double nearest(const lcd::Vector3& p, double most) const {
        double best = most * most;
        const long cx = cell(p.x), cz = cell(p.z);
        const long n = static_cast<long>(std::ceil(most / 4.0));
        for (long x = cx - n; x <= cx + n; x++)
            for (long z = cz - n; z <= cz + n; z++) {
                const auto found = cells_.find({x, z});
                if (found == cells_.end())
                    continue;
                for (const std::size_t i : found->second)
                    best = std::min(best, distance2(p, tris_[i]));
            }
        return std::sqrt(best);
    }

private:
    static long cell(double v) { return std::lround(std::floor(v / 4.0)); }

    /// Squared distance from p to the triangle (Ericson's closest point)
    static double distance2(const lcd::Vector3& p, const Tri& t) {
        const auto sub = [](const lcd::Vector3& u, const lcd::Vector3& v) { return lcd::Vector3{u.x - v.x, u.y - v.y, u.z - v.z}; };
        const auto dot = [](const lcd::Vector3& u, const lcd::Vector3& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };
        const lcd::Vector3 ab = sub(t.b, t.a), ac = sub(t.c, t.a), ap = sub(p, t.a);
        lcd::Vector3 q;
        const double d1 = dot(ab, ap), d2 = dot(ac, ap);
        const lcd::Vector3 bp = sub(p, t.b), cp = sub(p, t.c);
        const double d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
        const double vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
        const auto along = [](const lcd::Vector3& o, const lcd::Vector3& e, double k) {
            return lcd::Vector3{o.x + e.x * k, o.y + e.y * k, o.z + e.z * k};
        };
        if (d1 <= 0 && d2 <= 0)
            q = t.a;
        else if (d3 >= 0 && d4 <= d3)
            q = t.b;
        else if (d6 >= 0 && d5 <= d6)
            q = t.c;
        else if (vc <= 0 && d1 >= 0 && d3 <= 0)
            q = along(t.a, ab, d1 / (d1 - d3));
        else if (vb <= 0 && d2 >= 0 && d6 <= 0)
            q = along(t.a, ac, d2 / (d2 - d6));
        else if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
            q = along(t.b, sub(t.c, t.b), (d4 - d3) / ((d4 - d3) + (d5 - d6)));
        else {
            const double den = 1.0 / (va + vb + vc);
            const double v = vb * den, w = vc * den;
            q = {t.a.x + ab.x * v + ac.x * w, t.a.y + ab.y * v + ac.y * w, t.a.z + ab.z * v + ac.z * w};
        }
        const lcd::Vector3 d = sub(p, q);
        return dot(d, d);
    }

    std::vector<Tri> tris_;
    std::map<std::pair<long, long>, std::vector<std::size_t>> cells_;
};

struct Fault {
    std::string kind;
    double s, lateral, size;
    std::string what;
};

/// Whether the segment (a, b) crosses a wall face standing over `ground`
bool crossesWall(const lcd::Walls& walls, double ax, double az, double bx, double bz, double ground) {
    std::array<const lcd::WallFace*, 64> near{};
    const std::size_t n = walls.near({(ax + bx) / 2, (az + bz) / 2}, 2.0, near);
    for (std::size_t i = 0; i < n; i++) {
        const lcd::WallFace& f = *near[i];
        if (f.low > ground + 1.0 || f.high < ground + 0.2)
            continue;
        const double d = (bx - ax) * (f.bz - f.az) - (bz - az) * (f.bx - f.ax);
        if (std::abs(d) < 1e-12)
            continue;
        const double t = ((f.ax - ax) * (f.bz - f.az) - (f.az - az) * (f.bx - f.ax)) / d;
        const double u = ((f.ax - ax) * (bz - az) - (f.az - az) * (bx - ax)) / d;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1)
            return true;
    }
    return false;
}

/// How far the face's middle, 0.5 m over the ground, is from anything drawn (at most 10 m)
double unseenBy(const lcd::WallFace& f, const Drawn& drawn, lcd::MeshGround& ground) {
    const double x = (f.ax + f.bx) / 2, z = (f.az + f.bz) / 2;
    lcd::GroundHit hit;
    const double foot = ground.at({x, z}, f.high, hit) ? std::max<double>(hit.height, f.low) : f.low;
    return drawn.nearest({x, foot + 0.5, z}, 10.0);
}

} // namespace

TEST_CASE("survey probe") {
    const char* circuit = std::getenv("LCD_SURVEY_CIRCUIT");
    if (!circuit)
        return;
    const double step = setting("LCD_SURVEY_STEP", 2.0);
    const double reach = setting("LCD_SURVEY_REACH", 40.0);
    const double gap = setting("LCD_SURVEY_GAP", 0.12);
    const double stepGap = 0.25;
    const lcd::Track track(lcd::loadTrack(circuit));
    REQUIRE(track.data().mesh.has_value());
    const double from = setting("LCD_SURVEY_FROM", 0.0);
    const double to = setting("LCD_SURVEY_TO", track.length());
    lcd::Model model =
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url);
    // As loadTrackScene: the colliders (pit road too) from the model as modelled, then the drawn road laid on them
    const lcd::CircuitColliders colliders = lcd::circuitColliders(model, track);
    REQUIRE(colliders.ground);
    if (track.data().mesh->conformSurfaces)
        lcd::fitVisualRoad(model, *colliders.ground, track.data().mesh->roadMaterials);
    const Drawn drawn(model);
    lcd::MeshGround& ground = *colliders.ground;
    const lcd::Walls& walls = *colliders.walls;

    std::vector<Fault> faults;
    // How far out each side a car can go, every `step` m: the first wall met, or `reach`
    std::map<long, std::array<double, 2>> outTo;
    for (double s = from; s < to; s += step) {
        const lcd::TrackSample q = track.sampleAt(s);
        std::array<double, 2> out{reach, reach};
        for (int side = 0; side < 2; side++) {
            const double sign = side == 0 ? -1.0 : 1.0;
            double prevY = q.position.y, prevX = q.position.x, prevZ = q.position.z;
            bool had = true;
            for (double l = 0.5; l <= reach; l += 0.5) {
                const double x = q.position.x + q.binormal.x * sign * l;
                const double z = q.position.z + q.binormal.z * sign * l;
                if (crossesWall(walls, prevX, prevZ, x, z, prevY)) {
                    out[static_cast<std::size_t>(side)] = l - 0.5;
                    break;
                }
                lcd::GroundHit hit;
                if (!ground.at({x, z}, prevY + 1.5, hit)) {
                    if (had)
                        faults.push_back({"HOLE", s, sign * l, 0, ""});
                    had = false;
                    prevX = x, prevZ = z;
                    continue;
                }
                const double y = hit.height;
                const std::string layer(ground.layerName(hit.layer));
                if (had && std::abs(y - prevY) > stepGap)
                    faults.push_back({"STEP", s, sign * l, y - prevY, layer});
                had = true;
                std::string mesh;
                const double d = drawn.groundAt(x, z, y, &mesh);
                // Not by a wall: the drawn barrier's own top, or its foot, stands there
                std::array<const lcd::WallFace*, 64> byWall{};
                if (!std::isnan(d) && walls.near({x, z}, 1.0, byWall) == 0) {
                    // Over half a metre: a drawn thing standing there, with no wall to stop a car
                    if (d - y > 0.5)
                        faults.push_back({"GHOST", s, sign * l, d - y, mesh + " on " + layer});
                    else if (d - y > gap)
                        faults.push_back({"SUNK", s, sign * l, d - y, layer + " under " + mesh});
                    else if (y - d > gap)
                        faults.push_back({"FLOAT", s, sign * l, y - d, layer + " over " + mesh});
                }
                prevY = y, prevX = x, prevZ = z;
            }
        }
        outTo[std::lround(s / step)] = out;
    }
    // Wall faces with nothing drawn by them, within reach of the lap; those the pit road adds are told apart
    std::set<std::array<float, 4>> owned;
    const lcd::Walls own = lcd::circuitWalls(model, track);
    for (const lcd::WallFace& f : own.faces())
        owned.insert({f.ax, f.az, f.bx, f.bz});
    for (const lcd::WallFace& f : walls.faces()) {
        const lcd::Track::Projection p = track.project((f.ax + f.bx) / 2.0, (f.az + f.bz) / 2.0);
        if (p.s < from || p.s > to || std::abs(p.lateral) > reach ||
            std::abs(p.sample.position.y - (f.low + f.high) / 2) > 8)
            continue;
        if (const double by = unseenBy(f, drawn, ground); by > 0.75)
            faults.push_back({"UNSEEN", p.s, p.lateral, by,
                              owned.contains({f.ax, f.az, f.bx, f.bz}) ? "metres from anything drawn"
                                                                        : "metres from anything drawn (the pit road's)"});
    }
    // The Scirocco along lines out to the walls
    if (setting("LCD_SURVEY_DRIVE", 1) != 0) {
        lcd::DrivenCar car(lcd::ownCar("vw-scirocco-gtx"), track, colliders.ground.get(), colliders.walls.get());
        const double every = setting("LCD_SURVEY_EVERY", 30.0);
        const double speed = 14.0;
        std::size_t contacts = 0, lines = 0;
        for (double s = from; s < to; s += every) {
            const lcd::TrackSample q = track.sampleAt(s);
            const std::array<double, 2> out = outTo[std::lround(s / step)];
            for (int side = 0; side < 2; side++) {
                const double sign = side == 0 ? -1.0 : 1.0;
                for (const double past : {-1.0, 0.5, 2.0, 4.0, 7.0, 11.0, 16.0, 22.0, 30.0}) {
                    if (q.width / 2 + past > out[static_cast<std::size_t>(side)] - 2.5)
                        break;
                    car.toPlace(s, speed, sign * (q.width / 2 + past));
                    lines++;
                    const std::uint64_t impacts = car.wallImpacts();
                    double prevLat = car.place().lateral, prevVy = car.vehicle().state().velocity.y;
                    double air = 0, worstJolt = 0, joltS = 0, joltLat = 0, airS = 0, airLat = 0;
                    bool stuck = false, wall = false;
                    double wallS = 0, wallLat = 0;
                    lcd::Vector3 wallAt;
                    for (int i = 0; i < 250; i++) {
                        const lcd::CarPlace& p = car.place();
                        // The line, held 2.5 m short of the wall found across the road here
                        const auto room = outTo.find(std::lround(p.s / step));
                        const double most = room != outTo.end() ? room->second[static_cast<std::size_t>(side)] - 2.5 : reach;
                        const double target = sign * std::min(track.sampleAt(p.s).width / 2 + past, most);
                        const double rate = (p.lateral - prevLat) / 0.01;
                        prevLat = p.lateral;
                        lcd::PlayerInput in;
                        in.steer = std::clamp(-0.08 * (p.lateral - target) - 0.12 * rate, -1.0, 1.0);
                        in.steeringWheel = true;
                        in.throttle = p.forwards < speed ? 0.5 : 0.0;
                        in.brake = p.forwards > speed + 2 ? 0.3 : 0.0;
                        car.drive(0.01, in);
                        const lcd::VehicleState& st = car.vehicle().state();
                        const double jolt = std::abs(st.velocity.y - prevVy) / 0.01;
                        prevVy = st.velocity.y;
                        if (i > 20 && jolt > worstJolt) {
                            worstJolt = jolt;
                            joltS = car.place().s;
                            joltLat = car.place().lateral;
                        }
                        const bool touching = std::ranges::any_of(st.wheels, [](const lcd::VehicleWheel& w) { return w.grounded; });
                        air = touching ? 0 : air + 0.01;
                        if (air > 0.15 && airS == 0) {
                            airS = car.place().s;
                            airLat = car.place().lateral;
                        }
                        if (car.wallImpacts() != impacts && !wall) {
                            wall = true;
                            wallS = car.place().s;
                            wallLat = car.place().lateral;
                            wallAt = car.place().position;
                        }
                        if (i > 100 && car.place().forwards < 3)
                            stuck = true;
                    }
                    const std::string line = std::string(side == 0 ? "left " : "right ") + std::to_string(past).substr(0, 4);
                    if (wall) {
                        // The nearest face where it met one, and where the rays across the road stopped there
                        std::array<const lcd::WallFace*, 64> near{};
                        const std::size_t n = walls.near({wallAt.x, wallAt.z}, 3, near);
                        const lcd::WallFace* face = nullptr;
                        double best = 1e9;
                        for (std::size_t k = 0; k < n; k++) {
                            const lcd::WallFace& f = *near[k];
                            const double ex = f.bx - f.ax, ez = f.bz - f.az;
                            const double t = std::clamp(((wallAt.x - f.ax) * ex + (wallAt.z - f.az) * ez) / std::max(1e-9, ex * ex + ez * ez), 0.0, 1.0);
                            const double d = std::hypot(f.ax + ex * t - wallAt.x, f.az + ez * t - wallAt.z);
                            if (d < best)
                                best = d, face = &f;
                        }
                        const auto room = outTo.find(std::lround(wallS / step));
                        char text[200];
                        std::snprintf(text, sizeof text, "line %s, car (%.1f, %.1f, %.1f); face %.1f m off, %.2f to %.2f high; rays stopped at %.1f",
                                      line.c_str(), wallAt.x, wallAt.y, wallAt.z, best, face ? face->low : 0.0,
                                      face ? face->high : 0.0, room != outTo.end() ? room->second[static_cast<std::size_t>(side)] : -1.0);
                        // An ordinary barrier is no fault: one with nothing drawn by it, or standing on the road, is
                        const bool unseen = face && unseenBy(*face, drawn, ground) > 0.75;
                        bool onRoad = false;
                        if (face) {
                            const double mx = (face->ax + face->bx) / 2, mz = (face->az + face->bz) / 2;
                            lcd::GroundHit hit;
                            const lcd::Track::Projection p = track.project(mx, mz);
                            onRoad = ground.at({mx, mz}, face->high, hit) &&
                                     (hit.surface == lcd::Surface::Road || hit.surface == lcd::Surface::Kerb) &&
                                     std::abs(p.lateral) < p.sample.width / 2 - 0.3;
                        }
                        if (unseen || onRoad)
                            faults.push_back({unseen ? "UNSEEN WALL" : "WALL ON ROAD", wallS, wallLat, best, text});
                        contacts++;
                    }
                    if (worstJolt > 30)
                        faults.push_back({"JOLT", joltS, joltLat, worstJolt / 9.81, "line " + line});
                    if (airS != 0)
                        faults.push_back({"AIR", airS, airLat, 0, "line " + line});
                    if (stuck && !wall)
                        faults.push_back({"STUCK", car.place().s, car.place().lateral, 0, "line " + line});
                }
            }
        }
        std::printf("%zu lines driven, %zu met an ordinary barrier\n", lines, contacts);
    }
    // The faults asked for, those of a kind within 6 m along and 3 m across of each other as one
    const std::string only = std::getenv("LCD_SURVEY_ONLY") ? std::getenv("LCD_SURVEY_ONLY") : "";
    std::FILE* csv = std::getenv("LCD_SURVEY_CSV") ? std::fopen(std::getenv("LCD_SURVEY_CSV"), "w") : nullptr;
    std::map<std::string, std::vector<Fault>> byKind;
    for (const Fault& f : faults) {
        if (!only.empty() && only.find(f.kind) == std::string::npos)
            continue;
        byKind[f.kind].push_back(f);
        if (csv)
            std::fprintf(csv, "%s,%.1f,%.2f,%.3f,%s\n", f.kind.c_str(), f.s, f.lateral, f.size, f.what.c_str());
    }
    if (csv)
        std::fclose(csv);
    for (auto& [kind, list] : byKind) {
        std::ranges::sort(list, [](const Fault& a, const Fault& b) { return a.s < b.s; });
        std::vector<std::vector<const Fault*>> groups;
        for (const Fault& f : list) {
            bool joined = false;
            for (auto it = groups.rbegin(); it != groups.rend() && !joined; ++it) {
                const Fault& last = *it->back();
                if (f.s - last.s > 6)
                    break;
                if (std::abs(f.lateral - last.lateral) <= 3 || (f.lateral < 0) == (last.lateral < 0)) {
                    it->push_back(&f);
                    joined = true;
                }
            }
            if (!joined)
                groups.push_back({&f});
        }
        // The worst first, LCD_SURVEY_SHOW (default 25) of them
        const auto worstOf = [](const std::vector<const Fault*>& g) {
            return *std::ranges::max_element(g, {}, [](const Fault* f) { return std::abs(f->size); });
        };
        std::ranges::stable_sort(groups, [&](const auto& a, const auto& b) {
            return std::abs(worstOf(a)->size) > std::abs(worstOf(b)->size);
        });
        const std::size_t show = static_cast<std::size_t>(setting("LCD_SURVEY_SHOW", 25));
        std::printf("== %s: %zu in %zu places\n", kind.c_str(), list.size(), groups.size());
        if (groups.size() > show)
            groups.resize(show);
        for (const auto& g : groups) {
            const Fault* worst = worstOf(g);
            double lo = 1e9, hi = -1e9;
            for (const Fault* f : g)
                lo = std::min(lo, f->lateral), hi = std::max(hi, f->lateral);
            std::printf("  s %7.1f to %7.1f  lateral %6.1f to %6.1f (%s)  x%-4zu worst %.2f at s %.1f lateral %.1f  %s\n",
                        g.front()->s, g.back()->s, lo, hi, (lo + hi) / 2 < 0 ? "left" : "right", g.size(),
                        worst->size, worst->s, worst->lateral, worst->what.c_str());
        }
    }
}

// LCD_SURVEY_S=<s>: a cross-section there, every 0.5 m from LCD_SURVEY_ACROSS m left to as far right (default 15): the
// samples' road height, every layer of ground from 10 m over it down, and the drawn ground nearest the top one
TEST_CASE("survey probe: across") {
    const char* circuit = std::getenv("LCD_SURVEY_CIRCUIT");
    if (!circuit || !std::getenv("LCD_SURVEY_S"))
        return;
    const double s = setting("LCD_SURVEY_S", 0);
    const double across = setting("LCD_SURVEY_ACROSS", 15);
    const lcd::Track track(lcd::loadTrack(circuit));
    lcd::Model model =
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url);
    const lcd::CircuitColliders colliders = lcd::circuitColliders(model, track);
    if (track.data().mesh->conformSurfaces)
        lcd::fitVisualRoad(model, *colliders.ground, track.data().mesh->roadMaterials);
    const Drawn drawn(model);
    lcd::MeshGround& ground = *colliders.ground;
    const lcd::TrackSample q = track.sampleAt(s);
    std::printf("s %.1f at (%.2f, %.2f, %.2f), width %.2f, banking %.3f\n", s, q.position.x, q.position.y, q.position.z,
                q.width, q.banking);
    for (double l = -across; l <= across + 1e-9; l += 0.5) {
        const double x = q.position.x + q.binormal.x * l, z = q.position.z + q.binormal.z * l;
        const double road = q.position.y + q.binormal.y * l;
        std::string line;
        double from = road + 10, top = NAN;
        lcd::GroundHit hit;
        for (int k = 0; k < 6 && ground.at({x, z}, from, hit); k++) {
            char part[96];
            std::snprintf(part, sizeof part, "  %.2f %s", hit.height, std::string(ground.layerName(hit.layer)).c_str());
            line += part;
            if (std::isnan(top))
                top = hit.height;
            from = hit.height - 0.05;
        }
        std::string mesh;
        const double d = std::isnan(top) ? NAN : drawn.groundAt(x, z, top, &mesh);
        std::printf("lat %+6.1f road %.2f  drawn %s %s |%s\n", l, road, std::isnan(d) ? "  -  " : std::to_string(d).substr(0, 6).c_str(),
                    mesh.c_str(), line.c_str());
    }
    // The wall faces the line crosses, where across it and how high
    const double ax = q.position.x - q.binormal.x * across, az = q.position.z - q.binormal.z * across;
    const double bx = q.position.x + q.binormal.x * across, bz = q.position.z + q.binormal.z * across;
    for (const lcd::WallFace& f : colliders.walls->faces()) {
        const double den = (bx - ax) * (f.bz - f.az) - (bz - az) * (f.bx - f.ax);
        if (std::abs(den) < 1e-12)
            continue;
        const double t = ((f.ax - ax) * (f.bz - f.az) - (f.az - az) * (f.bx - f.ax)) / den;
        const double u = ((f.ax - ax) * (bz - az) - (f.az - az) * (bx - ax)) / den;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1)
            std::printf("wall at lat %+6.1f from %.2f to %.2f\n", -across + 2 * across * t, f.low, f.high);
    }
}
