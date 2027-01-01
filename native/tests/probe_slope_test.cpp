// A tool, not a check: how far a circuit model's drawn road stands above the ground the cars drive on (the road
// collider and surfaces, fitted as at load). Cars sink into a drawn road the ground runs under, as on banked turns
// whose road collider an older porter built flatter than the drawn banking. Both cases do nothing unless given a
// circuit, so the test runs skip them.
//
//   LCD_PROBE_CIRCUIT=<package>/<layout>/track_data.json lcd_content_tests -tc="slope probe*"
//
// The model is the circuit's own (`metadata.mesh.url`, from the package's folder) unless LCD_PROBE_MODEL names one.
// "slope probe: drawn over the ground": every LCD_PROBE_STEP m (default 10) along the lap, the drawn surface at most
// 1 m from the ground every 0.25 m across the road and LCD_PROBE_PAST m past its edges (default 1); prints the
// stretches where something drawn stands over 3 cm above the ground, the worst by mesh/material, and a summary.
// LCD_PROBE_ONLY=<text> keeps meshes/materials containing it (the circuit's road material, say);
// LCD_PROBE_NOFIT=1 leaves the drawn road as modelled; LCD_PROBE_ROW=<s> prints that stretch point by point.
// "slope probe: one stretch" (LCD_PROBE_S=<s>): the samples' plane, the raw and the fitted ground across it.
#include "content/circuit_ground.hpp"
#include "content/model.hpp"
#include "content/three_tree.hpp"
#include "content/track_file.hpp"
#include "content/visual_road.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace {

const char* setting(const char* name) {
    return std::getenv(name);
}

double number(const char* name, double otherwise) {
    const char* text = setting(name);
    return text ? std::atof(text) : otherwise;
}

/// The model to probe: LCD_PROBE_MODEL, or the circuit's own from its package's folder
std::string modelOf(const char* circuit, const lcd::TrackData& data) {
    if (const char* given = setting("LCD_PROBE_MODEL"))
        return given;
    REQUIRE_MESSAGE(data.mesh.has_value(), "the circuit names no model of its own: give LCD_PROBE_MODEL");
    return (std::filesystem::path(circuit).parent_path().parent_path() / data.mesh->url).string();
}

}  // namespace

TEST_CASE("slope probe: drawn over the ground") {
    const char* circuit = setting("LCD_PROBE_CIRCUIT");
    if (!circuit)
        return;
    const lcd::TrackData data = lcd::loadTrack(circuit);
    const lcd::Track track(data);
    lcd::Model model = lcd::loadModel(modelOf(circuit, data));
    lcd::MeshGround ground(lcd::modelGroundLayers(model, true, data.mesh && data.mesh->scanRunoff,
                                                 data.mesh && data.mesh->ownGround).value(),
                           data.surfaces, true);
    if (!setting("LCD_PROBE_NOFIT") && data.mesh)
        lcd::fitVisualRoad(model, ground, data.mesh->roadMaterials);
    // The drawn triangles under Track_Model, in the world, in a 4 m grid
    const lcd::ThreeTree tree = lcd::threeTree(model, "CircuitTrack");
    struct Tri {
        lcd::Vector3 a, b, c;
        std::string mesh;
    };
    std::vector<Tri> tris;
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
                tris.push_back({p[0], p[1], p[2], object.name + "/" + material});
            }
        });
    });
    std::map<std::pair<long, long>, std::vector<std::size_t>> cells;
    for (std::size_t i = 0; i < tris.size(); i++) {
        const Tri& t = tris[i];
        const long x0 = std::lround(std::floor(std::min({t.a.x, t.b.x, t.c.x}) / 4.0));
        const long x1 = std::lround(std::floor(std::max({t.a.x, t.b.x, t.c.x}) / 4.0));
        const long z0 = std::lround(std::floor(std::min({t.a.z, t.b.z, t.c.z}) / 4.0));
        const long z1 = std::lround(std::floor(std::max({t.a.z, t.b.z, t.c.z}) / 4.0));
        if (x1 - x0 > 50 || z1 - z0 > 50)
            continue;
        for (long x = x0; x <= x1; x++)
            for (long z = z0; z <= z1; z++)
                cells[{x, z}].push_back(i);
    }
    // The highest drawn surface within 1 m above or below `near` at (x, z)
    const auto drawnAt = [&](double x, double z, double near, std::string& what) {
        double best = NAN;
        const auto found = cells.find({std::lround(std::floor(x / 4.0)), std::lround(std::floor(z / 4.0))});
        if (found == cells.end())
            return best;
        for (const std::size_t i : found->second) {
            const Tri& t = tris[i];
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
                what = t.mesh;
            }
        }
        return best;
    };
    lcd::GroundHit hit;
    const double step = number("LCD_PROBE_STEP", 10.0);
    const double reach = number("LCD_PROBE_PAST", 1.0);
    const char* only = setting("LCD_PROBE_ONLY");
    const char* row = setting("LCD_PROBE_ROW");
    std::map<std::string, std::pair<int, double>> worst;
    int stretches = 0, over3 = 0, over10 = 0, over30 = 0;
    double worstOfAll = 0.0;
    for (double s = 0; s < track.length(); s += step) {
        const lcd::TrackSample q = track.sampleAt(s);
        const double half = q.width / 2.0;
        double rowWorst = 0.0;
        double rowAt = 0.0;
        std::string rowWhat;
        double rowGround = 0.0;
        for (double lat = -half - reach; lat <= half + reach; lat += 0.25) {
            const double x = q.position.x + q.binormal.x * lat;
            const double z = q.position.z + q.binormal.z * lat;
            const double y0 = q.position.y + q.binormal.y * lat;
            if (!ground.at({x, z}, y0 + 1.5, hit))
                continue;
            std::string what;
            const double drawn = drawnAt(x, z, hit.height, what);
            if (std::isnan(drawn))
                continue;
            if (only && what.find(only) == std::string::npos)
                continue;
            const double over = drawn - hit.height;
            if (row && std::abs(s - std::atof(row)) < 1e-9)
                std::printf("  lat %+6.2f ground %.3f drawn %.3f over %+.3f %s\n", lat, hit.height, drawn, over, what.c_str());
            if (over > rowWorst) {
                rowWorst = over;
                rowAt = lat;
                rowWhat = what;
                rowGround = hit.height;
            }
        }
        stretches++;
        worstOfAll = std::max(worstOfAll, rowWorst);
        over10 += rowWorst > 0.1;
        over30 += rowWorst > 0.3;
        if (rowWorst > 0.03) {
            over3++;
            std::printf("s %7.1f bank %+.3f half %.1f: drawn %.3f m over the ground at lateral %+.2f (%s, ground %.2f)\n", s,
                        q.binormal.y, half, rowWorst, rowAt, rowWhat.c_str(), rowGround);
            auto& w = worst[rowWhat];
            w.first++;
            w.second = std::max(w.second, rowWorst);
        }
    }
    for (const auto& [what, w] : worst)
        std::printf("%s: %d stretches, worst %.3f m\n", what.c_str(), w.first, w.second);
    std::printf("%d stretches of %g m: over 3 cm %d, over 10 cm %d, over 30 cm %d, worst %.3f m\n", stretches, step,
                over3, over10, over30, worstOfAll);
}

TEST_CASE("slope probe: one stretch") {
    const char* circuit = setting("LCD_PROBE_CIRCUIT");
    const char* at = setting("LCD_PROBE_S");
    if (!circuit || !at)
        return;
    const lcd::TrackData data = lcd::loadTrack(circuit);
    const lcd::Track track(data);
    lcd::Model model = lcd::loadModel(modelOf(circuit, data));
    lcd::MeshGround fitted(lcd::modelGroundLayers(model, true, data.mesh && data.mesh->scanRunoff,
                                                 data.mesh && data.mesh->ownGround).value(),
                           data.surfaces, true);
    lcd::MeshGround raw(lcd::modelGroundLayers(model, false).value(), data.surfaces, false);
    const lcd::TrackSample q = track.sampleAt(std::atof(at));
    lcd::GroundHit hit;
    std::printf("s %s width %.1f bank %.3f centre y %.2f\n", at, q.width, q.binormal.y, q.position.y);
    for (double lat = -q.width / 2 - 3; lat <= q.width / 2 + 3; lat += 1.0) {
        const double x = q.position.x + q.binormal.x * lat;
        const double z = q.position.z + q.binormal.z * lat;
        const double y0 = q.position.y + q.binormal.y * lat;
        const double f = fitted.at({x, z}, y0 + 3, hit) ? hit.height : NAN;
        const std::string fittedSurface(lcd::kSurfaceNames[static_cast<std::size_t>(hit.surface)]);
        const double r = raw.at({x, z}, y0 + 3, hit) ? hit.height : NAN;
        const std::string rawSurface(lcd::kSurfaceNames[static_cast<std::size_t>(hit.surface)]);
        std::printf("lat %+5.1f samples %.3f raw %.3f (%s) fitted %.3f (%s)\n", lat, y0, r, rawSurface.c_str(), f,
                    fittedSurface.c_str());
    }
}
