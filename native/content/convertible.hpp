#pragma once

#include "content/mod_store.hpp"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace lcd {

// Another game's circuits and cars, recognised by what their folders hold, as the web's launcher does
// (launcher/imports.go `findItems`, `detectFolder`, `describeUnknown`), for the converter.

/// Folders to look for them in: on the disk, or a zip's
class FolderTree {
public:
    struct Entry {
        std::string name;
        bool folder = false;
    };
    virtual ~FolderTree() = default;
    /// What a folder holds ("" for the top), by name; links left out
    virtual std::vector<Entry> list(const std::string& folder) = 0;
    /// Up to `most` bytes of a file; "" when it can't be read
    virtual std::string head(const std::string& file, std::size_t most) = 0;
};

std::unique_ptr<FolderTree> diskTree(const std::filesystem::path& folder);
/// `source` has to outlive it
std::unique_ptr<FolderTree> archiveTree(PackageSource& source);

/// A circuit or car the converter takes
struct Convertible {
    /// Its folder in the tree, "" for the tree itself
    std::string path;
    /// Its folder's name
    std::string name;
    /// "ac-track", "ac-car", "sd-track", "sd-car" or "blender-track": the importer's
    std::string kind;
    /// The importer's input in the folder, for one that takes a file (a Blender export's .glb)
    std::string file;
};

bool isCircuitKind(const std::string& kind);

/// What a folder is, by its own files; `kind` "" for none
Convertible convertibleAt(FolderTree& tree, const std::string& folder);

/// Those in a tree, at most `most`: one found isn't looked into further. `top` names the tree's own folder.
std::vector<Convertible> convertiblesIn(FolderTree& tree, const std::string& top, std::size_t most = 1000);

/// What a download without any holds instead, in words for the player; "" when nothing tells
std::string whatElse(FolderTree& tree);

/// The name an Assetto Corsa car or circuit gives itself (ui/ui_car.json, ui/ui_track.json), in UTF-8; "" for
/// none
std::string ownNameOf(FolderTree& tree, const Convertible& item);

/// Unpacks one out of an archive into `folder`/<its name>, with the texts its author put on the way down to
/// it, and says where it is. Throws std::runtime_error.
std::filesystem::path unpackConvertible(PackageSource& source, const Convertible& item,
                                        const std::filesystem::path& folder);

/// The Assetto Corsa installed by Steam, looked for in its libraries: folders that have `content`
std::vector<std::filesystem::path>
assettoCorsaFolders(const std::vector<std::filesystem::path>& steamFolders);

} // namespace lcd
