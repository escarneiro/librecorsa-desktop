#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// A mod package's `mod.json`, checked by the web's rules (src/lib/mods/mod-manifest.ts `validateModManifest`): the
// same files are taken or refused, with the same problems in the same words. Field names are the web's.

struct ManifestCredit {
    std::string author;
    /// The mod's page
    std::optional<std::string> url;
    /// The author's own page
    std::optional<std::string> authorUrl;
    std::string license;
    std::optional<std::string> licenseUrl;
    std::optional<std::string> note;
};

/// A circuit: its facts for the menus and its `track_data.json` in the package
struct ManifestTrack {
    std::string id;
    std::string name;
    std::string layout;
    std::string country;
    std::string city;
    double lengthM = 0.0;
    double turns = 0.0;
    /// "clockwise" or "anticlockwise"
    std::string direction;
    /// "permanent", "street", "oval" or "hillclimb"
    std::optional<std::string> type;
    std::string data;
    std::optional<std::string> defaultTimeOfDay;
    std::optional<ManifestCredit> credit;
};

/// A livery: its files' folder in the package, or a painted atlas
struct ManifestSkin {
    std::string id;
    std::string name;
    /// Two or three "#rrggbb"
    std::vector<std::string> swatch;
    std::optional<std::string> dir;
    std::optional<std::vector<std::string>> files;
    std::optional<std::string> atlas;
    std::optional<std::string> finish;
    std::optional<std::string> layout;
    std::optional<std::string> variant;
    // `paint`, which only the packages of LibreCorsa's own cars have (native/packaging/content/pack.py): the
    // web has it in its code
    /// A picture on the car's own paint map, and one of its finish: lacquer in red, roughness in green, metal
    /// in blue
    std::optional<std::string> picture;
    std::optional<std::string> finishPicture;
    /// Or one laid on the body from five sides, its finish (as `finish`), and whether it has a panel of its
    /// own for the rear wing's top
    std::optional<std::string> laidOn;
    std::optional<std::string> laidOnFinish;
    bool wingPanel = false;
    /// How much its darkest places look like bare carbon, 0 to 1 (a painted atlas's 0.7 without)
    std::optional<double> carbon;
    /// "#rrggbb", of a single-seater's rims
    std::optional<std::string> rim;
    /// For a livery of one of the game's cars (the manifest's own `skins`): that car
    std::optional<std::string> car;
};

/// A car's engine sound: a sound bank folder in the package, or one of the game's cars' sound
struct ManifestSound {
    std::optional<std::string> dir;
    double limiterRpm = 0.0;
    std::optional<std::string> car;
};

struct ManifestCar {
    std::string id;
    std::string title;
    std::string sub;
    std::string badge;
    std::string classId;
    double year = 0.0;
    /// The game's vehicle model it drives as, or the one its physics file changes
    std::string physicsModel;
    /// Its own physics file, changing `physicsModel`'s
    std::optional<std::string> physicsFile;
    std::string model;
    std::optional<std::vector<std::array<double, 2>>> bodyPlan;
    std::optional<std::vector<ManifestSkin>> skins;
    ManifestSound sound;
    std::optional<ManifestCredit> credit;
};

struct Manifest {
    std::string id;
    std::string name;
    std::string version;
    std::optional<std::string> description;
    ManifestCredit credit;
    std::optional<std::vector<ManifestTrack>> tracks;
    std::optional<std::vector<ManifestCar>> cars;
    std::optional<std::vector<ManifestSkin>> skins;
};

/// The game's ids a package may name (the web's `modDefinitions`), in the web's order: its messages list them
struct ModKnownIds {
    /// Cars a mod car's sound may borrow
    std::vector<std::string> cars;
    /// Cars a file-based livery may be for
    std::vector<std::string> skinCars;
    /// Cars that take painted atlas liveries
    std::vector<std::string> atlasCars;
    /// Atlas cars that also take the unfolded layout
    std::vector<std::string> unfoldedCars;
    /// Vehicle models a mod car may drive as
    std::vector<std::string> vehicles;
    /// Vehicle models a physics file may change
    std::vector<std::string> physicsBases;
};

/// The web version's (whether or not this version drives them yet)
const ModKnownIds& gameKnownIds();

/// A manifest, or every problem found in it (up to 50), each naming where it is
struct ManifestResult {
    std::optional<Manifest> manifest;
    std::vector<std::string> errors;
};

/// Reads and checks a `mod.json`'s text. Text that isn't JSON gives one problem.
ManifestResult checkModManifest(const std::string& text, const ModKnownIds& known = gameKnownIds());

/// The manifest as the web's JSON.stringify would write its checked copy (fields left out where it has none)
std::string manifestJson(const Manifest& manifest);

/// Whether a path in a package is safe to read (the web's `isSafeModPath`): relative, forward slashes, no `.` or `..`
bool isSafeModPath(const std::string& path);

/// A package's id: "author.name" (the web's `isModPackageId`)
bool isModPackageId(const std::string& id);

/// "mod:<package>/<id>", a car's, circuit's or livery's id outside its package (the web's `parseModContentId`)
bool isModContentId(const std::string& id);

} // namespace lcd
