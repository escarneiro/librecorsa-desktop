#include "content/car_finish.hpp"

#include "content/three_tree.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <regex>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// A name rule of the web's, letters' case aside
class Words {
public:
    explicit Words(const char* pattern)
        : pattern_(pattern, std::regex::ECMAScript | std::regex::icase | std::regex::optimize) {}
    bool in(const std::string& name) const {
        // The search calls itself for each letter: a mod's name of a million would end the program
        constexpr std::size_t kLongest = 256;
        return std::regex_search(name.size() > kLongest ? name.substr(0, kLongest) : name, pattern_);
    }

private:
    std::regex pattern_;
};

/// What the web takes a material for by its name
struct Names {
    Words paint{"paint|carbody|body|livery|skin"};
    Words interior{"int_|interior|_in\\b|cockpit|seat|belt|cinture"};
    Words cabin{"(?:^|_)int_|interior|_in\\b|cockpit|seat|belt|cinture"};
    Words tyre{"tyre|tire|tread|sidewall|rubber"};
    Words carbon{"carbon|carb|_cf\\b|cockpit_cf"};
    Words mirror{"mirror"};
    Words metal{"chrome|metal|allu|alu\\b|alloy|exhaust|rim|hub|disc|disk|brake|caliper|calliper|spoke|"
                "titanium|steel"};
    Words glass{"glass|windshield|windscreen|visor|clearled|led|lcd|light"};
    Words decal{"decal|sticker|stiker|number|logo|colou?r"};
    Words fabric{
        "seat_?cloth|seat_black|interior_seat|fabric|cloth|alcantara|suede|seat_?belt|harness|cintur"};
    Words brushed{"brush|_alu\\b|\\balu\\b|alumin|titan|steel|exhaust"};
    Words notBrushed{"rim|wheel|hub|dis[ck]|brake|spoke|calip|callip|chrome|mirror"};
    Words windowSticker{"window.*sticker|sticker.*window"};
    Words cabinTrim{"dash|fabric|alcantara|suede|carpet"};
    /// Lit, see-through or a shadow
    Words notTrim{"lcd|screen|display|gauge|monitor|motec|led|light|lamp|glass|shadow|symbol|emissive|mirror|"
                  "^null$|_null$"};
    Words carPaint{"CARPAINT"};

    // car-surface.ts
    Words neverDirty{
        "(?:^|[^a-z])int_|interior|cockpit|seat|belt|harness|cintur|^drv_|driver|helmet|visor|suit|glove|lcd|"
        "display|screen|dash|(?:^|[^a-z])led|lamp|light|lens|mirror|shadow"};
    Words neverDirtyMesh{"driver|helmet|^drv_|contactshadow"};
    Words pane{"glass|glaaass|glss|window|windscreen|windshield|canopy"};
    Words notPane{"light|lamp|lens|led|reverse|indicator|black_glass|sticker|decal|banner"};
    Words innerPane{"(?:^|[_\\s-])(glass_in|glass_int|int_glass\\d*|int_windsh\\w*|int_windscr\\w*|int_"
                    "windows?|internal_glass|"
                    "mat_int_glass\\w*|windsc\\w*_in)(?:$|[_\\s-])"};
    Words sticker{"sticker|decal|banner"};
};

const Names& names() {
    static const Names all;
    return all;
}

/// The AMG GT3 Evo's mirrors came with the placeholder of the program that it was made in
constexpr const char* kMirrorPlaceholder = "WorldGridMaterial";

struct Finish {
    double roughness;
    double clearcoat;
    double clearcoatRoughness;
    double flake;
    double peel;
};
constexpr Finish kSatinPaint{0.55, 0.15, 0.3, 0.8, 0.6};
constexpr Finish kSatinCarbon{0.45, 0.2, 0.3, 0.0, 0.4};

/// No darker than this, a cabin's colour that its picture is multiplied by
constexpr double kTexturedFloor = 0.45;
/// And as much more of what is around it shows in it, at least
constexpr double kCabinReflection = 1.35;
/// Clearer than any tint, for the driver to see through
constexpr double kInnerPane = 0.14;

/// The names of the materials it had in Assetto Corsa; none if the converter noted none
std::optional<std::vector<std::string>> kn5Names(const Json& extras) {
    const auto list = extras.find("kn5");
    if (list == extras.end() || !list->is_array())
        return std::nullopt;
    std::vector<std::string> out;
    for (const Json& name : *list)
        if (name.is_string())
            out.push_back(name.get<std::string>());
    return out;
}

/// Whether its own name says so, or all of those it had
bool allSay(const Material& m, const Json& extras, const Words& words) {
    if (words.in(m.name))
        return true;
    const auto kn5 = kn5Names(extras);
    return kn5 && !kn5->empty() &&
           std::ranges::all_of(*kn5, [&](const std::string& n) { return words.in(n); });
}

bool anySays(const Json& extras, const Words& words) {
    const auto kn5 = kn5Names(extras);
    return kn5 && std::ranges::any_of(*kn5, [&](const std::string& n) { return words.in(n); });
}

/// Three.js's `emissive.getHex() !== 0`: at least 1 of 255 in sRGB
bool shines(const Material& m) {
    return std::ranges::any_of(m.emissive, [](double c) { return c * 12.92 * 255.0 >= 0.5; });
}

/// `isAcCabinTrim`: a converted car's dash, seats and the like, whose pictures were made for a brighter light
bool isCabinTrim(const Material& m, const Json& extras) {
    auto all = kn5Names(extras);
    if (!all || m.alphaMode == AlphaMode::Blend || m.emissiveTexture || shines(m))
        return false;
    all->push_back(m.name);
    return std::ranges::none_of(*all, [](const std::string& n) { return names().notTrim.in(n); }) &&
           std::ranges::any_of(
               *all, [](const std::string& n) { return names().cabin.in(n) || names().cabinTrim.in(n); });
}

void fullReflectance(Material& m) {
    if (!m.specularTexture)
        m.specular = 1.0;
    m.specularColor = {1.0, 1.0, 1.0};
}

void paint(Material& m, const Finish& finish) {
    if (!m.metalnessMapped())
        m.metallic = 0.0;
    if (!m.roughnessMapped())
        m.roughness = finish.roughness;
    m.clearcoat = finish.clearcoat;
    m.clearcoatRoughness = finish.clearcoatRoughness;
    m.clearcoatTexture.reset();
    m.finish.flake = finish.flake;
    m.finish.peel = finish.peel;
    m.physical = true;
}

/// A colour that the converter made darker than its picture needs
void liftColour(Material& m) {
    if (!m.baseColorTexture)
        return;
    const double peak = std::max({m.baseColor[0], m.baseColor[1], m.baseColor[2]});
    if (peak > 0.01 && peak < kTexturedFloor)
        for (std::size_t i = 0; i < 3; i++)
            m.baseColor[i] *= kTexturedFloor / peak;
}

/// Which channels of a picture are a white filler, that says nothing: whether it is rough (green), metal
/// (blue)
struct Fillers {
    bool rough = false;
    bool metal = false;
};

/// The picture's pixels, `width` across and `height` down, each the average of those it covers, as a canvas
/// makes a smaller copy: see-through ones count for less
std::vector<std::uint8_t> shrunk(const Image& image, std::size_t width, std::size_t height) {
    const auto fromWidth = static_cast<std::size_t>(image.width);
    const auto fromHeight = static_cast<std::size_t>(image.height);
    std::vector<std::uint8_t> out(width * height * 4);
    struct Share {
        std::size_t at;
        double weight;
    };
    const auto shares = [](std::size_t i, std::size_t to, std::size_t from) {
        const double scale = static_cast<double>(from) / static_cast<double>(to);
        const double begin = static_cast<double>(i) * scale;
        const double end = begin + scale;
        std::vector<Share> all;
        for (auto at = static_cast<std::size_t>(begin); at < from && static_cast<double>(at) < end; at++) {
            const double weight =
                std::min(end, static_cast<double>(at) + 1.0) - std::max(begin, static_cast<double>(at));
            if (weight > 1e-9)
                all.push_back({at, weight});
        }
        return all;
    };
    std::vector<std::vector<Share>> across;
    for (std::size_t x = 0; x < width; x++)
        across.push_back(shares(x, width, fromWidth));
    for (std::size_t y = 0; y < height; y++) {
        const std::vector<Share> down = shares(y, height, fromHeight);
        for (std::size_t x = 0; x < width; x++) {
            std::array<double, 4> sum{};
            double whole = 0.0;
            for (const Share& row : down)
                for (const Share& column : across[x]) {
                    const std::uint8_t* pixel = &image.pixels[(row.at * fromWidth + column.at) * 4];
                    const double weight = row.weight * column.weight;
                    for (std::size_t c = 0; c < 3; c++)
                        sum[c] += weight * pixel[3] * pixel[c];
                    sum[3] += weight * pixel[3];
                    whole += weight;
                }
            std::uint8_t* pixel = &out[(y * width + x) * 4];
            for (std::size_t c = 0; c < 3 && sum[3] > 0.0; c++)
                pixel[c] = static_cast<std::uint8_t>(std::lround(sum[c] / sum[3]));
            pixel[3] = static_cast<std::uint8_t>(std::lround(sum[3] / whole));
        }
    }
    return out;
}

/// The picture of this texture, if its pixels can be read here (KTX2's are packed: the web can't read them
/// either)
const Image* readable(const Model& model, std::optional<std::size_t> texture) {
    if (!texture)
        return nullptr;
    const Image& image = model.images[model.textures[*texture].image];
    return image.packing == Image::Packing::Rgba && image.width > 0 && image.height > 0 ? &image : nullptr;
}

Fillers fillersOf(const Model& model, const Material& m) {
    const Image* image = readable(model, m.metallicRoughnessTexture);
    if (image == nullptr)
        return {};
    constexpr std::size_t kSide = 32;
    constexpr std::uint8_t kWhite = 240;
    const std::vector<std::uint8_t> pixels = shrunk(*image, kSide, kSide);
    Fillers out{true, true};
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        out.rough = out.rough && pixels[i + 1] > kWhite;
        out.metal = out.metal && pixels[i + 2] > kWhite;
    }
    return out;
}

/// `carSurfaceKind`
CarSurface surfaceOf(const Material& m, const Json& extras, bool hidden) {
    const Names& say = names();
    if (hidden)
        return CarSurface::None;
    if (m.alphaMode == AlphaMode::Blend) {
        const bool pane = say.pane.in(m.name) && !say.notPane.in(m.name) && !allSay(m, extras, say.sticker) &&
                          !allSay(m, extras, say.innerPane);
        return pane ? CarSurface::Glass : CarSurface::None;
    }
    return say.neverDirty.in(m.name) && !m.finish.brushed ? CarSurface::None : CarSurface::Body;
}

bool painted(const Material& m) {
    return m.finish.flake != 0.0 || m.finish.peel != 0.0;
}

/// `cleanPortedCarMaterial` for a car whose converter worked out its finishes (`acFinish`): they stay
/// @returns whether it is a cabin's trim
bool keepFinish(Material& m, const Json& extras) {
    const Names& say = names();
    const bool isPaint = (say.paint.in(m.name) && !say.interior.in(m.name) && !say.glass.in(m.name)) ||
                         anySays(extras, say.carPaint);
    if (isPaint) {
        m.finish.flake = kSatinPaint.flake;
        m.finish.peel = kSatinPaint.peel;
        return false;
    }
    if (m.alphaMode != AlphaMode::Blend && !say.glass.in(m.name) &&
        (say.cabin.in(m.name) || anySays(extras, say.cabin))) {
        liftColour(m);
        // How much of the light around it took in Assetto Corsa
        const auto ambient = extras.at("acFinish").find("ksAmbient");
        const double ks =
            ambient != extras.at("acFinish").end() && ambient->is_number() ? ambient->get<double>() : 0.0;
        m.finish.reflection =
            std::max(kCabinReflection, ks > 0.55 ? std::min(2.0, 1.0 + (ks - 0.5) * 2.0) : 1.0);
    }
    return isCabinTrim(m, extras);
}

/// The rest of `cleanPortedCarMaterial`: by what its name says it is
/// @param hidden set for one that isn't to be drawn
/// @returns whether it is a cabin's trim
bool clean(const Model& model, Material& m, const Json& extras, bool& hidden) {
    const Names& say = names();
    const std::string& name = m.name;
    if (const Fillers fillers = fillersOf(model, m); fillers.metal || fillers.rough) {
        if (fillers.metal)
            m.metallic = 1.0;
        m.metalnessFromTexture = !fillers.metal;
        m.roughnessFromTexture = !fillers.rough;
    }
    const bool ownMetal = m.metalnessMapped();
    const bool ownRough = m.roughnessMapped();
    const auto atLeast = [&](double roughness) {
        if (!ownRough)
            m.roughness = std::max(m.roughness, roughness);
    };
    const auto noMetal = [&] {
        if (!ownMetal)
            m.metallic = 0.0;
    };
    const bool seeThrough = m.alphaMode == AlphaMode::Blend;
    const bool isGlass = say.glass.in(name);

    if (seeThrough && !m.baseColorTexture && say.windowSticker.in(name)) {
        // Without its picture it is a black sheet in every window
        m.baseColor[3] = 0.0;
        hidden = true;
        return false;
    }
    if (name == kMirrorPlaceholder) {
        m.baseColor[0] = m.baseColor[1] = m.baseColor[2] = 0.03;
        m.metallic = 0.0;
        m.roughness = 0.05;
    } else if (isGlass) {
        if (!ownMetal && m.metallic > 0.99)
            m.metallic = 0.0;
    } else if (say.tyre.in(name)) {
        noMetal();
        atLeast(0.75);
    } else if (say.paint.in(name) && !say.interior.in(name)) {
        paint(m, kSatinPaint);
    } else if (say.carbon.in(name)) {
        paint(m, kSatinCarbon);
        if (say.interior.in(name))
            m.clearcoat = 0.1;
    } else if (m.clearcoat > 0.0) {
        // Lacquer, whatever its name
        paint(m, kSatinPaint);
    } else if (say.decal.in(name)) {
        noMetal();
        atLeast(kSatinPaint.roughness);
    } else if (say.mirror.in(name)) {
        // Stays one
    } else if (say.fabric.in(name)) {
        noMetal();
        atLeast(0.75);
        // The fibres' own colour, lighter
        m.finish.nap.emplace();
        for (std::size_t i = 0; i < 3; i++)
            (*m.finish.nap)[i] = m.baseColor[i] + (1.0 - m.baseColor[i]) * 0.35;
        m.physical = true;
    } else if (say.metal.in(name) || say.brushed.in(name)) {
        atLeast(0.15);
        if (say.brushed.in(name) && !say.notBrushed.in(name)) {
            m.finish.brushed = true;
            m.physical = true;
        }
    } else {
        noMetal();
        atLeast(0.3);
    }
    if (m.physical && !isGlass)
        fullReflectance(m);
    if (say.cabin.in(name) && !painted(m) && !seeThrough && !isGlass) {
        liftColour(m);
        m.finish.reflection = kCabinReflection;
    }
    const bool trim = !painted(m) && isCabinTrim(m, extras);
    if (!painted(m) && anySays(extras, say.carPaint)) {
        m.finish.flake = kSatinPaint.flake;
        m.finish.peel = kSatinPaint.peel;
    }
    return trim;
}

double linear(double c) {
    return c <= 0.04045 ? c / 12.92 : js::pow((c + 0.055) / 1.055, 2.4);
}

/// Of each of 256 steps of sRGB
const std::array<double, 256>& linearSteps() {
    static const std::array<double, 256> all = [] {
        std::array<double, 256> out{};
        for (std::size_t i = 0; i < out.size(); i++)
            out[i] = double{static_cast<float>(linear(static_cast<double>(i) / 255.0))};
        return out;
    }();
    return all;
}

/// `liftCabinTrim`: raised to real black, by as much for the whole material
void liftTrim(Model& model, std::size_t material) {
    Material& m = model.materials[material];
    const double brightest = std::max({m.baseColor[0], m.baseColor[1], m.baseColor[2]});
    if (!(brightest > 0.0))
        return;
    std::optional<AlbedoStats> picture = AlbedoStats{1.0, 1.0, 1.0};
    if (m.baseColorTexture) {
        const Image* image = readable(model, m.baseColorTexture);
        if (image == nullptr)
            return;
        std::vector<std::array<double, 2>> uvs;
        for (const Node& node : model.nodes) {
            if (!node.mesh)
                continue;
            for (const MeshPart& part : model.meshes[*node.mesh].parts)
                if (part.material == material && part.uvType != 0)
                    for (const std::uint32_t i : part.indices)
                        uvs.push_back({double{part.vertices[i].uv[0]}, double{part.vertices[i].uv[1]}});
        }
        std::vector<std::uint8_t> mask(kMeasured * kMeasured);
        markCovered(kMeasured, uvs, mask);
        const std::vector<std::uint8_t> pixels = shrunk(*image, kMeasured, kMeasured);
        picture = albedoStats(pixels, mask);
        if (!picture)
            picture = albedoStats(pixels, {});
    }
    if (!picture)
        return;
    const double gain = cabinGain(
        *picture, 0.2126 * m.baseColor[0] + 0.7152 * m.baseColor[1] + 0.0722 * m.baseColor[2], brightest);
    for (std::size_t i = 0; i < 3; i++)
        m.baseColor[i] *= gain;
}

/// By material: only the driver has it, who never gets dirty
std::vector<bool> worn(const Model& model) {
    std::vector<bool> driver(model.materials.size(), false);
    std::vector<bool> others(model.materials.size(), false);
    for (const Node& node : model.nodes) {
        if (!node.mesh)
            continue;
        const Mesh& mesh = model.meshes[*node.mesh];
        auto& by = names().neverDirtyMesh.in(node.name.empty() ? mesh.name : node.name) ? driver : others;
        for (const MeshPart& part : mesh.parts)
            if (part.material)
                by[*part.material] = true;
    }
    for (std::size_t i = 0; i < driver.size(); i++)
        driver[i] = driver[i] && !others[i];
    return driver;
}

} // namespace

std::optional<AlbedoStats> albedoStats(std::span<const std::uint8_t> rgba,
                                       std::span<const std::uint8_t> mask) {
    /// Darker, in sRGB, is an atlas's background
    constexpr double kBackground = 1.5;
    const std::array<double, 256>& steps = linearSteps();
    std::vector<double> all;
    std::vector<double> used;
    for (std::size_t i = 0, pixel = 0; i + 3 < rgba.size(); i += 4, pixel++) {
        if (rgba[i + 3] < 8 || (!mask.empty() && mask[pixel] == 0))
            continue;
        const double light =
            0.2126 * steps[rgba[i]] + 0.7152 * steps[rgba[i + 1]] + 0.0722 * steps[rgba[i + 2]];
        all.push_back(light);
        if (!mask.empty() || 0.2126 * rgba[i] + 0.7152 * rgba[i + 1] + 0.0722 * rgba[i + 2] > kBackground)
            used.push_back(light);
    }
    if (all.empty())
        return std::nullopt;
    std::vector<double>& pick =
        static_cast<double>(used.size()) >= static_cast<double>(all.size()) * 0.02 ? used : all;
    std::ranges::sort(pick);
    const auto at = [&](double share) {
        return pick[std::min(pick.size() - 1,
                             static_cast<std::size_t>(share * static_cast<double>(pick.size())))];
    };
    return AlbedoStats{at(0.5), at(0.9), at(0.99)};
}

void markCovered(std::size_t size, std::span<const std::array<double, 2>> uvs,
                 std::vector<std::uint8_t>& mask) {
    const auto side = static_cast<double>(size);
    const auto mark = [&](const std::array<double, 2>& at) {
        const auto place = [&](double v) {
            return static_cast<std::size_t>(
                std::clamp(std::floor((v - std::floor(v)) * side), 0.0, side - 1.0));
        };
        mask[place(at[1]) * size + place(at[0])] = 1;
    };
    for (std::size_t i = 0; i + 2 < uvs.size(); i += 3) {
        const auto corners = uvs.subspan(i, 3);
        std::array<double, 2> low = corners[0];
        std::array<double, 2> high = corners[0];
        bool finite = true;
        for (const std::array<double, 2>& corner : corners)
            for (std::size_t axis = 0; axis < 2; axis++) {
                finite = finite && std::isfinite(corner[axis]);
                low[axis] = std::min(low[axis], corner[axis]);
                high[axis] = std::max(high[axis], corner[axis]);
            }
        if (!finite)
            continue;
        if (high[0] - low[0] > 1.0 + 1e-6 || high[1] - low[1] > 1.0 + 1e-6) {
            // The picture repeats on it
            std::ranges::fill(mask, std::uint8_t{1});
            return;
        }
        const std::array<double, 2> tile{std::floor(low[0]), std::floor(low[1])};
        const auto at = [&](std::size_t corner, std::size_t axis) {
            return (corners[corner][axis] - tile[axis]) * side;
        };
        const double ax = at(0, 0);
        const double ay = at(0, 1);
        const double bx = at(1, 0);
        const double by = at(1, 1);
        const double cx = at(2, 0);
        const double cy = at(2, 1);
        if ((bx - ax) * (cy - ay) - (cx - ax) * (by - ay) != 0.0) {
            const double last = 2.0 * side - 1.0;
            const auto x0 = static_cast<std::size_t>(std::max(0.0, std::floor(std::min({ax, bx, cx}))));
            const auto x1 = static_cast<std::size_t>(std::min(last, std::ceil(std::max({ax, bx, cx}))));
            const auto y0 = static_cast<std::size_t>(std::max(0.0, std::floor(std::min({ay, by, cy}))));
            const auto y1 = static_cast<std::size_t>(std::min(last, std::ceil(std::max({ay, by, cy}))));
            for (std::size_t y = y0; y <= y1; y++) {
                const double py = static_cast<double>(y) + 0.5;
                for (std::size_t x = x0; x <= x1; x++) {
                    const double px = static_cast<double>(x) + 0.5;
                    const double w0 = (bx - px) * (cy - py) - (cx - px) * (by - py);
                    const double w1 = (cx - px) * (ay - py) - (ax - px) * (cy - py);
                    const double w2 = (ax - px) * (by - py) - (bx - px) * (ay - py);
                    if ((w0 >= 0.0 && w1 >= 0.0 && w2 >= 0.0) || (w0 <= 0.0 && w1 <= 0.0 && w2 <= 0.0))
                        mask[(y % size) * size + x % size] = 1;
                }
            }
        }
        // A sliver still counts
        for (const std::array<double, 2>& corner : corners)
            mark(corner);
    }
}

double cabinGain(const AlbedoStats& picture, double luminance, double brightest) {
    // Real black plastic, leather and cloth reflect 2 to 5 %
    constexpr double kFloor = 0.02;
    constexpr double kOpenCeiling = 0.06;
    constexpr double kMostAlbedo = 0.8;
    constexpr double kMostGain = 32.0;
    constexpr double kNothing = 1e-6;
    const double median = picture.median * luminance;
    const double open = picture.p90 * luminance;
    if (!(median >= 0.0) || !(open >= 0.0) || median >= kFloor || open >= kOpenCeiling)
        return 1.0;
    return std::max(1.0,
                    std::min({kFloor / std::max(median, kNothing), kOpenCeiling / std::max(open, kNothing),
                              kMostAlbedo / std::max(picture.p99 * brightest, kNothing), kMostGain}));
}

void finishCar(Model& model) {
    std::vector<std::size_t> trim;
    const std::vector<bool> driver = worn(model);
    for (std::size_t i = 0; i < model.materials.size(); i++) {
        Material& m = model.materials[i];
        if (m.unlit)
            continue;
        const Json extras = extrasObject(m.extras);
        if (m.alphaMode == AlphaMode::Blend && allSay(m, extras, names().innerPane) && m.baseColor[3] < 0.85)
            m.baseColor[3] = std::min(m.baseColor[3], kInnerPane);
        const auto finish = extras.find("acFinish");
        const bool kept = finish != extras.end() && finish->is_structured();
        bool hidden = false;
        if (kept ? keepFinish(m, extras) : clean(model, m, extras, hidden))
            trim.push_back(i);
        m.finish.surface = surfaceOf(m, extras, hidden);
        m.finish.dirties = m.finish.surface == CarSurface::Body && !driver[i];
    }
    for (const std::size_t i : trim)
        liftTrim(model, i);
}

} // namespace lcd
