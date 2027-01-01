#pragma once

#include "content/mod_manifest.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

// What the content server offers to download (native/packaging/content/downloads.py writes it, the Worker in
// native/packaging/content-server hands it out): `catalogue.json`, taken only with its Ed25519 signature by
// the maintainer's key, whose public half the program carries (packaging/content/catalogue-key.txt). So
// whoever takes the server or its address over can offer nothing but what the maintainer published.

/// A car of a package, as its card shows it before the package is there
struct CatalogueCar {
    /// Its id in the package; the game's is `mod:<package>/<id>`
    std::string id;
    std::string title;
    std::string sub;
    std::string badge;
    std::string classId;
    std::optional<int> year;
    /// Its picture on the server (`previews/<hash>.webp`), or ""
    std::string preview;
};

/// A circuit layout of a package, likewise
struct CatalogueTrack {
    std::string id;
    std::string name;
    std::string layout;
    std::string country;
    std::string city;
    std::string direction;
    double lengthM = 0;
    int turns = 0;
    /// Round the lap from above, in metres: [x, z]
    std::vector<std::array<double, 2>> outline;
};

struct CataloguePackage {
    std::string id;
    std::string name;
    std::string version;
    std::string description;
    ManifestCredit credit;
    /// On the server: `packages/<id>/<first 16 of its sha256>.zip`
    std::string file;
    std::uint64_t bytes = 0;
    /// 64 lowercase hex digits
    std::string sha256;
    /// One of these is empty
    std::vector<CatalogueCar> cars;
    std::vector<CatalogueTrack> tracks;
};

struct Catalogue {
    /// Goes up by one whenever what is listed changes: a lower one than a kept catalogue's is an old one
    std::int64_t published = 0;
    /// By id, each once
    std::vector<CataloguePackage> packages;

    const CataloguePackage* package(std::string_view id) const;
    /// The package with this car or circuit layout, by the game's id (`mod:<package>/<id>`)
    const CataloguePackage* packageOfCar(std::string_view contentId) const;
    const CataloguePackage* packageOfTrack(std::string_view contentId) const;
};

using PublicKey = std::array<std::uint8_t, 32>;

/// 64 hex digits, as catalogue-key.txt has it; none for anything else
std::optional<PublicKey> publicKeyOf(std::string_view hex);

/// Whether `signature` is `key`'s Ed25519 signature of `text`
bool signedBy(std::string_view text, std::span<const std::byte> signature, const PublicKey& key);

struct CatalogueRead {
    /// None when it was refused
    std::optional<Catalogue> catalogue;
    /// Why, for the player
    std::string error;
};

/// A catalogue and its signature as the server gave them: refused unless `key` signed it, unless it reads
/// whole and unless its `published` is at least `atLeast` (the one kept from before). Never throws
CatalogueRead readCatalogue(std::string_view text, std::span<const std::byte> signature, const PublicKey& key,
                            std::int64_t atLeast = 0);

} // namespace lcd
