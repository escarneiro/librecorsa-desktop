#include "content/car_wheels.hpp"

#include "content/three_tree.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <regex>
#include <set>
#include <string>
#include <string_view>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr std::array<const char*, kWheels> kSides{"LF", "RF", "LR", "RR"};
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// --- Each wheel about its own axle (ported-car-model.ts, tyreAxle and alignWheelAxles) ---

/// Less than this doesn't show (degrees)
constexpr double kStraight = 0.25;

/// A tyre is round, so its tread's triangles face away from its axle: the axle is the direction that their
/// normals have least of. Nothing for a tyre without triangles.
std::optional<Vector3> axleOf(const MeshPart& tyre, const Matrix& toWheel) {
    if (tyre.indices.size() < 3)
        return std::nullopt;
    const auto at = [&](std::size_t k) {
        const auto& p = tyre.vertices[tyre.indices[k]].position;
        return transformed({p[0], p[1], p[2]}, toWheel);
    };
    Vector3 axle{1.0, 0.0, 0.0};
    for (int pass = 0; pass < 3; pass++) {
        // xx xy xz yy yz zz of the normals, by area
        std::array<double, 6> s{};
        for (std::size_t k = 0; k + 2 < tyre.indices.size(); k += 3) {
            const Vector3 a = at(k);
            Vector3 n = cross(at(k + 1) - a, at(k + 2) - a);
            const double area = length(n);
            if (area < 1e-12)
                continue;
            n = n / area;
            if (std::abs(dot(n, axle)) > 0.5)
                continue;
            s[0] += area * n.x * n.x;
            s[1] += area * n.x * n.y;
            s[2] += area * n.x * n.z;
            s[3] += area * n.y * n.y;
            s[4] += area * n.y * n.z;
            s[5] += area * n.z * n.z;
        }
        const double sum = s[0] + s[3] + s[5];
        if (!(sum > 0.0))
            return std::nullopt;
        for (int k = 0; k < 64; k++)
            axle = normalized(Vector3{(sum - s[0]) * axle.x - s[1] * axle.y - s[2] * axle.z,
                                      -s[1] * axle.x + (sum - s[3]) * axle.y - s[4] * axle.z,
                                      -s[2] * axle.x - s[4] * axle.y + (sum - s[5]) * axle.z});
        if (axle.x < 0.0)
            axle = axle * -1.0;
    }
    return axle;
}

/// Moves what a mesh's vertices are, not where its node is
void bake(MeshPart& part, const Matrix& m) {
    // Directions on a surface keep at right angles to it even where the matrix stretches it
    const Vector3 x = column(m, 0);
    const Vector3 y = column(m, 1);
    const Vector3 z = column(m, 2);
    const Vector3 yz = cross(y, z);
    const double side = dot(x, yz) < 0.0 ? -1.0 : 1.0;
    const Vector3 zx = cross(z, x);
    const Vector3 xy = cross(x, y);
    for (Vertex& v : part.vertices) {
        const Vector3 p = transformed({v.position[0], v.position[1], v.position[2]}, m);
        v.position = {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
        const Vector3 n = normalized((yz * v.normal[0] + zx * v.normal[1] + xy * v.normal[2]) * side);
        v.normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
    }
}

/// The first below `from`, in Three.js's order, with this name
std::optional<std::size_t> below(const ThreeTree& tree, std::size_t from, const std::string& name) {
    std::optional<std::size_t> found;
    tree.traverse(from, [&](std::size_t i) {
        if (!found && i != from && tree.objects[i].name == name)
            found = i;
    });
    return found;
}

void straighten(Model& model, const std::string& wheelName) {
    const ThreeTree tree = threeTree(model, "");
    const std::optional<std::size_t> wheel = below(tree, 0, wheelName);
    if (!wheel || !tree.objects[*wheel].node)
        return;
    const std::size_t wheelNode = *tree.objects[*wheel].node;
    const Matrix toWheel = inverted(tree.objects[*wheel].world);
    std::vector<std::size_t> meshes;
    std::optional<std::size_t> tyre;
    tree.traverse(*wheel, [&](std::size_t i) {
        const ThreeObject& object = tree.objects[i];
        if (!object.mesh || object.node == wheelNode)
            return;
        meshes.push_back(i);
        if (!tyre && object.name.ends_with("_TYRE"))
            tyre = i;
    });
    if (!tyre)
        return;
    const ThreeObject& its = tree.objects[*tyre];
    const std::optional<Vector3> axle =
        axleOf(model.meshes[*its.mesh].parts[its.part], multiply(toWheel, its.world));
    if (!axle ||
        std::acos(std::clamp(axle->x / length(*axle), -1.0, 1.0)) * 180.0 / std::numbers::pi < kStraight)
        return;
    // The short way from the axle to x
    const Quaternion turn = normalized(Quaternion{0.0, axle->z, -axle->y, axle->x + 1.0});
    const Matrix onto = placement({}, turn);
    std::set<std::size_t> nodes;
    for (const std::size_t i : meshes)
        nodes.insert(*tree.objects[i].node);
    // Everything's place under the wheel, parents first; the meshes' own is to be none
    std::map<std::size_t, Matrix> places{{wheelNode, placement({}, {})}};
    tree.traverse(*wheel, [&](std::size_t i) {
        const std::size_t n = *tree.objects[i].node;
        if (places.contains(n))
            return;
        Node& node = model.nodes[n];
        const Matrix& above = places.at(*node.parent);
        if (!nodes.contains(n)) {
            places[n] = multiply(above, node.local);
            return;
        }
        // Others may draw the same mesh
        const auto users =
            std::ranges::count_if(model.nodes, [&](const Node& o) { return o.mesh == node.mesh; });
        if (users > 1) {
            model.meshes.push_back(model.meshes[*node.mesh]);
            node.mesh = model.meshes.size() - 1;
        }
        // A part's object is where its node is
        const Matrix place = multiply(onto, multiply(toWheel, tree.objects[i].world));
        for (MeshPart& part : model.meshes[*node.mesh].parts)
            bake(part, place);
        node.local = inverted(above);
        places[n] = placement({}, {});
    });
    Node& node = model.nodes[wheelNode];
    const Placement was = takenApart(node.local);
    node.local = placement(was.position, was.turn * inverted(turn), was.scale);
}

// --- The tyre's section (tyre-shape.ts, tyreProfileRadii) and its tread's segments (tyre-subdivide.ts) ---

/// Vertices this far out, against the widest on their side, are on the tyre's side
constexpr double kSideShare = 0.93;

double radiusOf(const Vertex& v) {
    return js::hypot(v.position[1], v.position[2]);
}

void measure(const MeshPart& tyre, TyreSection& out) {
    double bead = kInfinity;
    double crown = 0.0;
    std::array<double, 2> widest{};
    for (const std::uint32_t i : tyre.indices) {
        const Vertex& v = tyre.vertices[i];
        bead = std::min(bead, radiusOf(v));
        crown = std::max(crown, radiusOf(v));
        double& side = widest[v.position[0] > 0.0F ? 0 : 1];
        side = std::max(side, std::abs(static_cast<double>(v.position[0])));
    }
    double shoulder = 0.0;
    for (const std::uint32_t i : tyre.indices) {
        const Vertex& v = tyre.vertices[i];
        const double side = widest[v.position[0] > 0.0F ? 0 : 1];
        if (side > 0.0 && std::abs(static_cast<double>(v.position[0])) >= kSideShare * side)
            shoulder = std::max(shoulder, radiusOf(v));
    }
    if (!(crown > 0.0))
        crown = out.radius;
    // An ordinary racing tyre's, where the model's can't be true
    if (!std::isfinite(bead) || bead < 0.5 * crown || bead > 0.9 * crown)
        bead = 0.7 * crown;
    if (!(shoulder > bead + 0.3 * (crown - bead)) || shoulder > crown - 0.05 * (crown - bead))
        shoulder = bead + 0.65 * (crown - bead);
    out.bead = bead;
    out.shoulder = shoulder;
    out.crown = crown;
}

constexpr double kFewestSegments = 96.0;
/// The tread is this far out, and from here on its edges are split
constexpr double kTreadShare = 0.95;
constexpr double kBandShare = 0.8;
/// An edge that goes round by more than this share of a segment is split
constexpr double kSplitShare = 0.3;

/// How far apart two places are round the axle
double angleBetween(const Vertex& a, const Vertex& b) {
    const double ay = a.position[1], az = a.position[2], by = b.position[1], bz = b.position[2];
    const double cosine = (ay * by + az * bz) / std::max(1e-12, js::hypot(ay, az) * js::hypot(by, bz));
    return js::acos(std::min(1.0, std::max(-1.0, cosine)));
}

/// Of the tread's edges, the one in the middle; 0 without a tread
double segmentOf(const MeshPart& tyre, double crown) {
    const std::size_t triangles = tyre.indices.size() / 3;
    const std::size_t step = std::max<std::size_t>(1, triangles / 6000);
    std::vector<double> spans;
    for (std::size_t t = 0; t < triangles; t += step)
        for (std::size_t e = 0; e < 3; e++) {
            const Vertex& a = tyre.vertices[tyre.indices[3 * t + e]];
            const Vertex& b = tyre.vertices[tyre.indices[3 * t + (e + 1) % 3]];
            if (radiusOf(a) < kTreadShare * crown || radiusOf(b) < kTreadShare * crown)
                continue;
            if (const double span = angleBetween(a, b); span > 0.003)
                spans.push_back(span);
        }
    if (spans.size() < 8)
        return 0.0;
    std::ranges::sort(spans);
    return spans[spans.size() / 2];
}

/// Halves the edges that go round the tyre, each on its arc
void refineTread(MeshPart& tyre) {
    if (tyre.vertices.size() < 3 || !tyre.skinned.empty())
        return;
    double crown = 0.0;
    for (const std::uint32_t i : tyre.indices)
        crown = std::max(crown, radiusOf(tyre.vertices[i]));
    if (!(crown > 0.0))
        return;
    const double segment = segmentOf(tyre, crown);
    if (!(segment > 0.0) || !(2.0 * std::numbers::pi / segment < kFewestSegments))
        return;
    // Only its own vertices: a rim may be in the same list
    std::vector<Vertex> vertices;
    std::vector<VertexColour> colours;
    std::map<std::uint32_t, std::uint32_t> renumbered;
    std::vector<std::uint32_t> corners;
    for (const std::uint32_t i : tyre.indices) {
        const auto [at, fresh] = renumbered.try_emplace(i, static_cast<std::uint32_t>(vertices.size()));
        if (fresh) {
            vertices.push_back(tyre.vertices[i]);
            if (!tyre.colours.empty())
                colours.push_back(tyre.colours[i]);
        }
        corners.push_back(at->second);
    }
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::optional<std::uint32_t>> middles;
    const auto middle = [&](std::uint32_t from, std::uint32_t to) {
        const auto [at, fresh] = middles.try_emplace({std::min(from, to), std::max(from, to)});
        if (!fresh)
            return at->second;
        const Vertex a = vertices[from];
        const Vertex b = vertices[to];
        const double ra = radiusOf(a);
        const double rb = radiusOf(b);
        if (ra < kBandShare * crown || rb < kBandShare * crown ||
            !(angleBetween(a, b) > kSplitShare * segment))
            return at->second;
        Vertex made{};
        const auto mean = [](float x, float y) { return static_cast<float>(0.5 * (double{x} + double{y})); };
        const double y = a.position[1] / ra + b.position[1] / rb;
        const double z = a.position[2] / ra + b.position[2] / rb;
        const double size = std::max(1e-9, js::hypot(y, z));
        const double r = 0.5 * (ra + rb);
        made.position = {mean(a.position[0], b.position[0]), static_cast<float>((r * y) / size),
                         static_cast<float>((r * z) / size)};
        for (std::size_t i = 0; i < 3; i++)
            made.normal[i] = mean(a.normal[i], b.normal[i]);
        for (std::size_t i = 0; i < 2; i++)
            made.uv[i] = mean(a.uv[i], b.uv[i]);
        at->second = static_cast<std::uint32_t>(vertices.size());
        vertices.push_back(made);
        if (!colours.empty()) {
            VertexColour colour{};
            for (std::size_t i = 0; i < colour.size(); i++)
                colour[i] = static_cast<std::uint16_t>((colours[from][i] + colours[to][i]) / 2);
            colours.push_back(colour);
        }
        return at->second;
    };
    std::vector<std::uint32_t> indices;
    for (std::size_t k = 0; k + 2 < corners.size(); k += 3) {
        const std::array<std::uint32_t, 3> v{corners[k], corners[k + 1], corners[k + 2]};
        std::array<std::optional<std::uint32_t>, 3> m;
        for (std::size_t c = 0; c < 3; c++)
            m[c] = middle(v[c], v[(c + 1) % 3]);
        const auto splits = std::ranges::count_if(m, [](const auto& at) { return at.has_value(); });
        if (splits == 0) {
            indices.insert(indices.end(), v.begin(), v.end());
        } else if (splits == 3) {
            indices.insert(indices.end(),
                           {v[0], *m[0], *m[2], *m[0], v[1], *m[1], *m[2], *m[1], v[2], *m[0], *m[1], *m[2]});
        } else {
            // Round until the split edges come first
            const std::size_t r = splits == 1 ? (m[0] ? 0 : m[1] ? 1 : 2) : (!m[2] ? 0 : !m[0] ? 1 : 2);
            const std::uint32_t v0 = v[r], v1 = v[(r + 1) % 3], v2 = v[(r + 2) % 3];
            const std::uint32_t m0 = *m[r];
            if (splits == 1) {
                indices.insert(indices.end(), {v0, m0, v2, m0, v1, v2});
            } else {
                const std::uint32_t m1 = *m[(r + 1) % 3];
                indices.insert(indices.end(), {m0, v1, m1, v0, m0, m1, v0, m1, v2});
            }
        }
    }
    tyre.vertices = std::move(vertices);
    tyre.colours = std::move(colours);
    tyre.indices = std::move(indices);
}

// --- The rim at speed (wheel-blur.ts) ---

/// From here on it blurs, and here it is all blur (m/s)
constexpr double kBlurFrom = 6.5;
constexpr double kBlurWhole = 10.5;
/// A blurred rim that can't fade comes here and goes there, as the blur grows and shrinks
constexpr double kComes = 0.6;
constexpr double kGoes = 0.4;
/// How much of the disc is there then
constexpr double kDisc = 0.82;

/// What stays when a rim blurs
bool stays(const std::string& names) {
    static const std::regex kept(
        "disc|disk|brake|rotor|calip|(^|[^a-z])hub(?!cap)|nut|bolt|valve|upright|susp",
        std::regex::icase | std::regex::optimize);
    return std::regex_search(names, kept);
}

/// Of the texture's colour, what a rim's usually comes to
constexpr std::array<double, 3> kPicturedRim{0.18, 0.18, 0.19};

/// @param x of its middle along the axle, facing out
/// @returns its mesh
Mesh disc(const std::string& name, double radius, bool left, std::size_t material) {
    constexpr int kSegments = 32;
    const float out = left ? 1.0F : -1.0F;
    MeshPart part;
    part.material = material;
    const double r = js::round(radius * 1000.0) / 1000.0;
    part.vertices.push_back({{0.0F, 0.0F, 0.0F}, {out, 0.0F, 0.0F}, {0.5F, 0.5F}});
    for (int i = 0; i <= kSegments; i++) {
        const double turn = 2.0 * std::numbers::pi * i / kSegments;
        const double across = std::cos(turn);
        const double up = std::sin(turn);
        part.vertices.push_back(
            {{0.0F, static_cast<float>(r * up), static_cast<float>(-double{out} * r * across)},
             {out, 0.0F, 0.0F},
             {static_cast<float>((across + 1.0) / 2.0), static_cast<float>((up + 1.0) / 2.0)}});
    }
    for (std::uint32_t i = 1; i <= kSegments; i++)
        part.indices.insert(part.indices.end(), {i, i + 1, 0});
    return {name, "", {std::move(part)}};
}

double smoothstep(double x, double from, double to) {
    if (x <= from)
        return 0.0;
    if (x >= to)
        return 1.0;
    const double t = (x - from) / (to - from);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

CarWheels::CarWheels(Model& model) {
    for (const char* side : kSides)
        straighten(model, std::string("WHEEL_") + side);

    const ThreeTree tree = threeTree(model, "");
    // The converter's notes on the whole car
    Json notes = Json::object();
    bool noted = false;
    tree.traverse([&](std::size_t i) {
        if (!noted && jsTruthy(tree.objects[i].userData, "wheelCentres")) {
            notes = tree.objects[i].userData;
            noted = true;
        }
    });
    const auto number = [&](const char* key, const char* side, double otherwise) {
        const auto all = notes.find(key);
        if (all == notes.end() || !all->is_object())
            return otherwise;
        const auto one = all->find(side);
        return one != all->end() && one->is_number() ? one->get<double>() : otherwise;
    };
    const auto materialOf = [&](const ThreeObject& object) {
        return model.meshes[*object.mesh].parts[object.part].material;
    };
    const auto placeOf = [](const ThreeObject& object) { return PartPlace{*object.node, object.part}; };

    struct Disc {
        std::size_t wheel;
        std::size_t node;
        double radius;
        double face;
        std::array<double, 3> colour;
    };
    std::vector<Disc> discs;
    std::set<PartPlace, decltype([](const PartPlace& a, const PartPlace& b) {
                 return std::pair(a.node, a.part) < std::pair(b.node, b.part);
             })>
        refined;
    for (std::size_t w = 0; w < kWheels; w++) {
        const std::string name = std::string("WHEEL_") + kSides[w];
        const bool left = w == kLeftFront || w == kLeftRear;
        const std::optional<std::size_t> wheel = below(tree, 0, name);
        if (!wheel || !tree.objects[*wheel].node)
            continue;
        const double radius = number("tyreRadius", kSides[w], 0.34);
        if (const auto tyre = below(tree, *wheel, name + "_TYRE"); tyre && tree.objects[*tyre].mesh) {
            const ThreeObject& object = tree.objects[*tyre];
            TyreSection& made = tyres_[w].emplace();
            made.at = placeOf(object);
            made.radius = radius;
            made.halfWidth = number("tyreHalfWidth", kSides[w], 0.16);
            refined.insert({*object.mesh, object.part});
            measure(model.meshes[*object.mesh].parts[object.part], made);
        }

        const std::optional<std::size_t> blurred = below(tree, *wheel, name + "_RIMBLUR");
        std::set<std::size_t> ofBlurred;
        std::set<std::string> standsFor;
        Rim rim;
        if (blurred) {
            tree.traverse(*blurred, [&](std::size_t i) {
                ofBlurred.insert(i);
                const ThreeObject& object = tree.objects[i];
                if (!object.mesh)
                    return;
                const auto material = materialOf(object);
                const bool fades = material && model.materials[*material].alphaMode == AlphaMode::Blend;
                (fades ? rim.fading : rim.solid).push_back(placeOf(object));
            });
            // The materials that it is drawn in place of
            if (const Json& all = tree.objects[*blurred].userData;
                all.contains("hides") && all["hides"].is_array())
                for (const Json& one : all["hides"])
                    standsFor.insert(one.is_string() ? one.get<std::string>() : std::string());
        }
        std::vector<std::size_t> spokes;
        tree.traverse(*wheel, [&](std::size_t i) {
            const ThreeObject& object = tree.objects[i];
            if (i == *wheel || !object.mesh || object.name.ends_with("_TYRE") || ofBlurred.contains(i))
                return;
            const auto material = materialOf(object);
            const std::string made = material ? model.materials[*material].name : std::string();
            if (standsFor.empty() ? stays(object.name + " " + made) : !standsFor.contains(made))
                return;
            spokes.push_back(i);
            rim.spokes.push_back(placeOf(object));
        });
        const auto never = [&] {
            for (const std::vector<PartPlace>* parts : {&rim.solid, &rim.fading})
                never_.insert(never_.end(), parts->begin(), parts->end());
        };
        if (spokes.empty()) {
            never();
            continue;
        }
        if (blurred) {
            rim.spokesGo = true;
        } else {
            // How wide the rim is, how far out its face, and its mean colour
            const Matrix toWheel = inverted(tree.objects[*wheel].world);
            double widest = 0.0;
            double face = left ? -kInfinity : kInfinity;
            std::array<double, 3> colour{};
            double weight = 0.0;
            for (const std::size_t i : spokes) {
                const ThreeObject& object = tree.objects[i];
                const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
                const Matrix place = multiply(toWheel, object.world);
                const std::size_t step = std::max<std::size_t>(1, part.vertices.size() / 2000);
                for (std::size_t v = 0; v < part.vertices.size(); v += step) {
                    const auto& p = part.vertices[v].position;
                    const Vector3 at = transformed({p[0], p[1], p[2]}, place);
                    widest = std::max(widest, js::hypot(at.y, at.z));
                    face = left ? std::max(face, at.x) : std::min(face, at.x);
                }
                const Material plain;
                const Material& m = part.material ? model.materials[*part.material] : plain;
                for (std::size_t c = 0; c < 3; c++)
                    colour[c] += m.baseColorTexture ? kPicturedRim[c] : m.baseColor[c];
                weight++;
            }
            if (!(widest > 0.05) || !std::isfinite(face))
                continue;
            for (double& c : colour)
                c *= 1.0 / weight;
            discs.push_back({w, *tree.objects[*wheel].node, std::min(widest, 0.85 * radius) * 0.97,
                             face + (left ? 0.002 : -0.002), colour});
        }
        rims_[w] = std::move(rim);
    }

    for (const PartPlace& tyre : refined)
        refineTread(model.meshes[tyre.node].parts[tyre.part]);
    for (const Disc& made : discs) {
        const std::string name = std::string("WHEEL_") + kSides[made.wheel] + "_BLURDISC";
        Material m;
        m.name = "wheel-blur-disc";
        m.baseColor = {made.colour[0], made.colour[1], made.colour[2], kDisc};
        m.metallic = 0.55;
        m.roughness = 0.45;
        m.alphaMode = AlphaMode::Blend;
        m.depthWrite = false;
        m.doubleSided = true;
        m.drawOrder = 2;
        model.materials.push_back(m);
        model.meshes.push_back(disc(name, made.radius, made.wheel == kLeftFront || made.wheel == kLeftRear,
                                    model.materials.size() - 1));
        Node node;
        node.name = name;
        node.local = placement({made.face, 0.0, 0.0}, {});
        node.parent = made.node;
        node.mesh = model.meshes.size() - 1;
        model.nodes.push_back(std::move(node));
        const std::size_t at = model.nodes.size() - 1;
        model.nodes[made.node].children.push_back(at);
        rims_[made.wheel]->fading.push_back({at, 0});
    }
}

std::vector<PartShare> CarWheels::shares(const std::array<double, kWheels>& rimSpeeds) {
    std::vector<PartShare> out;
    for (const PartPlace& part : never_)
        out.push_back({part, 0.0});
    for (std::size_t w = 0; w < kWheels; w++) {
        if (!rims_[w])
            continue;
        const double blur =
            std::isfinite(rimSpeeds[w]) ? smoothstep(std::abs(rimSpeeds[w]), kBlurFrom, kBlurWhole) : 0.0;
        Rim& rim = *rims_[w];
        rim.swapped = blur > (rim.swapped ? kGoes : kComes);
        const bool half = rim.fading.empty() ? rim.swapped : blur >= 0.5;
        if (rim.spokesGo && half)
            for (const PartPlace& part : rim.spokes)
                out.push_back({part, 0.0});
        if (!half)
            for (const PartPlace& part : rim.solid)
                out.push_back({part, 0.0});
        for (const PartPlace& part : rim.fading)
            out.push_back({part, blur > 0.01 ? blur : 0.0});
    }
    return out;
}

double DrawnSpin::next(std::size_t wheel, double spin, double rimSpeed, double radius, double seconds) {
    /// Under half the way between two of seven spokes (rad)
    constexpr double kMost = 0.4;
    constexpr double kTurn = 2.0 * std::numbers::pi;
    const auto wrapped = [](double a) { return a - kTurn * js::round(a / kTurn); };
    std::optional<Wheel>& state = wheels_.at(wheel);
    if (!state) {
        state = Wheel{spin, spin};
        return spin;
    }
    const double time = std::min(seconds, 0.1);
    if (!(time > 0.0) || !std::isfinite(spin) || !std::isfinite(rimSpeed))
        return state->drawn;
    const double turned = wrapped(spin - state->real);
    // At speed what is left of whole turns says nothing: the wheel rolls forwards
    const double rolled = std::abs(rimSpeed) / std::max(radius, 0.1) * time;
    const double step = std::abs(turned) < 1e-6 ? 0.0
                        : rolled > kMost        ? kMost
                                                : std::clamp(turned, -kMost, kMost);
    state = Wheel{spin, wrapped(state->drawn + step)};
    return state->drawn;
}

} // namespace lcd
