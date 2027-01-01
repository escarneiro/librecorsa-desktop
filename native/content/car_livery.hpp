#pragma once

#include "content/game_content.hpp"
#include "content/image.hpp"
#include "content/model.hpp"

#include <array>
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

/// What a livery's paint is like (LIVERY_FINISH_PROFILES)
struct PaintFinish {
    double roughness = 0.17;
    double metallic = 0.16;
    double clearcoat = 0.92;
    double clearcoatRoughness = 0.08;
    double specular = 0.42;
    /// How much of the material's own bumps is left
    double bumps = 0.85;
};
/// By a manifest's name for it; gloss for any other
PaintFinish paintFinish(const std::string& name);

/// How a body is painted from five sides (the web's PORTED_PROJECTION and PROCEDURAL_BODY_PROFILES), in the
/// car's space
struct ProjectedPaint {
    /// The box that the atlas's panels show
    std::array<double, 3> low;
    std::array<double, 3> high;
    /// The rear wing is behind the one and above the other, the bonnet ahead of the one and above the other
    double wingRearZ;
    double wingMinY;
    double hoodStartZ;
    double hoodMinY;
    /// Bare carbon is under the one and ahead of the other; 0 for none
    double splitterMaxY = 0.0;
    double splitterMinZ = 99.0;
    /// Faces seen from behind are painted as if they looked the other way
    bool flips = false;
    /// Painted by the single-seaters' own rules (F1_PROJECTION in the web), which livery.glsl has: nothing
    /// above is used then
    bool formula = false;
    /// Where an atlas may have the rear wing's top: x, y, width and height in shares of the picture
    std::optional<std::array<double, 4>> wingPanel{};
};
/// For a material that is painted so; null for any other
const ProjectedPaint* projectedPaint(const std::string& material);

/// What to put on the model (the web's `PortedSkin`)
struct Livery {
    std::filesystem::path folder;
    /// The files it has; without a list it has all that the model names
    std::optional<std::vector<std::string>> files;
    /// Which of the model's variant parts it shows
    std::string variant = "base";

    /// A picture that is laid on the body from five sides
    struct Atlas {
        std::filesystem::path file;
        PaintFinish finish;
        bool wingPanel = false;
        double carbon = 0.7;
    };
    std::optional<Atlas> atlas{};
    /// Pictures on the body's own paint map: its colours, and what the paint is like
    struct Mapped {
        std::filesystem::path picture;
        std::optional<std::filesystem::path> finish;
    };
    std::optional<Mapped> mapped{};
    /// "#rrggbb": its first three, which a single-seater's driver wears, and its rims'
    std::vector<std::string> colours{};
    std::optional<std::string> rim{};
};

/// None for the first, which is the model's own paint (the web's `portedSkinFor`), unless it has pictures of
/// its own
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
    /// In Model::materials: those that an atlas is laid on, all of one car's, and those on its paint map
    std::vector<std::size_t> projected{};
    const ProjectedPaint* projection = nullptr;
    std::vector<std::size_t> mapped{};
    /// Painted in one of `Livery::colours`: its place there
    struct Plain {
        std::size_t material;
        std::size_t colour;
    };
    std::vector<Plain> plain{};
    std::optional<std::size_t> rims{};
    std::vector<Part> parts;
};

LiverySlots liverySlotsOf(const Model& model);
/// A single-seater's driver, who wears the livery's colours, and its rims: once both are in the model as
/// they stay
void dressDriver(Model& model, LiverySlots& slots);
/// Gives the cabin of a car whose body shares its paint (the M4 GT3) a material of its own, which no livery
/// paints: before `liverySlotsOf`
void keepCabinPaint(Model& model);

/// A livery read from its files, ready to go on the model
struct LiveryPaint {
    struct Coat {
        /// In Model::materials
        std::size_t material;
        /// In `images`: its colour texture now, repeating, whatever it had
        std::size_t image;
        /// In `images`: what its paint is like, point by point, as numbers
        std::optional<std::size_t> finishImage;
        /// None for the material's own
        std::optional<PaintFinish> finish;
        /// None for a picture that lies as the material's own
        const ProjectedPaint* projection = nullptr;
        bool wingPanel = false;
        double carbon = 0.0;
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
