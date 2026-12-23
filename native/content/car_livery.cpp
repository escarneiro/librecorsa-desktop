#include "content/car_livery.hpp"

#include "content/mod_manifest.hpp"
#include "content/three_tree.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// The extras of the car's own node (the web's `portedCarRoot`): the first with the wheels' centres, else "CAR"
Json carExtras(const Model& model, const ThreeTree& tree) {
    std::optional<std::size_t> car;
    std::optional<std::size_t> named;
    tree.traverse([&](std::size_t o) {
        if (!car && jsTruthy(tree.objects[o].userData, "wheelCentres"))
            car = o;
        if (!named && tree.objects[o].name == "CAR")
            named = o;
    });
    const std::optional<std::size_t> found = car ? car : named;
    if (found)
        return tree.objects[*found].userData;
    return model.scenes.empty() ? Json::object() : tree.objects.front().userData;
}

Image readImage(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("no such file");
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return decodeImage(std::as_bytes(std::span(bytes)));
}

} // namespace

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
    if (car.skins.empty() || car.skins.front().id == skin.id)
        return std::nullopt;
    return Livery{skinFolder(car, skin), skin.files, skin.variant.value_or("base")};
}

LiverySlots liverySlotsOf(const Model& model) {
    LiverySlots out;
    const ThreeTree tree = threeTree(model, "");
    const Json extras = carExtras(model, tree);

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
            out.coats.push_back({slot.material, *at->second});
    }
    return out;
}

} // namespace lcd
