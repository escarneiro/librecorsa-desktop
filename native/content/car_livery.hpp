#pragma once

#include "content/game_content.hpp"
#include "content/image.hpp"
#include "content/model.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// A mod car's liveries (the web's `CarSkin`s of a ported car): each replaces the colour textures of the materials that
// the model's `skinMaps` name, and may show parts of its own (`partVariants`). The first one is the paint the model is
// made in.

/// The livery kept for each car, by their content ids (the web's `librecorsa.carSkins`)
using CarSkins = std::map<std::string, std::string>;

/// "mod:<package>/<livery>"
std::string skinId(const ContentCar& car, const ManifestSkin& skin);

/// The one of this id, else the car's first (the web's `carSkin`); none for a car without liveries
const ManifestSkin* skinOf(const ContentCar& car, const std::string& id);
/// The one the car wears
const ManifestSkin* wornSkin(const ContentCar& car, const CarSkins& kept);

/// Where a livery's files are (the web's `modSkinDir`)
std::filesystem::path skinFolder(const ContentCar& car, const ManifestSkin& skin);
/// Its picture (the web's `carSkinThumbUrl`): the first's is the car's own. The file may be missing.
std::filesystem::path skinPicture(const ContentCar& car, const ManifestSkin& skin);

/// What to put on the model (the web's `PortedSkin`)
struct Livery {
    std::filesystem::path folder;
    /// The files it has; without a list it has all that the model names
    std::optional<std::vector<std::string>> files;
    /// Which of the model's variant parts it shows
    std::string variant = "base";
};

/// None for the first, which is the model's own paint (the web's `portedSkinFor`)
std::optional<Livery> liveryOf(const ContentCar& car, const ManifestSkin& skin);

/// What of a model its liveries change
struct LiverySlots {
    struct Slot {
        /// In Model::materials
        std::size_t material;
        /// The livery's file that replaces its colour texture
        std::string file;

        bool operator==(const Slot&) const = default;
    };
    struct Part {
        /// In Model::nodes: the part's own, and all that hang from it
        std::vector<std::size_t> nodes;
        /// The liveries' variants that show it
        std::vector<std::string> variants;
    };
    /// (Not "slots": Qt has a macro of that name)
    std::vector<Slot> repainted;
    std::vector<Part> parts;
};

LiverySlots liverySlotsOf(const Model& model);

/// A livery read from its files, ready to go on the model
struct LiveryPaint {
    struct Coat {
        /// In Model::materials
        std::size_t material;
        /// In `images`: its colour texture now, repeating, whatever it had
        std::size_t image;
    };
    /// Each file once
    std::vector<Image> images;
    /// The materials it repaints; the others have the model's own
    std::vector<Coat> coats;
    /// In Model::nodes: not shown with it
    std::vector<std::size_t> hidden;
    /// The files that couldn't be read, whose materials keep the model's own paint
    std::vector<std::string> notes;
};

/// Never throws for a file. Takes a while for large pictures; needs nothing of the model's.
/// @param livery none for the model's own paint
LiveryPaint readLivery(const LiverySlots& of, const std::optional<Livery>& livery);

} // namespace lcd
