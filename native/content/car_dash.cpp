#include "content/car_dash.hpp"

#include "content/extfx_values.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <set>
#include <string>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Three = std::array<double, 3>;

/// How bright they are by day
constexpr double kShiftLight = 2.4;
constexpr double kWheelScreenLight = 1.6;
/// kg a litre, and the web's full tank, for a gauge without figures
constexpr double kFuel = 0.745;
constexpr double kFullTank = 60.0;
/// How often a text is looked at (ms)
constexpr double kTextsEvery = 1000.0 / 15.0;
constexpr double kWheelEvery = 1000.0 / 30.0;
constexpr double kDashEvery = 1000.0 / 20.0;
constexpr double kDashLight = 1.5;
/// The strip's lenses, lit; and further apart than this across it they are separate lights (m)
constexpr double kLens = 3.0;
constexpr double kLensGap = 0.003;
constexpr double kLensFlash = 1000.0 / 16.0;
constexpr const char* kAmgScreen = "MI_Mercedes_AMG_GT3_Evo_Cockpit_Screen";
constexpr const char* kAmgLights = "MI_Mercedes_AMG_GT3_Evo_Interactive_Lights";
constexpr const char* kLcGt3Screen = "dash_lcd_page";
/// The M4's photo of a page is in a picture with much else: which part of it, in which part of the car, and
/// the eye that it faces
constexpr const char* kBmwScreen = "BMWMAT_Details_INT1";
constexpr std::array<double, 4> kBmwPicture{0.028, 0.78, 0.32, 0.985};
constexpr Vector3 kBmwLow{0.19, 0.74, 0.33};
constexpr Vector3 kBmwHigh{0.43, 0.9, 0.4};
constexpr Vector3 kBmwEye{0.311, 0.96, -0.39};
constexpr double kBmwLift = 0.0015;
/// A text floats this far off its screen (m)
constexpr double kLift = 0.0006;

Three linear(const Three& srgb) {
    Three out{};
    std::ranges::transform(srgb, out.begin(), [](double c) {
        return c < 0.04045 ? c * 0.0773993808 : js::pow(c * 0.9478672986 + 0.0521327014, 2.4);
    });
    return out;
}

Three times(const Three& v, double by) {
    return {v[0] * by, v[1] * by, v[2] * by};
}

/// Where a ray meets a triangle, as a share of `along`, as Three.js's `Ray.intersectTriangle`
std::optional<double> met(const Vector3& from, const Vector3& along, const Vector3& a, const Vector3& b, const Vector3& c,
                          bool frontOnly) {
    const Vector3 edge1 = b - a;
    const Vector3 edge2 = c - a;
    const Vector3 normal = cross(edge1, edge2);
    double steep = dot(along, normal);
    double sign = -1.0;
    if (steep > 0.0) {
        if (frontOnly)
            return std::nullopt;
        sign = 1.0;
    } else if (steep < 0.0) {
        steep = -steep;
    } else {
        return std::nullopt;
    }
    const Vector3 off = from - a;
    const double u = sign * dot(along, cross(off, edge2));
    const double v = sign * dot(along, cross(edge1, off));
    const double t = -sign * dot(off, normal);
    if (u < 0.0 || v < 0.0 || u + v > steep || t < 0.0)
        return std::nullopt;
    return t / steep;
}

/// The steering wheel's own surfaces, for a text on it to stay on them (the web's `digital-item-fit.ts`)
class WheelSurfaces {
public:
    WheelSurfaces(const Model& model, const ThreeTree& tree, std::span<const std::size_t> objects, const Matrix& wheel)
        : wheel_(wheel) {
        for (const std::size_t o : objects) {
            const ThreeObject& object = tree.objects[o];
            if (!object.mesh)
                continue;
            // Its mesh as it is by now
            const MeshPart& part = model.meshes[*model.nodes[*object.node].mesh].parts[object.part];
            const Material material = part.material ? model.materials[*part.material] : Material{};
            // Glass over a screen is looked through
            if (material.alphaMode != AlphaMode::Blend)
                meshes_.push_back({&part, inverted(object.world), !material.doubleSided});
        }
    }

    /// The text, or a smaller one that stands on the surface under its digits
    DashText fitted(const DashText& text) const {
        const DashText::Font font = text.metrics();
        const double bottom = text.position[1] + font.lift * text.size;
        const double top = text.position[1] + (font.lift + font.digitHeight) * text.size;
        const double middle = (bottom + top) / 2.0;
        const std::optional<double> depth = under(text, middle);
        if (!depth)
            return text;
        const auto same = [&](double y) {
            const std::optional<double> there = under(text, y);
            return there && std::abs(*there - *depth) <= 0.002 + 0.1 * std::abs(y - middle);
        };
        const auto edge = [&](double end) {
            double good = middle;
            for (int i = 1; i <= 8; i++) {
                const double y = middle + (end - middle) * i / 8.0;
                if (same(y)) {
                    good = y;
                    continue;
                }
                // It ends between the last step on it and this one
                double bad = y;
                for (int k = 0; k < 5; k++) {
                    const double half = (good + bad) / 2.0;
                    (same(half) ? good : bad) = half;
                }
                return good;
            }
            return end;
        };
        const double low = edge(bottom);
        const double high = edge(top);
        const double height = top - bottom;
        if (!(height > 0.0) || high - low >= 0.85 * height)
            return text;
        DashText out = text;
        out.size = text.size * std::max(0.1, (high - low) / height);
        out.position[1] = (low + high) / 2.0 - (font.lift + font.digitHeight / 2.0) * out.size;
        return out;
    }

private:
    struct Surface {
        const MeshPart* part;
        Matrix fromWorld;
        bool frontOnly;
    };

    /// How far behind the text's place its screen lies, at a height on its node
    std::optional<double> under(const DashText& text, double y) const {
        constexpr double kBefore = 0.004;
        constexpr double kBehind = 0.015;
        const Matrix world = multiply(wheel_, text.frame);
        const double x = text.middle();
        const Vector3 from = transformed({x, y, text.position[2] - kBefore}, world);
        const Vector3 to = transformed({x, y, text.position[2] + kBehind}, world);
        const double length = lcd::length(to - from);
        if (!(length > 0.0))
            return std::nullopt;
        double nearest = std::numeric_limits<double>::infinity();
        for (const Surface& surface : meshes_) {
            const Vector3 start = transformed(from, surface.fromWorld);
            const Vector3 along = transformed(to, surface.fromWorld) - start;
            const auto at = [&](std::size_t i) {
                const std::array<float, 3>& p = surface.part->vertices[surface.part->indices[i]].position;
                return Vector3{p[0], p[1], p[2]};
            };
            for (std::size_t i = 0; i + 2 < surface.part->indices.size(); i += 3)
                if (const std::optional<double> share = met(start, along, at(i), at(i + 1), at(i + 2), surface.frontOnly))
                    nearest = std::min(nearest, *share);
        }
        return nearest <= 1.0 ? std::optional(nearest * (kBefore + kBehind) - kBefore) : std::nullopt;
    }

    Matrix wheel_;
    std::vector<Surface> meshes_;
};

/// The LC26's page over the screen: the driver's left is the model's +X
/// @returns false for a mesh without width or height
bool laidOver(MeshPart& part) {
    std::set<std::uint32_t> used(part.indices.begin(), part.indices.end());
    double left = -std::numeric_limits<double>::infinity();
    double right = -left;
    double top = left;
    double bottom = right;
    for (const std::uint32_t i : used) {
        const std::array<float, 3>& p = part.vertices[i].position;
        left = std::max<double>(left, p[0]);
        right = std::min<double>(right, p[0]);
        top = std::max<double>(top, p[1]);
        bottom = std::min<double>(bottom, p[1]);
    }
    if (!(left - right > 0.0) || !(top - bottom > 0.0))
        return false;
    for (const std::uint32_t i : used) {
        Vertex& v = part.vertices[i];
        const double across = (left - v.position[0]) / (left - right);
        const double up = (v.position[1] - bottom) / (top - bottom);
        v.uv = {static_cast<float>((kWheelPageLeft + across * kWheelPageWidth) / kWheelScreen[0]), static_cast<float>(1.0 - up)};
    }
    return true;
}

Vector3 placeOf(const Vertex& v) {
    return {v.position[0], v.position[1], v.position[2]};
}

/// Lays a page's picture over a flat screen: its left to where `right` is least, its upper edge to where `up`
/// is most
/// @returns false for one without width or height
bool laidAlong(MeshPart& part, const Vector3& right, const Vector3& up) {
    constexpr double kNone = std::numeric_limits<double>::infinity();
    double left = kNone, most = -kNone, bottom = kNone, top = -kNone;
    for (const std::uint32_t i : part.indices) {
        const Vector3 p = placeOf(part.vertices[i]);
        left = std::min(left, dot(p, right));
        most = std::max(most, dot(p, right));
        bottom = std::min(bottom, dot(p, up));
        top = std::max(top, dot(p, up));
    }
    if (!(most > left) || !(top > bottom))
        return false;
    for (Vertex& v : part.vertices) {
        const Vector3 p = placeOf(v);
        v.uv = {static_cast<float>((dot(p, right) - left) / (most - left)),
                static_cast<float>(1.0 - (dot(p, up) - bottom) / (top - bottom))};
    }
    return true;
}

/// The same for a screen turned towards the driver, who looks along +Z
bool laidFacing(MeshPart& part) {
    if (part.indices.size() < 3)
        return false;
    const Vector3 a = placeOf(part.vertices[part.indices[0]]);
    const Vector3 b = placeOf(part.vertices[part.indices[1]]);
    const Vector3 c = placeOf(part.vertices[part.indices[2]]);
    Vector3 facing = normalized(cross(b - a, c - a));
    if (facing.z > 0.0)
        facing = facing * -1.0;
    const Vector3 right = cross({0.0, 1.0, 0.0}, facing);
    if (!(dot(right, right) >= 1e-8))
        return false;
    return laidAlong(part, normalized(right), normalized(cross(facing, normalized(right))));
}

} // namespace

CarDash::CarDash(Model& model, const std::array<double, 2>& revLights, const CarLook::WheelPage* lcd)
    : revLights_(revLights), blinkRpm_(std::numeric_limits<double>::infinity()) {
    const ThreeTree tree = threeTree(model, "car");
    const Json notes = carNotes(model, tree);
    const std::vector<OnBody> onBody = partsOnBody(tree);
    const auto partOf = [&](std::size_t o) -> std::optional<Place> {
        const ThreeObject& object = tree.objects[o];
        return object.mesh ? std::optional(Place{*object.node, object.part}) : std::nullopt;
    };
    const auto pieceOf = [&](const Place& at) -> MeshPart& { return model.meshes[*model.nodes[at.node].mesh].parts[at.part]; };
    const auto unlit = [&](const Place& at) {
        const std::optional<std::size_t>& material = pieceOf(at).material;
        return material && model.materials[*material].unlit;
    };
    const auto hangsFrom = [&](std::size_t o, std::size_t from) {
        std::optional<std::size_t> at = o;
        while (at && *at != from)
            at = tree.objects[*at].parent;
        return at.has_value();
    };
    // A node may share its mesh with others: one that is changed gets its own
    std::set<std::size_t> own;
    const auto changed = [&](const Place& at) -> MeshPart& {
        if (own.insert(at.node).second) {
            Mesh copy = model.meshes[*model.nodes[at.node].mesh];
            for (MeshPart& part : copy.parts)
                part.geometry.clear();
            model.meshes.push_back(std::move(copy));
            model.nodes[at.node].mesh = model.meshes.size() - 1;
        }
        return pieceOf(at);
    };
    const auto addTexture = [&](Image picture, bool mipmaps) {
        model.images.push_back(std::move(picture));
        model.textures.push_back({model.images.size() - 1, Wrap::Clamp, Wrap::Clamp, true, mipmaps});
        return model.textures.size() - 1;
    };
    const auto addMaterial = [&](Material material) {
        model.materials.push_back(std::move(material));
        return model.materials.size() - 1;
    };
    const auto blank = [](int width, int height) {
        return Image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
    };
    /// The meshes that a list means by their nodes' names or their materials'
    const auto meant = [&](const std::vector<std::string>& nodes, const std::vector<std::string>& materials) {
        std::set<std::string> keys;
        for (const std::string& name : nodes)
            for (std::string& key : nameKeys(name))
                keys.insert(std::move(key));
        std::vector<Place> out;
        for (const OnBody& at : onBody) {
            const std::optional<Place> place = partOf(at.object);
            if (!place)
                continue;
            const std::optional<std::size_t>& material = pieceOf(*place).material;
            const bool byMaterial = material && !model.materials[*material].name.empty() &&
                                    std::ranges::any_of(materials, [&](const std::string& name) {
                                        return lowerCase(name) == lowerCase(model.materials[*material].name);
                                    });
            if (byMaterial || (!keys.empty() && std::ranges::any_of(keysUpTo(tree, at.object, at.top), [&](const std::string& key) {
                                   return keys.contains(key);
                               })))
                out.push_back(*place);
        }
        return out;
    };

    const Json effects = effectsIn(notes);
    const Json instruments = effects.contains("instruments") ? effects["instruments"] : Json::object();
    for (const Json& entry : entriesIn(instruments, "needles")) {
        static const std::vector<std::pair<std::string, Needle::Shows>> kKinds{
            {"speed", Needle::Shows::Speed},    {"rpm", Needle::Shows::Revs},     {"fuel", Needle::Shows::Fuel},
            {"water_temp", Needle::Shows::Water}, {"oil_temp", Needle::Shows::Oil}, {"turbo", Needle::Shows::Boost},
            {"gear", Needle::Shows::Gear}};
        const auto kind = std::ranges::find(kKinds, textIn(entry, "kind"), &std::pair<std::string, Needle::Shows>::first);
        const std::string name = textIn(entry, "node");
        if (kind == kKinds.end() || name.empty())
            continue;
        Needle needle{.shows = kind->second, .node = 0, .rest = {}, .axis = {0.0, 0.0, 1.0}, .curve = {}};
        // As it is written, or else as any of its names
        auto found = std::ranges::find_if(onBody, [&](const OnBody& at) { return tree.objects[at.object].name == name; });
        if (found == onBody.end()) {
            const std::vector<std::string> keys = nameKeys(name);
            found = std::ranges::find_if(onBody, [&](const OnBody& at) {
                return std::ranges::any_of(keysUpTo(tree, at.object, at.object),
                                           [&](const std::string& key) { return std::ranges::find(keys, key) != keys.end(); });
            });
        }
        if (found == onBody.end() || !tree.objects[found->object].node)
            continue;
        needle.node = *tree.objects[found->object].node;
        needle.rest = takenApart(model.nodes[needle.node].local);
        if (const std::optional<Three> axis = threeIn(entry, "axis"))
            if (const Vector3 said{(*axis)[0], (*axis)[1], (*axis)[2]}; dot(said, said) >= 1e-8)
                needle.axis = said * (1.0 / length(said));
        if (entry.contains("curve") && entry["curve"].is_array())
            for (const Json& point : entry["curve"])
                if (point.is_array() && point.size() == 2 && point[0].is_number() && point[1].is_number() &&
                    (needle.curve.empty() || point[0].get<double>() > needle.curve.back()[0]))
                    needle.curve.push_back({point[0].get<double>(), point[1].get<double>()});
        if (needle.curve.size() < 2) {
            const auto low = numberIn(entry, "minValue"), high = numberIn(entry, "maxValue");
            const auto from = numberIn(entry, "minAngleDeg"), to = numberIn(entry, "maxAngleDeg");
            if (!low || !high || !from || !to)
                continue;
            needle.curve = {{*low, *from}, {*high, *to}};
        }
        needles_.push_back(std::move(needle));
    }
    for (const Json& entry : entriesIn(instruments, "indicators")) {
        const std::string node = textIn(entry, "node");
        const std::string material = textIn(entry, "material");
        const std::optional<Three> said = threeIn(entry, "color");
        if (!said)
            continue;
        std::vector<std::pair<Place, PartGlow::Through>> places;
        for (const Place& place : meant(node.empty() ? std::vector<std::string>{} : std::vector{node},
                                        material.empty() ? std::vector<std::string>{} : std::vector{material}))
            // The web gives an unlit one a plain material
            places.push_back({place, unlit(place) ? PartGlow::Through::Nothing : PartGlow::Through::Emissive});
        const double most = std::max({1.0, (*said)[0], (*said)[1], (*said)[2]});
        if (!places.empty())
            warnings_.push_back({CarSignal::in(entry),
                                 times(linear({(*said)[0] / most, (*said)[1] / most, (*said)[2] / most}),
                                       numberIn(entry, "intensity").value_or(2.0) * most),
                                 numberIn(entry, "blinkHz").value_or(0.0), places});
    }

    for (const Json& entry : entriesIn(effects, "odometers")) {
        const std::optional<Odometer> odometer = Odometer::in(entry);
        const std::string node = textIn(entry, "node");
        if (!odometer || node.empty())
            continue;
        for (const Place& place : meant({node}, {})) {
            const std::optional<std::size_t> material = pieceOf(place).material;
            const std::optional<std::size_t> texture = material ? model.materials[*material].baseColorTexture : std::nullopt;
            if (!texture)
                continue;
            auto dial = std::ranges::find(dials_, *texture, &Dial::texture);
            if (dial == dials_.end()) {
                // A copy of the picture to paint on, for this part alone
                const Image picture = model.images[model.textures[*texture].image];
                if (picture.packing != Image::Packing::Rgba)
                    continue;
                Texture like = model.textures[*texture];
                model.images.push_back(picture);
                like.image = model.images.size() - 1;
                model.textures.push_back(like);
                Material painted = model.materials[*material];
                painted.baseColorTexture = model.textures.size() - 1;
                changed(place).material = addMaterial(std::move(painted));
                dials_.push_back({model.textures.size() - 1, picture, {}});
                dial = dials_.end() - 1;
            }
            // Its node may have several meshes with this picture
            if (dial->odometers.empty() || dial->odometers.back().window != odometer->window)
                dial->odometers.push_back(*odometer);
        }
    }

    const auto topOf = [&](const char* name) -> std::optional<std::size_t> {
        const auto found = std::ranges::find_if(onBody, [&](const OnBody& at) {
            return at.object == at.top && tree.objects[at.object].name == name;
        });
        return found == onBody.end() ? std::nullopt : std::optional(found->object);
    };
    const std::optional<std::size_t> body = topOf("BODY");
    const auto firstOf = [&](const char* material) -> std::optional<Place> {
        for (const OnBody& at : onBody)
            if (const std::optional<Place> place = partOf(at.object);
                place && pieceOf(*place).material &&
                model.materials[*pieceOf(*place).material].name == material)
                return place;
        return std::nullopt;
    };
    // Dark glass, lit by its page
    const auto screenOf = [&](Material glass, DashLayout layout) {
        const std::array<int, 2> pixels = sheetOf(layout).pixels;
        const std::size_t texture = addTexture(blank(pixels[0], pixels[1]), false);
        glass.baseColorTexture.reset();
        glass.baseColor = {0.02, 0.02, 0.025, 1.0};
        glass.emissiveTexture = texture;
        glass.emissive = {1.0, 1.0, 1.0};
        glass.roughness = 0.18;
        glass.metallic = 0.0;
        return std::pair{texture, addMaterial(std::move(glass))};
    };
    for (const char* name : {kAmgScreen, kLcGt3Screen}) {
        const std::optional<Place> place = dash_ ? std::nullopt : firstOf(name);
        if (!place || model.materials[*pieceOf(*place).material].unlit)
            continue;
        MeshPart laid = pieceOf(*place);
        if (!(name == kAmgScreen ? laidAlong(laid, {-1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}) : laidFacing(laid)))
            continue;
        const auto [texture, material] = screenOf(model.materials[*laid.material], DashLayout::Ddu);
        laid.material = material;
        laid.geometry.clear();
        changed(*place) = std::move(laid);
        dash_ = DashScreen{DashLayout::Ddu, texture, *place};
    }
    if (body && !dash_ && firstOf(kBmwScreen)) {
        // A copy of the photo's triangles, a little before them
        const Matrix toBody = inverted(tree.objects[*body].world);
        MeshPart page;
        for (const OnBody& at : onBody) {
            const std::optional<Place> place = at.top == *body ? partOf(at.object) : std::nullopt;
            if (!place || !pieceOf(*place).material ||
                model.materials[*pieceOf(*place).material].name != kBmwScreen)
                continue;
            const MeshPart& from = pieceOf(*place);
            const Matrix there = multiply(toBody, tree.objects[at.object].world);
            for (std::size_t i = 0; i + 2 < from.indices.size(); i += 3) {
                std::array<Vector3, 3> corners;
                bool inPhoto = true;
                for (std::size_t k = 0; k < 3; k++) {
                    const Vertex& v = from.vertices[from.indices[i + k]];
                    inPhoto = inPhoto && v.uv[0] >= kBmwPicture[0] && v.uv[0] <= kBmwPicture[2] &&
                              v.uv[1] >= kBmwPicture[1] && v.uv[1] <= kBmwPicture[3];
                    corners[k] = transformed(placeOf(v), there);
                }
                const Vector3 middle = (corners[0] + corners[1] + corners[2]) * (1.0 / 3.0);
                if (!inPhoto || middle.x < kBmwLow.x || middle.y < kBmwLow.y || middle.z < kBmwLow.z ||
                    middle.x > kBmwHigh.x || middle.y > kBmwHigh.y || middle.z > kBmwHigh.z)
                    continue;
                Vector3 facing = normalized(cross(corners[1] - corners[0], corners[2] - corners[0]));
                if (dot(facing, kBmwEye - middle) < 0.0) {
                    facing = facing * -1.0;
                    std::swap(corners[1], corners[2]);
                }
                for (const Vector3& corner : corners) {
                    const Vector3 p = corner + facing * kBmwLift;
                    page.indices.push_back(static_cast<std::uint32_t>(page.vertices.size()));
                    page.vertices.push_back(
                        {{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)},
                         {static_cast<float>(facing.x), static_cast<float>(facing.y),
                          static_cast<float>(facing.z)},
                         {}});
                }
            }
        }
        if (!page.indices.empty() && laidAlong(page, {-1.0, 0.0, 0.0}, {0.0, 1.0, 0.0})) {
            const auto [texture, material] = screenOf({}, DashLayout::Bmw);
            page.material = material;
            model.meshes.push_back({"LIVE_DASH_SCREEN", {}, {std::move(page)}});
            const std::size_t host = *tree.objects[*body].node;
            Node node;
            node.name = "LIVE_DASH_SCREEN";
            node.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            node.parent = host;
            node.mesh = model.meshes.size() - 1;
            model.nodes.push_back(std::move(node));
            model.nodes[host].children.push_back(model.nodes.size() - 1);
            dash_ = DashScreen{DashLayout::Bmw, texture, {model.nodes.size() - 1, 0}};
        }
    }
    if (const std::optional<Place> strip = firstOf(kAmgLights)) {
        // One mesh: each lens becomes a part of its own, cut where the corners leave a gap across the strip
        MeshPart all = pieceOf(*strip);
        std::vector<double> across;
        for (const Vertex& v : all.vertices)
            across.push_back(v.position[0]);
        std::ranges::sort(across, std::greater{});
        std::vector<double> starts;
        for (std::size_t i = 0; i < across.size(); i++)
            if (i == 0 || across[i - 1] - across[i] > kLensGap)
                starts.push_back(across[i]);
        Mesh& mesh = [&]() -> Mesh& {
            changed(*strip);
            return model.meshes[*model.nodes[strip->node].mesh];
        }();
        for (std::size_t lens = 0; lens < starts.size(); lens++) {
            MeshPart part = all;
            part.geometry.clear();
            part.indices.clear();
            for (std::size_t i = 0; i + 2 < all.indices.size(); i += 3) {
                const double x = all.vertices[all.indices[i]].position[0];
                if (x <= starts[lens] + 1e-6 && (lens + 1 == starts.size() || x > starts[lens + 1] + 1e-6))
                    part.indices.insert(part.indices.end(),
                                        all.indices.begin() + static_cast<std::ptrdiff_t>(i),
                                        all.indices.begin() + static_cast<std::ptrdiff_t>(i) + 3);
            }
            Material glass;
            glass.name = kAmgLights;
            glass.unlit = true;
            glass.doubleSided = true;
            glass.baseColor = {0.0, 0.0, 0.0, 1.0};
            part.material = addMaterial(std::move(glass));
            if (lens == 0) {
                mesh.parts[strip->part] = std::move(part);
                lenses_.push_back(*strip);
            } else {
                mesh.parts.push_back(std::move(part));
                lenses_.push_back({strip->node, mesh.parts.size() - 1});
            }
        }
    }

    const std::optional<std::size_t> wheel = topOf("STEER");
    if (!wheel)
        return;
    std::vector<std::size_t> onWheel;
    for (const OnBody& at : onBody)
        if (at.top == *wheel)
            onWheel.push_back(at.object);

    const auto materialNamed = [&](std::size_t o, const std::string& name) {
        const std::optional<Place> place = partOf(o);
        return place && pieceOf(*place).material && model.materials[*pieceOf(*place).material].name == name;
    };
    const auto screen = std::ranges::find_if(onWheel, [&](std::size_t o) { return materialNamed(o, "INT_DISPLAY"); });
    if (screen != onWheel.end()) {
        const Place place = *partOf(*screen);
        const Material plain = model.materials[*pieceOf(place).material];
        MeshPart laid = pieceOf(place);
        if (!plain.unlit && laidOver(laid)) {
            Material lit = plain;
            const std::size_t texture = addTexture(blank(kWheelScreen[0], kWheelScreen[1]), false);
            lit.emissiveTexture = texture;
            lit.emissive = {1.0, 1.0, 1.0};
            laid.material = addMaterial(std::move(lit));
            laid.geometry.clear();
            changed(place) = std::move(laid);
            wheel_ = WheelScreen{texture, place};
            // Assetto Corsa's own page lies over it
            for (const std::size_t o : onWheel)
                if (materialNamed(o, "wheel_lcd"))
                    changed(*partOf(o)).indices.clear();
        }
    }

    const auto pageOn = lcd == nullptr ? onWheel.end() : std::ranges::find_if(onWheel, [&](std::size_t o) {
        return materialNamed(o, lcd->screen);
    });
    if (pageOn != onWheel.end() && !dash_) {
        const Place place = *partOf(*pageOn);
        MeshPart laid = pieceOf(place);
        if (!model.materials[*laid.material].unlit && laidAlong(laid, {-1.0, 0.0, 0.0}, {0.0, 1.0, 0.0})) {
            const auto [texture, material] = screenOf(model.materials[*laid.material], DashLayout::Lmdh);
            laid.material = material;
            laid.geometry.clear();
            changed(place) = std::move(laid);
            dash_ = DashScreen{DashLayout::Lmdh, texture, place};
            for (const std::string& name : lcd->hides)
                for (const std::size_t o : onWheel)
                    if (materialNamed(o, name))
                        changed(*partOf(o)).indices.clear();
        }
    }

    // LED_RPM_0's two meshes
    for (const std::size_t o : onWheel)
        if (materialNamed(o, "vehicle_revs_type1") || materialNamed(o, "indicator_lights")) {
            const Place place = *partOf(o);
            revGlows_.push_back({place, model.materials[*pieceOf(place).material].emissive});
        }

    // Before any text is added
    const WheelSurfaces surfaces(model, tree, onWheel, tree.objects[*wheel].world);
    std::vector<DashText> texts;
    for (const Json& entry : entriesIn(notes, "digitalItems"))
        if (const std::optional<DashText> text = DashText::in(entry); text && (text->onWheel || body))
            texts.push_back(text->onWheel ? surfaces.fitted(*text) : *text);

    if (const Json table = notes.contains("revLeds") ? notes["revLeds"] : Json(); table.is_object()) {
        blinkRpm_ = numberIn(table, "blinkRpm").value_or(blinkRpm_);
        blinkHz_ = numberIn(table, "blinkHz").value_or(blinkHz_);
        for (const Json& entry : entriesIn(table, "leds")) {
            const std::string name = textIn(entry, "node");
            const std::optional<double> rpm = numberIn(entry, "rpm");
            const std::optional<Three> colour = threeIn(entry, "color");
            if (name.empty() || !rpm || !colour)
                continue;
            // On the wheel, or on the body beside it; by the name in the file first
            const auto named = [&](const auto& objects) -> std::optional<std::size_t> {
                for (const std::size_t o : objects)
                    if (tree.objects[o].node && model.nodes[*tree.objects[o].node].name == name)
                        return o;
                for (const std::size_t o : objects)
                    if (tree.objects[o].name == name)
                        return o;
                return std::nullopt;
            };
            std::vector<std::size_t> all;
            std::ranges::transform(onBody, std::back_inserter(all), &OnBody::object);
            const std::optional<std::size_t> onTheWheel = named(onWheel);
            const std::optional<std::size_t> found = onTheWheel ? onTheWheel : named(all);
            if (!found)
                continue;
            ShiftLight light{*rpm, *colour, {}};
            for (const std::size_t o : all)
                if (const std::optional<Place> place = partOf(o); place && hangsFrom(o, *found))
                    light.places.push_back(*place);
            const auto isFirst = [&](const auto& lamp) {
                return lamp.first.node == light.places.front().node && lamp.first.part == light.places.front().part;
            };
            // An unlit one shines only where a warning lamp has given it another material
            if (!light.places.empty() &&
                (!unlit(light.places.front()) ||
                 std::ranges::any_of(warnings_, [&](const WarningLamp& lamp) { return std::ranges::any_of(lamp.places, isFirst); })))
                shiftLights_.push_back(std::move(light));
        }
    }

    for (const DashText& text : texts) {
        const std::array<int, 2> pixels = text.pixels();
        const std::size_t texture = addTexture(blank(pixels[0], pixels[1]), true);
        Material material;
        material.baseColor = {1.0, 1.0, 1.0, text.colour[3]};
        material.baseColorTexture = texture;
        material.alphaMode = AlphaMode::Blend;
        material.unlit = true;
        material.depthBias = 2.0;
        material.depthWrite = false;
        material.drawOrder = 2;
        // Faces the driver, who looks along the node's Z: the picture's left is at +X
        const std::array<double, 2> size = text.metres();
        const double x = text.middle();
        const double bottom = text.position[1] - 0.15 * text.size;
        const double y = bottom + size[1] / 2.0;
        const double z = text.position[2] + text.depth - kLift;
        const auto corner = [&](double right, double down) {
            return Vertex{{static_cast<float>(x + size[0] / 2.0 - right * size[0]), static_cast<float>(y + size[1] / 2.0 - down * size[1]),
                           static_cast<float>(z)},
                          {0.0F, 0.0F, -1.0F},
                          {static_cast<float>(right), static_cast<float>(down)}};
        };
        MeshPart part;
        part.vertices = {corner(0.0, 0.0), corner(0.0, 1.0), corner(1.0, 1.0), corner(1.0, 0.0)};
        part.indices = {0, 1, 2, 0, 2, 3};
        part.material = addMaterial(std::move(material));
        model.meshes.push_back({"AC_ITEM_" + text.type, {}, {std::move(part)}});
        const std::size_t host = *tree.objects[text.onWheel ? *wheel : *body].node;
        Node node;
        node.name = "AC_ITEM_" + text.type;
        node.local = text.frame;
        node.parent = host;
        node.mesh = model.meshes.size() - 1;
        model.nodes.push_back(std::move(node));
        model.nodes[host].children.push_back(model.nodes.size() - 1);
        texts_.push_back({text, texture, {model.nodes.size() - 1, 0},
                          times(linear({text.colour[0], text.colour[1], text.colour[2]}), std::min(2.5, std::max(0.2, text.intensity)))});
    }
}

double CarDash::Needle::at(const CarReadings& car) const {
    const double value = [&] {
        switch (shows) {
        case Shows::Speed:
            return std::max(0.0, car.speedKmh);
        case Shows::Revs:
            return std::max(0.0, car.rpm);
        case Shows::Fuel: {
            const double kg = std::max(0.0, car.fuel);
            // Full or empty, or litres
            return curve.back()[0] <= 1.05 ? std::clamp(kg / kFullTank, 0.0, 1.0) : kg / kFuel;
        }
        case Shows::Water:
            return waterTemperature(car);
        case Shows::Oil:
            return oilTemperature(car);
        case Shows::Boost:
            return std::max(0.0, car.boostBar);
        case Shows::Gear:
            return static_cast<double>(car.gear);
        }
        return 0.0;
    }();
    std::size_t next = 1;
    while (next + 1 < curve.size() && value > curve[next][0])
        next++;
    const auto& [low, from] = curve[next - 1];
    const auto& [high, to] = curve[next];
    const double share = std::abs(high - low) > 1e-6 ? std::clamp((value - low) / (high - low), 0.0, 1.0) : 0.0;
    return from + (to - from) * share;
}

CarDash::Frame CarDash::update(Memory& memory, const DashReadings& now, const CarSurroundings& around, double seconds) const {
    Frame out;
    memory.milliseconds += seconds * 1000.0;
    memory.said.resize(texts_.size());
    memory.driven.resize(dials_.size());
    if (seconds > 0.0)
        memory.kilometres += std::abs(now.car.speedKmh) / 3600.0 * seconds;
    const double ms = memory.milliseconds;
    const double backlight = cabinBacklight(around.sunElevationDeg);
    const auto put = [&](const Place& at, const Three& light, PartGlow::Through through) {
        out.glow.push_back({at.node, at.part, light, through});
    };

    for (const Needle& needle : needles_) {
        const Quaternion turn = aroundAxis(needle.axis, needle.at(now.car) * (std::numbers::pi / 180.0));
        out.needles.push_back({needle.node, placement(needle.rest.position, needle.rest.turn * turn, needle.rest.scale)});
    }
    for (const WarningLamp& lamp : warnings_) {
        const double level = blinksOn(ms / 1000.0, lamp.blinkHz, 0.5, 0.0) ? lamp.signal.level(now.car, around) : 0.0;
        for (const auto& [place, through] : lamp.places)
            put(place, level > 1e-4 ? times(lamp.light, level * backlight) : Three{}, through);
    }
    for (std::size_t i = 0; i < dials_.size(); i++) {
        const Dial& dial = dials_[i];
        std::string said;
        Page page;
        for (const Odometer& odometer : dial.odometers) {
            const std::string figures = odometer.saying(memory.kilometres);
            said += figures + "|";
            for (Stroke& stroke : odometer.page(figures, dial.picture.width, dial.picture.height))
                page.push_back(std::move(stroke));
        }
        if (memory.driven[i] == said)
            continue;
        memory.driven[i] = said;
        out.screens.push_back({dial.texture,
                               dial.picture.width,
                               dial.picture.height,
                               {dial.picture.width, dial.picture.height},
                               std::move(page),
                               &dial.picture});
    }

    if (wheel_) {
        put(wheel_->place, {kWheelScreenLight * backlight, kWheelScreenLight * backlight, kWheelScreenLight * backlight},
            PartGlow::Through::Emissive);
        if (!memory.wheelAt || ms - *memory.wheelAt >= kWheelEvery) {
            memory.wheelAt = ms;
            Page page = wheelPage(now, revLights_, ms, memory.notices.look(now, ms));
            if (memory.wheel != page) {
                memory.wheel = page;
                out.screens.push_back({wheel_->texture, kWheelScreen[0], kWheelScreen[1], kWheelScreen,
                                       std::move(page), nullptr});
            }
        }
    }
    if (dash_) {
        memory.dashSaw.look(now, ms);
        const double light = kDashLight * backlight;
        put(dash_->place, {light, light, light}, PartGlow::Through::Emissive);
        if (!memory.dashAt || ms - *memory.dashAt >= kDashEvery) {
            memory.dashAt = ms;
            Page page = dashPage(dash_->layout, now, revLights_, ms, memory.dashSaw);
            if (memory.dash != page) {
                memory.dash = page;
                const auto [units, pixels] = sheetOf(dash_->layout);
                out.screens.push_back(
                    {dash_->texture, pixels[0], pixels[1], units, std::move(page), nullptr});
            }
        }
    }
    const bool look = !memory.textsAt || ms - *memory.textsAt >= kTextsEvery;
    if (look)
        memory.textsAt = ms;
    for (std::size_t i = 0; i < texts_.size(); i++) {
        const Text& text = texts_[i];
        put(text.place, times(text.light, backlight), PartGlow::Through::Unlit);
        if (!look)
            continue;
        std::string said = text.text.saying(now);
        if (memory.said[i] == said || (!memory.said[i] && said.empty()))
            continue;
        const std::array<int, 2> pixels = text.text.pixels();
        out.screens.push_back({text.texture, pixels[0], pixels[1], pixels, text.text.page(said), nullptr});
        memory.said[i] = std::move(said);
    }
    const double rpm = std::isfinite(now.car.rpm) ? now.car.rpm : 0.0;
    const bool off = rpm >= blinkRpm_ && std::fmod(std::floor(ms / 1000.0 * blinkHz_ * 2.0), 2.0) == 1.0;
    const int lenses = static_cast<int>(lenses_.size());
    const LightRow row = lightRow(rpm, revLights_, lenses, ms, kLensFlash);
    for (int i = 0; i < lenses; i++) {
        const double along = inRow(i, lenses);
        const Three light = std::min(i, lenses - 1 - i) >= row.lit ? Three{0.03, 0.03, 0.035}
                            : row.shift                            ? times({0.15, 0.4, 1.0}, kLens)
                            : along < 0.4                          ? times({0.1, 1.0, 0.25}, kLens)
                            : along < 0.7                          ? times({1.0, 0.75, 0.05}, kLens)
                                                                   : times({1.0, 0.08, 0.06}, kLens);
        put(lenses_[static_cast<std::size_t>(i)], times(light, backlight), PartGlow::Through::Nothing);
    }
    for (const RevGlow& lamp : revGlows_)
        put(lamp.place,
            times(lamp.light, 0.15 + 3.0 * std::clamp((rpm - 8800.0) / (12850.0 - 8800.0), 0.0, 1.0)),
            PartGlow::Through::Nothing);
    for (const ShiftLight& light : shiftLights_)
        for (const Place& place : light.places)
            put(place, rpm >= light.rpm && !off ? times(light.colour, kShiftLight * backlight) : Three{}, PartGlow::Through::Nothing);
    return out;
}

} // namespace lcd
