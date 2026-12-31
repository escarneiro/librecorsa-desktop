#include "content/mod_store.hpp"

#include "content/json_numbers.hpp"
#include "content/packed_archive.hpp"
#include "content/whole_file.hpp"

#include <nlohmann/json.hpp>
#include <unicode/locid.h>
#include <unicode/unistr.h>

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <set>
#include <system_error>
#include <unordered_map>

namespace lcd {

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr std::size_t kMostErrors = 50;
/// No package's id starts so, and searches pass such folders by
constexpr const char* kStaging = ".staging-";
constexpr const char* kOld = ".old-";
constexpr const char* kTypes[] = {"glb",  "gltf", "bin", "json", "webp", "png", "jpg",
                                  "jpeg", "ktx2", "ogg", "wav",  "mp3",  "txt", "md"};

/// JavaScript's `toLowerCase`
std::string lowered(const std::string& s) {
    std::string out;
    icu::UnicodeString::fromUTF8(s).toLower(icu::Locale::getRoot()).toUTF8String(out);
    return out;
}

fs::path pathOf(const std::string& utf8) {
    return {std::u8string(utf8.begin(), utf8.end())};
}

std::string textOf(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

bool isPackageFile(const std::string& path) {
    const std::string lower = lowered(path);
    return std::ranges::any_of(kTypes,
                               [&](const char* type) { return lower.ends_with(std::string(".") + type); });
}

class ZipSource : public PackageSource {
public:
    explicit ZipSource(const fs::path& archive) : zip_(archive) {
        for (const ZipEntry& entry : zip_.entries())
            if (!isArchiveJunk(entry.path)) {
                files_.emplace_back(entry.path, entry.size);
                byPath_[entry.path] = &entry;
            }
    }
    void read(const std::string& path, const ByteSink& to) override { zip_.read(*byPath_.at(path), to); }

private:
    ZipFile zip_;
    std::unordered_map<std::string, const ZipEntry*> byPath_;
};

class FolderSource : public PackageSource {
public:
    explicit FolderSource(const fs::path& folder) {
        const std::string name = textOf(folder.filename());
        std::error_code error;
        for (fs::recursive_directory_iterator
                 it(folder, fs::directory_options::skip_permission_denied, error),
             end;
             !error && it != end && files_.size() <= kPackageMostFiles; it.increment(error)) {
            std::error_code none;
            if (!it->is_regular_file(none))
                continue;
            const std::string path = name + "/" + textOf(it->path().lexically_relative(folder));
            if (isArchiveJunk(path))
                continue;
            files_.emplace_back(path, it->file_size(none));
            byPath_[path] = it->path();
        }
        if (error)
            throw std::runtime_error("the folder can't be read: " + error.message());
    }
    void read(const std::string& path, const ByteSink& to) override {
        std::ifstream in(byPath_.at(path), std::ios::binary);
        std::vector<char> piece(256 * 1024);
        while (in) {
            in.read(piece.data(), static_cast<std::streamsize>(piece.size()));
            to(std::as_bytes(std::span(piece.data(), static_cast<std::size_t>(in.gcount()))));
        }
        if (!in.eof())
            throw std::runtime_error(path + ": can't be read");
    }

private:
    std::unordered_map<std::string, fs::path> byPath_;
};

/// A folder that goes when it isn't kept
struct Leftover {
    fs::path path;
    ~Leftover() {
        std::error_code error;
        if (!path.empty())
            fs::remove_all(path, error);
    }
};

[[noreturn]] void refuseWriting(const std::string& path) {
    if (errno == ENOSPC)
        throw std::runtime_error("Not enough storage space for this package");
    throw std::runtime_error(path + ": can't be written");
}

/// The id a folder's mod.json names, or ""
std::string idIn(const fs::path& manifest) {
    const std::optional<std::string> text = contentsOf(manifest, 4 * 1024 * 1024);
    if (!text)
        return {};
    // A broken manifest is passed by while searching
    const Json parsed = Json::parse(jsonWithoutInfinities(*text), nullptr, false);
    const auto id = parsed.is_object() ? parsed.find("id") : parsed.end();
    return id != parsed.end() && id->is_string() && isModPackageId(id->get<std::string>())
               ? id->get<std::string>()
               : std::string();
}

InstallResult refused(std::vector<std::string> errors, std::string foreign = {}) {
    if (errors.size() > kMostErrors)
        errors.resize(kMostErrors);
    return {.manifest = std::nullopt,
            .replaced = false,
            .errors = std::move(errors),
            .foreign = std::move(foreign)};
}

InstallResult install(PackageSource& source, const fs::path& folder) {
    const std::vector<std::string> paths = source.paths();
    const std::optional<std::string> root = packageRoot(paths);
    if (!root) {
        if (const std::string foreign = foreignContent(paths); !foreign.empty())
            return refused(
                {"Not a mod package: it holds another game's circuit or car, or an archive of them"},
                foreign);
        return refused({"No mod.json at the top of the package (or in its one folder)"});
    }
    std::string text;
    try {
        source.read(*root + "mod.json", [&](std::span<const std::byte> piece) {
            text.append(reinterpret_cast<const char*>(piece.data()), piece.size());
        });
    } catch (const ZipError& why) {
        return refused({std::string("mod.json: ") + why.what()});
    }
    // A browser's text has no byte order mark
    if (text.starts_with("\xEF\xBB\xBF"))
        text.erase(0, 3);
    ManifestResult checked = checkModManifest(text);
    if (!checked.manifest)
        return refused(std::move(checked.errors));

    std::vector<std::string> files;
    std::uint64_t total = 0;
    for (const auto& [path, size] : source.files())
        if (path.starts_with(*root)) {
            files.push_back(path.substr(root->size()));
            total += size;
        }
    std::vector<std::string> errors = packageFileProblems(files);
    const std::set<std::string> present(files.begin(), files.end());
    for (const std::string& needed : manifestFiles(*checked.manifest))
        if (!present.contains(needed))
            errors.push_back(needed + ": named in mod.json but not in the package");
    if (files.size() > kPackageMostFiles)
        errors.push_back("the package holds more than " + std::to_string(kPackageMostFiles) + " files");
    if (total > kPackageMostBytes)
        errors.emplace_back("the package is larger than 2 GB");
    if (!errors.empty())
        return refused(std::move(errors));

    const std::string& id = checked.manifest->id;
    fs::create_directories(folder);
    const std::map<std::string, fs::path> installed = packageFolders(folder);
    const auto last = installed.find(id);
    const bool replaced = last != installed.end();
    const fs::path place = replaced ? last->second : folder / id;
    if (replaced && !isInFolder(place, folder))
        return refused({"The installed " + id + " is a link to another folder: remove the link first"});
    std::error_code error;
    if (!replaced && fs::exists(fs::symlink_status(place, error)))
        return refused({"The mods folder has a folder " + id + " that is no package: move it away first"});

    // Beside the others, so that taking its place is a change of name
    const Leftover staging{folder / (kStaging + id)};
    fs::remove_all(staging.path);
    fs::create_directories(staging.path);
    for (const std::string& file : files) {
        const fs::path to = staging.path / pathOf(file);
        fs::create_directories(to.parent_path());
        errno = 0;
        std::ofstream out(to, std::ios::binary);
        source.read(*root + file, [&](std::span<const std::byte> piece) {
            if (!out.write(reinterpret_cast<const char*>(piece.data()),
                           static_cast<std::streamsize>(piece.size())))
                refuseWriting(file);
        });
        out.close();
        if (!out)
            refuseWriting(file);
    }
    if (replaced) {
        const fs::path old = folder / (kOld + id);
        fs::remove_all(old);
        fs::rename(place, old);
        fs::rename(staging.path, place, error);
        if (error) {
            fs::rename(old, place);
            throw std::runtime_error("the new version can't take the old one's place: " + error.message());
        }
        fs::remove_all(old, error);
    } else {
        fs::rename(staging.path, place);
    }
    return {.manifest = std::move(checked.manifest), .replaced = replaced, .errors = {}, .foreign = {}};
}

} // namespace

std::vector<std::string> PackageSource::paths() const {
    std::vector<std::string> out;
    for (const auto& [path, size] : files_)
        out.push_back(path);
    return out;
}

std::unique_ptr<PackageSource> archiveSource(const fs::path& archive) {
    if (!packedKind(archive).empty())
        return packedSource(archive);
    return std::make_unique<ZipSource>(archive);
}
std::unique_ptr<PackageSource> folderSource(const fs::path& folder) {
    return std::make_unique<FolderSource>(folder);
}

std::optional<std::string> packageRoot(const std::vector<std::string>& paths) {
    constexpr std::string_view kEnd = "/mod.json";
    std::optional<std::string> root;
    for (const std::string& p : paths) {
        if (p == "mod.json")
            return "";
    }
    for (const std::string& p : paths) {
        if (!p.ends_with(kEnd) || p.find('/') != p.size() - kEnd.size() ||
            !isSafeModPath(p.substr(0, p.size() - kEnd.size())))
            continue;
        if (root)
            return std::nullopt;
        root = p.substr(0, p.size() - kEnd.size() + 1);
    }
    if (!root || !std::ranges::all_of(paths, [&](const std::string& p) { return p.starts_with(*root); }))
        return std::nullopt;
    return root;
}

std::string foreignContent(const std::vector<std::string>& paths) {
    std::map<std::string, std::set<std::string>> folders;
    for (const std::string& p : paths) {
        const std::string lower = lowered(p);
        const std::size_t cut = lower.rfind('/');
        folders[cut == std::string::npos ? "" : lower.substr(0, cut)].insert(lower.substr(cut + 1));
    }
    const auto has = [&](const std::string& folder, const std::string& name) {
        const auto it = folders.find(folder);
        return it != folders.end() && it->second.contains(name);
    };
    const auto any = [](const std::set<std::string>& names, const auto& is) {
        return std::ranges::any_of(names, is);
    };
    bool car = false;
    bool track = false;
    bool speedDreams = false;
    bool archive = false;
    for (const auto& [folder, names] : folders) {
        const std::string in = folder.empty() ? "" : folder + "/";
        const bool model = any(names, [](const std::string& n) { return n.ends_with(".kn5"); });
        car = car || (model && (names.contains("data.acd") || has(in + "data", "car.ini")));
        const std::string ui = in + "ui";
        // The circuit's own, or a layout's one folder down
        const bool uiTrack = has(ui, "ui_track.json") || std::ranges::any_of(folders, [&](const auto& other) {
                                 return other.first.starts_with(ui + "/") &&
                                        other.first.find('/', ui.size() + 1) == std::string::npos &&
                                        other.second.contains("ui_track.json");
                             });
        const bool models =
            any(names, [](const std::string& n) { return n.starts_with("models") && n.ends_with(".ini"); });
        track = track || ((model || models) && uiTrack);
        speedDreams =
            speedDreams || any(names, [&names](const std::string& n) {
                const std::string stem = n.ends_with(".xml") ? n.substr(0, n.size() - 4) : "";
                return n.ends_with(".xml") && (names.contains(stem + ".acc") || names.contains(stem + ".ac"));
            });
        archive = archive || any(names, [](const std::string& n) {
                      return n.ends_with(".zip") || n.ends_with(".7z") || n.ends_with(".rar");
                  });
    }
    return car ? "ac-car" : track ? "ac-track" : speedDreams ? "sd" : archive ? "archive" : "";
}

std::vector<std::string> packageFileProblems(const std::vector<std::string>& paths) {
    std::vector<std::string> errors;
    std::map<std::string, std::string> folded;
    std::string types;
    for (const char* type : kTypes)
        types += (types.empty() ? "" : ", ") + std::string(type);
    for (const std::string& p : paths) {
        if (!isSafeModPath(p))
            errors.push_back(p + ": not a path a package may use");
        else if (!isPackageFile(p))
            errors.push_back(p + ": not a file type a package may carry (" + types + ")");
        const auto [other, added] = folded.try_emplace(lowered(p), p);
        if (!added && other->second != p)
            errors.push_back(p + " and " + other->second + ": names that differ only in case");
        other->second = p;
    }
    return errors;
}

std::vector<std::string> manifestFiles(const Manifest& m) {
    std::vector<std::string> files;
    const auto add = [&](const std::string& file) {
        if (std::ranges::find(files, file) == files.end())
            files.push_back(file);
    };
    const auto skin = [&](const ManifestSkin& s, const std::string& usual) {
        std::string dir = s.dir.value_or(usual + "skins/" + s.id);
        while (s.dir && dir.ends_with('/'))
            dir.pop_back();
        if (s.atlas)
            add(dir + "/" + *s.atlas);
        for (const std::string& f : s.files.value_or(std::vector<std::string>{}))
            add(dir + "/" + f);
    };
    add("mod.json");
    for (const ManifestTrack& t : m.tracks.value_or(std::vector<ManifestTrack>{}))
        add(t.data);
    for (const ManifestSkin& s : m.skins.value_or(std::vector<ManifestSkin>{}))
        skin(s, "");
    for (const ManifestCar& c : m.cars.value_or(std::vector<ManifestCar>{})) {
        add(c.model);
        if (c.physicsFile)
            add(*c.physicsFile);
        for (const ManifestSkin& s : c.skins.value_or(std::vector<ManifestSkin>{}))
            skin(s, c.model.substr(0, c.model.rfind('/') + 1));
    }
    return files;
}

InstallResult installPackage(PackageSource& source, const fs::path& folder) {
    try {
        return install(source, folder);
    } catch (const std::exception& why) {
        return refused({why.what()});
    }
}

InstallResult installPackageFrom(const fs::path& from, const fs::path& folder) {
    try {
        std::error_code error;
        const std::unique_ptr<PackageSource> source =
            fs::is_directory(from, error) ? folderSource(from) : archiveSource(from);
        return installPackage(*source, folder);
    } catch (const std::exception& why) {
        return refused({why.what()});
    }
}

std::map<std::string, fs::path> packageFolders(const fs::path& root, int most) {
    std::map<std::string, fs::path> found;
    const auto walk = [&](const auto& self, const fs::path& dir, int depth) -> void {
        std::error_code error;
        if (const fs::path manifest = dir / "mod.json"; fs::is_regular_file(manifest, error)) {
            if (const std::string id = idIn(manifest); !id.empty())
                found.try_emplace(id, fs::weakly_canonical(dir, error));
            return;
        }
        if (depth >= most)
            return;
        std::vector<fs::path> subs;
        for (fs::directory_iterator it(dir, error), end; !error && it != end; it.increment(error))
            if (std::error_code none;
                it->is_directory(none) && !textOf(it->path().filename()).starts_with('.'))
                subs.push_back(it->path());
        std::ranges::sort(subs);
        for (const fs::path& sub : subs)
            self(self, sub, depth + 1);
    };
    std::error_code error;
    if (fs::is_directory(root, error))
        walk(walk, root, 0);
    return found;
}

bool isInFolder(const fs::path& package, const fs::path& folder) {
    std::error_code error;
    const fs::path inside =
        fs::weakly_canonical(package, error).lexically_relative(fs::weakly_canonical(folder, error));
    return !error && !inside.empty() && inside != "." && *inside.begin() != "..";
}

} // namespace lcd
