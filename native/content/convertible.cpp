#include "content/convertible.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <regex>
#include <set>

namespace lcd {

namespace {

namespace fs = std::filesystem;

/// The walk through a folder: how deep, and how many entries in all (the launcher's)
constexpr int kDeepest = 8;
constexpr std::size_t kMostEntries = 50'000;
constexpr std::size_t kSettingsHead = 64 * 1024;
/// A text beside a car's folder that goes along with it
constexpr std::uint64_t kTextMost = 1024 * 1024;

std::string lowered(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
    return text;
}
std::string joined(const std::string& folder, const std::string& name) {
    return folder.empty() ? name : name.empty() ? folder : folder + "/" + name;
}
std::string lastOf(const std::string& path) {
    return path.substr(path.rfind('/') + 1);
}
fs::path pathOf(const std::string& utf8) {
    return {std::u8string(utf8.begin(), utf8.end())};
}
std::string textOf(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

class DiskTree final : public FolderTree {
public:
    explicit DiskTree(fs::path folder) : folder_(std::move(folder)) {}

    std::vector<Entry> list(const std::string& folder) override {
        std::vector<Entry> out;
        std::error_code error;
        for (fs::directory_iterator it(folder_ / pathOf(folder), error), end; !error && it != end;
             it.increment(error)) {
            std::error_code none;
            const fs::file_status status = it->symlink_status(none);
            if (!none && (fs::is_directory(status) || fs::is_regular_file(status)))
                out.push_back({textOf(it->path().filename()), fs::is_directory(status)});
        }
        std::ranges::sort(out, {}, &Entry::name);
        return out;
    }
    std::string head(const std::string& file, std::size_t most) override {
        std::ifstream in(folder_ / pathOf(file), std::ios::binary);
        std::string out(most, '\0');
        in.read(out.data(), static_cast<std::streamsize>(most));
        out.resize(static_cast<std::size_t>(in.gcount()));
        return out;
    }

private:
    fs::path folder_;
};

class ArchiveTree final : public FolderTree {
public:
    explicit ArchiveTree(PackageSource& source) : source_(source) {
        for (const auto& [path, size] : source.files()) {
            // An archive may name a file without its folders
            std::string child = path;
            bool folder = false;
            for (;;) {
                const std::size_t cut = child.rfind('/');
                const std::string above = cut == std::string::npos ? "" : child.substr(0, cut);
                if (!children_[above].emplace(lastOf(child), folder).second || above.empty())
                    break;
                child = above;
                folder = true;
            }
        }
    }

    std::vector<Entry> list(const std::string& folder) override {
        std::vector<Entry> out;
        if (const auto it = children_.find(folder); it != children_.end())
            for (const auto& [name, isFolder] : it->second)
                out.push_back({name, isFolder});
        return out;
    }
    std::string head(const std::string& file, std::size_t most) override {
        struct Enough {};
        std::string out;
        try {
            source_.read(file, [&](std::span<const std::byte> piece) {
                out.append(reinterpret_cast<const char*>(piece.data()), piece.size());
                if (out.size() >= most)
                    throw Enough{};
            });
        } catch (const Enough&) {
        } catch (const std::exception&) {
            return {};
        }
        out.resize(std::min(out.size(), most));
        return out;
    }

private:
    PackageSource& source_;
    std::map<std::string, std::map<std::string, bool>> children_;
};

bool leftOut(const std::string& name) {
    return name.starts_with(".") || name == "__MACOSX" || isArchiveJunk(name);
}

/// Whether an archive's name leads to a place in the folder it is unpacked to, on Windows too. Liveries have
/// "#" and the like in theirs, which a package's files may not.
bool staysInside(const std::string& name) {
    if (name.empty() || name.starts_with('/') || name.find_first_of("\\:") != std::string::npos ||
        name.find('\0') != std::string::npos)
        return false;
    for (std::size_t from = 0; from <= name.size();) {
        const std::size_t cut = std::min(name.find('/', from), name.size());
        const std::string part = name.substr(from, cut - from);
        if (part.empty() || part == "." || part == "..")
            return false;
        from = cut + 1;
    }
    return true;
}

/// A tag whose name and one attribute match, in any case, spread over lines or not
bool hasTag(const std::string& text, const std::string& tag, const std::string& attribute,
            const std::string& value) {
    const std::string lower = lowered(text);
    for (std::size_t at = lower.find("<" + tag); at != std::string::npos;
         at = lower.find("<" + tag, at + 1)) {
        const std::string inside = lower.substr(at, lower.find('>', at) - at);
        static const std::regex pair(R"re(\b([a-z]+)\s*=\s*["']([^"']*)["'])re");
        for (std::sregex_iterator it(inside.begin(), inside.end(), pair), end; it != end; ++it)
            if ((*it)[1] == attribute && (*it)[2] == value)
                return true;
    }
    return false;
}

} // namespace

std::unique_ptr<FolderTree> diskTree(const fs::path& folder) {
    return std::make_unique<DiskTree>(folder);
}
std::unique_ptr<FolderTree> archiveTree(PackageSource& source) {
    return std::make_unique<ArchiveTree>(source);
}

bool isCircuitKind(const std::string& kind) {
    return kind.ends_with("-track");
}

Convertible convertibleAt(FolderTree& tree, const std::string& folder) {
    std::vector<std::string> files;
    std::vector<std::string> folders;
    for (FolderTree::Entry& e : tree.list(folder))
        (e.folder ? folders : files).push_back(std::move(e.name));
    const auto named = [](const std::vector<std::string>& names,
                          const std::string& lower) -> const std::string* {
        const auto it = std::ranges::find(names, lower, lowered);
        return it == names.end() ? nullptr : &*it;
    };
    const auto withEnd = [&files](const char* end) {
        std::vector<std::string> out;
        std::ranges::copy_if(files, std::back_inserter(out),
                             [&](const std::string& f) { return lowered(f).ends_with(end); });
        return out;
    };
    const auto fileIn = [&](const std::string& sub, const std::string& lower) {
        return std::ranges::any_of(tree.list(sub), [&](const FolderTree::Entry& e) {
            return !e.folder && lowered(e.name) == lower;
        });
    };
    const auto is = [&](const char* kind, std::string file = {}) {
        return Convertible{folder, lastOf(folder), kind, std::move(file)};
    };
    const bool model = !withEnd(".kn5").empty();

    if (model) {
        const std::string* data = named(folders, "data");
        if (named(files, "data.acd") != nullptr ||
            (data != nullptr && fileIn(joined(folder, *data), "car.ini")))
            return is("ac-car");
    }
    const bool models = std::ranges::any_of(files, [](const std::string& f) {
        const std::string l = lowered(f);
        return l.starts_with("models") && l.ends_with(".ini");
    });
    if (const std::string* ui = named(folders, "ui"); ui != nullptr && (model || models)) {
        const std::string uiFolder = joined(folder, *ui);
        if (fileIn(uiFolder, "ui_track.json") ||
            std::ranges::any_of(tree.list(uiFolder), [&](const FolderTree::Entry& e) {
                return e.folder && fileIn(joined(uiFolder, e.name), "ui_track.json");
            }))
            return is("ac-track");
    }
    for (const std::string& xml : withEnd(".xml")) {
        const std::string head = tree.head(joined(folder, xml), kSettingsHead);
        if (hasTag(head, "params", "type", "trackdef"))
            return is("sd-track");
        if ((!withEnd(".acc").empty() || !withEnd(".ac").empty()) && hasTag(head, "section", "name", "car"))
            return is("sd-car");
    }
    for (const std::string& glb : withEnd(".glb"))
        if (named(files, lowered(glb.substr(0, glb.size() - 4)) + ".json") != nullptr)
            return is("blender-track", glb);
    return {folder, lastOf(folder), {}, {}};
}

std::vector<Convertible> convertiblesIn(FolderTree& tree, const std::string& top, std::size_t most) {
    std::vector<Convertible> out;
    std::size_t looked = 0;
    const std::function<void(const std::string&, int)> walk = [&](const std::string& folder, int depth) {
        if (Convertible found = convertibleAt(tree, folder); !found.kind.empty()) {
            if (folder.empty())
                found.name = top;
            out.push_back(std::move(found));
            return;
        }
        if (depth >= kDeepest || looked >= kMostEntries)
            return;
        const std::vector<FolderTree::Entry> entries = tree.list(folder);
        looked += entries.size();
        for (const FolderTree::Entry& e : entries)
            if (e.folder && !leftOut(e.name) && out.size() < most)
                walk(joined(folder, e.name), depth + 1);
    };
    walk("", 0);
    return out;
}

std::string whatElse(FolderTree& tree) {
    bool model = false;
    bool carData = false;
    bool skins = false;
    bool apps = false;
    bool extension = false;
    bool presets = false;
    bool archive = false;
    std::size_t looked = 0;
    const std::function<void(const std::string&, int)> walk = [&](const std::string& folder, int depth) {
        const std::vector<FolderTree::Entry> entries = tree.list(folder);
        looked += entries.size();
        for (const FolderTree::Entry& e : entries) {
            const std::string l = lowered(e.name);
            const std::string path = joined(folder, e.name);
            if (!e.folder) {
                model = model || l.ends_with(".kn5");
                carData = carData || l == "data.acd" || (l == "car.ini" && lowered(lastOf(folder)) == "data");
                presets = presets || l.ends_with(".cmpreset");
                archive = archive || l.ends_with(".zip") || l.ends_with(".7z") || l.ends_with(".rar");
                continue;
            }
            skins = skins || l == "skins";
            extension = extension || l == "extension";
            presets = presets || l == "content manager";
            apps =
                apps || (l == "apps" && std::ranges::any_of(tree.list(path), [](const FolderTree::Entry& x) {
                             return x.folder && (lowered(x.name) == "lua" || lowered(x.name) == "python");
                         }));
            if (depth < kDeepest && looked < kMostEntries && !leftOut(e.name))
                walk(path, depth + 1);
        }
    };
    walk("", 0);
    if (carData && !model)
        return "It holds a car's data but not its model (.kn5): it is an update for a car. Copy it over that "
               "car's folder, "
               "then convert the car.";
    if (model)
        return "It holds an Assetto Corsa model (.kn5) without what makes it a car (data/ or data.acd) or a "
               "circuit "
               "(ui/ui_track.json): it may be cut short, or need another download.";
    if (archive)
        return "It holds another archive: unpack it first, then choose its folder.";
    if (skins)
        return "It holds liveries (skins/) but no car: copy its skins folder into the car's folder, then "
               "convert the car.";
    if (apps)
        return "It is an Assetto Corsa app (apps/), which runs in Assetto Corsa only: there is no circuit or "
               "car in it.";
    if (extension)
        return "It is an add-on for an Assetto Corsa extension (extension/), which runs in Assetto Corsa "
               "only: there is no "
               "circuit or car in it.";
    if (presets)
        return "It holds Content Manager presets, which LibreCorsa doesn't use: there is no circuit or car "
               "in it.";
    return {};
}

std::string ownNameOf(FolderTree& tree, const Convertible& item) {
    if (item.kind != "ac-car" && item.kind != "ac-track")
        return {};
    const std::string file = item.kind == "ac-car" ? "ui_car.json" : "ui_track.json";
    std::string ui;
    for (const FolderTree::Entry& e : tree.list(item.path))
        if (e.folder && lowered(e.name) == "ui")
            ui = joined(item.path, e.name);
    std::vector<std::string> places{ui};
    if (item.kind == "ac-track")
        for (const FolderTree::Entry& e : tree.list(ui))
            if (e.folder)
                places.push_back(joined(ui, e.name));
    for (const std::string& place : places)
        for (const FolderTree::Entry& e : tree.list(place)) {
            if (e.folder || lowered(e.name) != file)
                continue;
            // Many of these files are no proper JSON (line breaks in their texts): just the name, then
            const std::string text = tree.head(joined(place, e.name), kSettingsHead);
            static const std::regex name(R"re("name"\s*:\s*"([^"\\\r\n]{1,120})")re");
            std::smatch found;
            if (std::regex_search(text, found, name))
                return found[1];
        }
    return {};
}

fs::path unpackConvertible(PackageSource& source, const Convertible& item, const fs::path& folder) {
    const fs::path place = folder / pathOf(item.name.empty() ? "import" : item.name);
    const std::string inside = item.path.empty() ? "" : item.path + "/";
    std::set<std::string> written;
    const auto write = [&](const std::string& path, const std::string& name) {
        if (!staysInside(name))
            return;
        const fs::path to = place / pathOf(name);
        fs::create_directories(to.parent_path());
        std::ofstream out(to, std::ios::binary);
        source.read(path, [&](std::span<const std::byte> piece) {
            out.write(reinterpret_cast<const char*>(piece.data()),
                      static_cast<std::streamsize>(piece.size()));
        });
        out.close();
        if (!out)
            throw std::runtime_error(name + " can't be written: is the disk full?");
        written.insert(lowered(name));
    };
    fs::create_directories(place);
    for (const auto& [path, size] : source.files())
        if (path.starts_with(inside))
            write(path, path.substr(inside.size()));
    // A readme beside the car's folder says what may be done with it
    for (const auto& [path, size] : source.files()) {
        const std::size_t cut = path.rfind('/');
        const std::string above = cut == std::string::npos ? "" : path.substr(0, cut + 1);
        const std::string name = lowered(lastOf(path));
        if (!path.starts_with(inside) && inside.starts_with(above) && size <= kTextMost &&
            !written.contains(name) &&
            (name.ends_with(".txt") || name.ends_with(".md") || name.ends_with(".rtf")))
            write(path, lastOf(path));
    }
    return place;
}

std::vector<fs::path> assettoCorsaFolders(const std::vector<fs::path>& steamFolders) {
    std::vector<fs::path> libraries;
    for (const fs::path& steam : steamFolders) {
        libraries.push_back(steam);
        std::ifstream in(steam / "steamapps" / "libraryfolders.vdf", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        static const std::regex path(R"re("path"\s+"((?:[^"\\]|\\.)*)")re");
        for (std::sregex_iterator it(text.begin(), text.end(), path), end; it != end; ++it) {
            // "D:\\Games"
            std::string plain;
            const std::string raw = (*it)[1];
            for (std::size_t i = 0; i < raw.size(); i++) {
                if (raw[i] == '\\' && i + 1 < raw.size())
                    i++;
                plain += raw[i];
            }
            libraries.push_back(pathOf(plain));
        }
    }
    std::vector<fs::path> out;
    std::set<fs::path> seen;
    for (const fs::path& library : libraries) {
        const fs::path game = library / "steamapps" / "common" / "assettocorsa";
        std::error_code error;
        if (!fs::is_directory(game / "content", error))
            continue;
        // One library by several links
        const fs::path real = fs::canonical(game, error);
        if (!error && seen.insert(real).second)
            out.push_back(real);
    }
    return out;
}

} // namespace lcd
