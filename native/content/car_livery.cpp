#include "content/car_livery.hpp"

#include "content/extfx_values.hpp"
#include "content/formula_car.hpp"
#include "content/mod_manifest.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

Image readImage(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("no such file");
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return decodeImage(std::as_bytes(std::span(bytes)));
}

std::optional<std::array<std::uint8_t, 3>> colourParts(const std::string& text) {
    std::array<std::uint8_t, 3> out{};
    if (text.size() != 7 || text[0] != '#')
        return std::nullopt;
    for (std::size_t i = 0; i < 3; i++) {
        const char* from = text.data() + 1 + 2 * i;
        if (const auto [end, error] = std::from_chars(from, from + 2, out[i], 16);
            error != std::errc{} || end != from + 2)
            return std::nullopt;
    }
    return out;
}

const PaintFinish kGloss{};

/// The lacquer over a paint map's picture, which has no channel left for it (LACQUER_ROUGHNESS)
const PaintFinish kPictured{.roughness = 1.0,
                            .metallic = 1.0,
                            .clearcoat = 1.0,
                            .clearcoatRoughness = 0.05,
                            .specular = 1.0,
                            .bumps = 1.0};

/// The material that wears a paint map (PAINT_MAP_MATERIALS)
constexpr const char* kPaintMapMaterial = "body_paint_primary";

/// The M4 GT3's paint, which its roll cage and cabin have too (BMW_INTERIOR_PAINT_MESH_RE)
constexpr const char* kBmwPaint = "BMWMAT_GT3_EVO_car_paint1";
constexpr std::array kBmwInside{"BMW:D_Body_", "BMW:SM_Interior_", "BMW:SM_Root_"};

} // namespace

PaintFinish paintFinish(const std::string& name) {
    static const std::map<std::string, PaintFinish> known{
        {"gloss", kGloss},
        {"satin", {0.34, 0.18, 0.32, 0.18, 0.24, 0.85}},
        {"matte", {0.62, 0.08, 0.06, 0.48, 0.14, 0.35}},
        {"metallic", {0.24, 0.62, 0.68, 0.11, 0.48, 0.85}},
        {"chrome", {0.18, 0.76, 0.84, 0.07, 0.56, 0.85}},
    };
    const auto found = known.find(name);
    return found == known.end() ? kGloss : found->second;
}

const ProjectedPaint* projectedPaint(const std::string& material) {
    static const ProjectedPaint amg{
        .low = {-1.03, 0.07, -2.28},
        .high = {1.03, 1.25, 2.38},
        .wingRearZ = -1.80,
        .wingMinY = 1.00,
        .hoodStartZ = 0.55,
        .hoodMinY = 0.50,
        .splitterMaxY = 0.185,
        .splitterMinZ = 2.02,
        .wingPanel = std::array{24.0 / 2048.0, 846.0 / 2048.0, 840.0 / 2048.0, 124.0 / 2048.0},
    };
    static const ProjectedPaint bmw{
        .low = {-1.025, 0.05, -2.495},
        .high = {1.025, 1.30, 2.445},
        .wingRearZ = -2.02,
        .wingMinY = 1.00,
        .hoodStartZ = 0.78,
        .hoodMinY = 0.50,
    };
    static const ProjectedPaint lmdh{
        .low = {-1.01, 0.20, -2.41},
        .high = {1.01, 1.16, 2.69},
        .wingRearZ = -1.94,
        .wingMinY = 0.85,
        .hoodStartZ = 1.25,
        .hoodMinY = 0.40,
        .flips = true,
    };
    static const ProjectedPaint formula{.low = {-0.95, 0.0, -2.75},
                                        .high = {0.95, 1.15, 2.85},
                                        .wingRearZ = 0.0,
                                        .wingMinY = 0.0,
                                        .hoodStartZ = 0.0,
                                        .hoodMinY = 0.0,
                                        .formula = true};
    static const std::map<std::string, const ProjectedPaint*> known{
        {kPaintZones[0], &formula}, {kPaintZones[1], &formula},
        {kPaintZones[2], &formula}, {"MI_Mercedes_AMG_GT3_Evo_Livery", &amg},
        {kBmwPaint, &bmw},          {"paint_primary", &lmdh},
        {"paint_accent", &lmdh},    {"paint_secondary", &lmdh},
    };
    const auto found = known.find(material);
    return found == known.end() ? nullptr : found->second;
}

std::string skinId(const ContentCar& car, const ManifestSkin& skin) {
    return "mod:" + car.mod.packageId + "/" + skin.id;
}

const ManifestSkin* skinOf(const ContentCar& car, const std::string& id) {
    if (car.skins.empty())
        return nullptr;
    const auto found = std::ranges::find_if(car.skins, [&](const ManifestSkin& s) { return skinId(car, s) == id; });
    return found == car.skins.end() ? &car.skins.front() : &*found;
}

const ManifestSkin* wornSkin(const ContentCar& car, const CarSkins& kept) {
    const auto found = kept.find(car.id);
    return skinOf(car, found == kept.end() ? std::string() : found->second);
}

std::filesystem::path skinFolder(const ContentCar& car, const ManifestSkin& skin) {
    if (!skin.dir)
        return car.model.parent_path() / "skins" / skin.id;
    const std::size_t end = skin.dir->find_last_not_of('/');
    return car.package / skin.dir->substr(0, end == std::string::npos ? 0 : end + 1);
}

std::filesystem::path skinPicture(const ContentCar& car, const ManifestSkin& skin) {
    const bool first = !car.skins.empty() && car.skins.front().id == skin.id;
    return (first ? car.model.parent_path() : skinFolder(car, skin)) / "thumb.webp";
}

std::optional<Livery> liveryOf(const ContentCar& car, const ManifestSkin& skin) {
    if (car.skins.empty() || (car.skins.front().id == skin.id && !skin.laidOn && !skin.picture))
        return std::nullopt;
    Livery out{
        .folder = skinFolder(car, skin), .files = skin.files, .variant = skin.variant.value_or("base")};
    if (skin.laidOn)
        out.atlas =
            Livery::Atlas{car.package / *skin.laidOn, paintFinish(skin.laidOnFinish.value_or("gloss")),
                          skin.wingPanel, skin.carbon.value_or(0.7)};
    if (skin.picture)
        out.mapped = Livery::Mapped{car.package / *skin.picture, std::nullopt};
    if (out.mapped && skin.finishPicture)
        out.mapped->finish = car.package / *skin.finishPicture;
    out.colours = skin.swatch;
    out.rim = skin.rim;
    return out;
}

void keepCabinPaint(Model& model) {
    std::optional<std::size_t> inside;
    for (const Node& node : model.nodes) {
        if (!node.mesh ||
            std::ranges::none_of(kBmwInside, [&](const char* start) { return node.name.starts_with(start); }))
            continue;
        for (MeshPart& part : model.meshes[*node.mesh].parts) {
            if (!part.material || model.materials[*part.material].name != kBmwPaint)
                continue;
            if (!inside) {
                Material own = model.materials[*part.material];
                own.name += "_inside";
                inside = model.materials.size();
                model.materials.push_back(std::move(own));
            }
            part.material = inside;
        }
    }
}

LiverySlots liverySlotsOf(const Model& model) {
    LiverySlots out;
    const ThreeTree tree = threeTree(model, "");
    const Json extras = carNotes(model, tree);

    for (std::size_t m = 0; m < model.materials.size(); m++) {
        const Material& material = model.materials[m];
        if (material.unlit)
            continue;
        if (material.name == kPaintMapMaterial)
            out.mapped.push_back(m);
        const ProjectedPaint* projection = projectedPaint(material.name);
        if (projection == nullptr || (out.projection != nullptr && out.projection != projection))
            continue;
        out.projection = projection;
        out.projected.push_back(m);
    }
    if (out.projection != nullptr && out.projection->formula)
        for (std::size_t m = 0; m < model.materials.size(); m++)
            if (model.materials[m].name == kRimPaint)
                out.rims = m;
    if (const auto maps = extras.find("skinMaps"); maps != extras.end() && maps->is_object()) {
        std::vector<bool> used(model.materials.size(), false);
        for (const Node& node : model.nodes)
            if (node.mesh)
                for (const MeshPart& part : model.meshes[*node.mesh].parts)
                    if (part.material)
                        used[*part.material] = true;
        for (std::size_t m = 0; m < model.materials.size(); m++) {
            const Material& material = model.materials[m];
            const auto file = maps->find(material.name);
            // Materials without light (Three.js's MeshBasicMaterial) aren't repainted
            if (!used[m] || material.unlit || file == maps->end() || !file->is_string() ||
                file->get_ref<const std::string&>().empty())
                continue;
            out.repainted.push_back({m, file->get<std::string>()});
        }
    }
    if (const auto parts = extras.find("partVariants"); parts != extras.end() && parts->is_object()) {
        for (const auto& [name, variants] : parts->items()) {
            std::optional<std::size_t> found;
            tree.traverse([&, &wanted = name](std::size_t o) {
                if (!found && tree.objects[o].name == wanted)
                    found = o;
            });
            if (!found || !variants.is_array())
                continue;
            LiverySlots::Part part;
            for (const Json& variant : variants)
                if (variant.is_string())
                    part.variants.push_back(variant.get<std::string>());
            tree.traverse(*found, [&](std::size_t o) {
                if (const auto node = tree.objects[o].node; node && std::ranges::find(part.nodes, *node) == part.nodes.end())
                    part.nodes.push_back(*node);
            });
            out.parts.push_back(std::move(part));
        }
    }
    return out;
}

void dressDriver(Model& model, LiverySlots& slots) {
    if (slots.projection == nullptr || !slots.projection->formula)
        return;
    if (slots.rims && !model.materials[*slots.rims].baseColorTexture)
        paintPlain(model, *slots.rims);
    static const std::map<std::string, std::size_t> kWears{{"HELMET_PRIMARY", 0},   {"SUIT", 0},
                                                           {"HELMET_SECONDARY", 1}, {"SUIT_TRIM", 1},
                                                           {"GLOVES", 2},           {"HELMET_ACCENT", 2}};
    for (std::size_t m = 0; m < model.materials.size(); m++) {
        const auto found = kWears.find(model.materials[m].name);
        if (found == kWears.end() || model.materials[m].baseColorTexture)
            continue;
        paintPlain(model, m);
        slots.plain.push_back({m, found->second});
    }
}

LiveryPaint readLivery(const LiverySlots& of, const std::optional<Livery>& livery) {
    LiveryPaint out;
    const std::string variant = livery ? livery->variant : "base";
    for (const LiverySlots::Part& part : of.parts)
        if (std::ranges::find(part.variants, variant) == part.variants.end())
            out.hidden.insert(out.hidden.end(), part.nodes.begin(), part.nodes.end());
    if (!livery)
        return out;
    // Where in `images` each file is; none for one that couldn't be read
    std::map<std::string, std::optional<std::size_t>> read;
    for (const LiverySlots::Slot& slot : of.repainted) {
        if (livery->files && std::ranges::find(*livery->files, slot.file) == livery->files->end())
            continue;
        const auto [at, isNew] = read.try_emplace(slot.file);
        if (isNew) {
            try {
                // The name comes from the model: never out of the livery's folder
                if (!isSafeModPath(slot.file))
                    throw std::runtime_error("not a path in the livery's folder");
                out.images.push_back(readImage(livery->folder / slot.file));
                at->second = out.images.size() - 1;
            } catch (const std::exception& e) {
                out.notes.push_back("Livery texture " + (livery->folder / slot.file).string() + ": " + e.what() +
                                    "; the model's own paint stays");
            }
        }
        if (at->second)
            out.coats.push_back({.material = slot.material,
                                 .image = *at->second,
                                 .finishImage = std::nullopt,
                                 .finish = std::nullopt});
    }
    const auto picture = [&](const std::filesystem::path& file) -> std::optional<std::size_t> {
        try {
            out.images.push_back(readImage(file));
            return out.images.size() - 1;
        } catch (const std::exception& e) {
            out.notes.push_back("Livery picture " + file.string() + ": " + e.what() +
                                "; the model's own paint stays");
            return std::nullopt;
        }
    };
    if (livery->atlas && !of.projected.empty()) {
        if (const auto image = picture(livery->atlas->file))
            for (const std::size_t m : of.projected)
                out.coats.push_back({.material = m,
                                     .image = *image,
                                     .finishImage = std::nullopt,
                                     .finish = livery->atlas->finish,
                                     .projection = of.projection,
                                     .wingPanel = livery->atlas->wingPanel && of.projection->wingPanel,
                                     .carbon = livery->atlas->carbon});
    }
    if (livery->mapped && !of.mapped.empty()) {
        if (const auto image = picture(livery->mapped->picture)) {
            const auto finish = livery->mapped->finish ? picture(*livery->mapped->finish) : std::nullopt;
            PaintFinish plain = kGloss;
            plain.bumps = 1.0;
            for (const std::size_t m : of.mapped)
                out.coats.push_back({.material = m,
                                     .image = *image,
                                     .finishImage = finish,
                                     .finish = finish ? kPictured : plain});
        }
    }
    const auto plain = [&](std::size_t material, const std::string& colour) {
        const std::optional<std::array<std::uint8_t, 3>> parts = colourParts(colour);
        if (!parts)
            return;
        Image one;
        one.width = one.height = 1;
        one.pixels = {(*parts)[0], (*parts)[1], (*parts)[2], 255};
        out.images.push_back(std::move(one));
        out.coats.push_back({.material = material,
                             .image = out.images.size() - 1,
                             .finishImage = std::nullopt,
                             .finish = std::nullopt});
    };
    for (const LiverySlots::Plain& slot : of.plain)
        if (slot.colour < livery->colours.size())
            plain(slot.material, livery->colours[slot.colour]);
    if (of.rims && livery->rim)
        plain(*of.rims, *livery->rim);
    return out;
}

} // namespace lcd
