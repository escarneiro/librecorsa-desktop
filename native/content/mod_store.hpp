#pragma once

#include "content/mod_manifest.hpp"
#include "content/zip_file.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// Mod packages put into the player's own folder of them (the web's src/lib/mods/mod-store.ts
// `installPackage`, whose place is the browser's storage): checked whole before anything is kept, in the same
// words.

/// What an import reads from: an archive's entries, or a folder's files
class PackageSource {
public:
    virtual ~PackageSource() = default;
    /// Path in it and size (bytes), junk left out
    const std::vector<std::pair<std::string, std::uint64_t>>& files() const { return files_; }
    std::vector<std::string> paths() const;
    /// Throws std::runtime_error
    virtual void read(const std::string& path, const ByteSink& to) = 0;

protected:
    std::vector<std::pair<std::string, std::uint64_t>> files_;
};

/// A .zip, .7z or .rar, told by what is in it and not by its name. Throws a ZipError
std::unique_ptr<PackageSource> archiveSource(const std::filesystem::path& archive);
/// A folder's files, under the folder's own name as a browser gives them; at most one more than a package may
/// have
std::unique_ptr<PackageSource> folderSource(const std::filesystem::path& folder);

/// The package's root in a source: "" with `mod.json` at its top, or "folder/" for the one folder that holds
/// everything; none without a single root (the web's `packageRoot`)
std::optional<std::string> packageRoot(const std::vector<std::string>& paths);

/// What files without a mod.json are instead (the web's `foreignContent`): "ac-car", "ac-track", "sd",
/// "archive" or ""
std::string foreignContent(const std::vector<std::string>& paths);

/// What is wrong with a package's list of files (the web's `packageFileProblems`)
std::vector<std::string> packageFileProblems(const std::vector<std::string>& paths);

/// Every file a manifest names (the web's `manifestFiles`)
std::vector<std::string> manifestFiles(const Manifest& manifest);

struct InstallResult {
    /// None when it failed
    std::optional<Manifest> manifest;
    /// An installed version of it made way
    bool replaced = false;
    std::vector<std::string> errors;
    /// `foreignContent`
    std::string foreign;
};

/// Checks a package and puts it in `folder` (made if there is none) in place of the one with its id. Until
/// all of it is written it waits beside them, so an update that fails leaves the installed version as it was.
/// Never throws.
InstallResult installPackage(PackageSource& source, const std::filesystem::path& folder);
/// The same from an archive or a folder on the disk
InstallResult installPackageFrom(const std::filesystem::path& from, const std::filesystem::path& folder);

/// The packages in a folder of them, by id: folders with a `mod.json` that names one, up to three down. One
/// that is a link leads out of the folder.
std::map<std::string, std::filesystem::path> packageFolders(const std::filesystem::path& folder,
                                                            int most = 3);

/// Whether `package` is a folder in `folder`, and no link to somewhere else: what may be removed
bool isInFolder(const std::filesystem::path& package, const std::filesystem::path& folder);

} // namespace lcd
