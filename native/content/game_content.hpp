#pragma once

#include "content/content_catalogue.hpp"
#include "content/mod_manifest.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lcd {

// The cars and circuits the menus offer: the built-in content's and those of mod packages in folders of one's own,
// as the web version's registries list them (src/lib/mods/mod-loader.ts, mod-content.ts `modCarDefinition`,
// track-registry.ts `registerModTracks` and `groupVenues`, car-registry.ts `registerModCars`). Field names are the
// web's.

/// A model's credit as the menus show it (the web's `CarCredit` and `TrackCredit`)
struct ContentCredit {
    std::string title;
    std::string author;
    /// The work's page ("" for none)
    std::string url;
    std::optional<std::string> authorUrl;
    std::string license;
    /// "" for none
    std::string licenseUrl;
    std::optional<std::string> note;
};

/// The mod package something comes from (the web's `ModOrigin`)
struct PackageOrigin {
    std::string packageId;
    std::string packageName;
    std::string version;
};

/// A car or circuit that is still on the content server (content_catalogue): the browsers offer it for
/// download
struct ContentOffer {
    std::string packageId;
    /// The package's zip
    std::uint64_t bytes = 0;
    /// A car's picture on the server (`previews/<hash>.webp`), or ""
    std::string preview;
    /// A circuit's lap from above, in metres: [x, z]
    std::vector<std::array<double, 2>> outline;
    /// What the package says of itself
    std::string description;
};

/// A car as the car browser lists it (the web's `CarDefinition`, of a mod car)
struct ContentCar {
    /// "mod:<package>/<car>"
    std::string id;
    /// "f1", "gt3", "proto", "classic" or "road"
    std::string classId;
    std::string title;
    std::string sub;
    std::string badge;
    /// Always "mod" here: the game's own cars aren't in this version
    std::string quality = "mod";
    ContentCredit credit;
    /// The vehicle model that drives it
    std::string physics;
    double year = 0.0;
    std::filesystem::path model;
    /// Its package's folder, where its liveries may be
    std::filesystem::path package;
    /// Its own physics file, changing `physics`'s
    std::optional<std::filesystem::path> physicsFile;
    std::optional<std::vector<std::array<double, 2>>> bodyPlan;
    std::vector<ManifestSkin> skins;
    ManifestSound sound;
    PackageOrigin mod;
    /// Why this version can't drive it yet; none when it can
    std::optional<std::string> notDrivable;
    /// Not here yet: only on the content server
    std::optional<ContentOffer> offer;
};

/// A circuit layout as the circuit browser lists it (the web's `TrackInfo`)
struct ContentTrack {
    /// "mod:<package>/<track>", or the built-in's own ("test_pad")
    std::string id;
    std::string name;
    std::string layout;
    std::string country;
    std::string city;
    double lengthM = 0.0;
    double turns = 0.0;
    std::string direction;
    std::optional<std::string> type;
    /// "original", "sim", "sketchfab" or "mod"
    std::string quality;
    std::optional<std::string> defaultTimeOfDay;
    std::optional<ContentCredit> credit;
    /// Its `track_data.json`
    std::filesystem::path data;
    /// Its package's folder, where the files its data names are; empty for the built-in ones
    std::filesystem::path package;
    std::optional<PackageOrigin> mod;
    /// Not here yet: only on the content server
    std::optional<ContentOffer> offer;
};

/// One venue in the circuit browser: layouts of the same name and country from the same package share a card
struct ContentVenue {
    /// The first layout's id
    std::string id;
    std::string name;
    std::string country;
    std::string city;
    /// "Africa", "Americas", "Asia", "Europe", "Middle East", "Oceania" or "Other"
    std::string region;
    /// Indices into `GameContent::tracks`
    std::vector<std::size_t> layouts;
};

/// A package found, read and checked (the web's `LoadedPackage`)
struct ContentPackage {
    std::string id;
    std::string name;
    std::string version;
    std::filesystem::path folder;
    std::optional<Manifest> manifest;
    /// Why it adds nothing, or what of it was left out
    std::vector<std::string> errors;
    enum class Source {
        /// The player's own folder, where imports go
        Own,
        /// Another folder of packages
        Folder,
        /// What the game downloaded from its content server
        Downloaded,
        BuiltIn,
        /// Other people's, sent with the game
        Shipped
    };
    Source source = Source::Folder;
    /// Switched off it is listed, and adds nothing
    bool enabled = true;
};

struct GameContent {
    /// In the order they were found, each id once
    std::vector<ContentPackage> packages;
    /// The listed cars, in the registry's order
    std::vector<ContentCar> cars;
    /// The listed circuits: the built-in's, then the packages'
    std::vector<ContentTrack> tracks;
    std::vector<ContentVenue> venues;

    const ContentCar* car(const std::string& id) const;
    const ContentTrack* track(const std::string& id) const;
    /// The venue a layout is in
    const ContentVenue* venueOf(const std::string& trackId) const;
};

/// Where content is
struct ContentPlaces {
    /// Folders of mod packages, the first first: a package in two is the first's. Each folder's `_index.json` lists
    /// its packages (`npm run mod -- index` writes one); without it, each folder in it with a `mod.json` is one.
    std::vector<std::filesystem::path> modFolders{};
    /// The player's own folder, after those: every package in it is one, whatever a list there says, as
    /// imports go there. It needn't exist.
    std::optional<std::filesystem::path> own{};
    /// What the game downloaded (content_downloads), after the player's own: an import of theirs counts
    /// first. It needn't exist.
    std::optional<std::filesystem::path> downloaded{};
    /// The built-in content (`test-content` in the repository): mod packages up to three folders down, after the
    /// mod folders', and the Test Pad
    std::optional<std::filesystem::path> builtIn{};
    /// The cars and circuits that come with the program, each a folder with a `mod.json`: after all others, so that a
    /// player's newer copy counts. They can't be switched off.
    std::optional<std::filesystem::path> shipped{};
    /// The ids of packages switched off
    std::set<std::string> off{};
};

/// Finds, reads and checks the packages, and lists what they add. Never throws: what can't be read is a package's
/// errors.
GameContent readGameContent(const ContentPlaces& places);

/// The content and, after it, the cars and circuits of the catalogue's packages that aren't among its
/// packages, each with its `offer`: what the browsers list when the content server can be asked. They can't
/// be driven until they are downloaded; the venues are grouped anew
GameContent withOffers(const GameContent& installed, const Catalogue& catalogue);

/// Whom the game thanks for a car or circuit it comes with
struct ShippedCredit {
    std::string name;
    ManifestCredit credit;
    /// A car, not a circuit
    bool car = false;
};
/// By name. Read from the folder itself: a player's own copy of one takes nobody's credit away.
/// @param shipped as in ContentPlaces
std::vector<ShippedCredit> shippedCredits(const std::filesystem::path& shipped);

/// The built-in content's car and circuit, driven at a first start
inline constexpr const char* kDefaultCarId = "mod:test.pontiac-1958/bonneville-58";
inline constexpr const char* kDefaultTrackId = "test_pad";

/// The car to start with, as the web's `loadCarChoice`: the one kept, if it is listed (and here, can be driven),
/// else the default, else the first that can be driven; none if none can
const ContentCar* startCar(const GameContent& content, const std::optional<std::string>& kept);

/// The circuit to start with, as the web's `loadStoredTrackId`: the one kept, if it is listed, else the default, else
/// the first listed; none if none is
const ContentTrack* startTrack(const GameContent& content, const std::optional<std::string>& kept);

/// The web's `circuitRegion`: by the country's name, "Other" for any not in its table
std::string circuitRegion(const std::string& country);

/// The web's `circuitType`: the track's own type, else "oval" or "street" by its name and layout, else "permanent"
std::string circuitType(const ContentTrack& track);

/// The web's `circuitModder`: the credit's author, else LibreCorsa
std::string circuitModder(const ContentTrack& track);

/// The web's `groupVenues`: same name, country and package, in list order
std::vector<ContentVenue> groupVenues(const std::vector<ContentTrack>& tracks);

} // namespace lcd
