#include "content/game_content.hpp"

#include "content/car_file.hpp"
#include "content/json_numbers.hpp"
#include "content/locale_text.hpp"
#include "content/mod_store.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <system_error>

namespace lcd {

namespace {

using Json = nlohmann::json;
namespace fs = std::filesystem;

constexpr const char* kLibreCorsa = "LibreCorsa";

/// The text of a file, or why it can't be read
std::optional<std::string> textOf(const fs::path& path, std::string& problem) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        problem = "not found";
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    if (!in) {
        problem = "can't be read";
        return std::nullopt;
    }
    return text.str();
}

struct Found {
    std::string id;
    fs::path folder;
    ContentPackage::Source source = ContentPackage::Source::Folder;
};

std::vector<Found> discoverPackages(const fs::path& root) {
    std::vector<Found> out;
    for (auto& [id, folder] : packageFolders(root))
        out.push_back({id, folder});
    return out;
}

/// A folder of packages: as its `_index.json` lists them (the web's `readFolderIndex`), else as found in it
std::vector<Found> packagesIn(const fs::path& folder) {
    std::string problem;
    std::error_code error;
    if (fs::exists(folder / "_index.json", error)) {
        std::vector<Found> out;
        const std::optional<std::string> text = textOf(folder / "_index.json", problem);
        try {
            const Json index = Json::parse(jsonWithoutInfinities(text.value_or("")));
            const auto packages = index.is_object() ? index.find("packages") : index.end();
            if (packages == index.end() || !packages->is_array())
                return {};
            for (const Json& p : *packages)
                if (const auto id = p.is_object() ? p.find("id") : p.end();
                    id != p.end() && id->is_string() && isModPackageId(id->get<std::string>()))
                    out.push_back({id->get<std::string>(), folder / id->get<std::string>()});
        } catch (const Json::exception&) {
            return {};
        }
        return out;
    }
    return discoverPackages(folder);
}

ContentCredit trackCredit(const ManifestCredit& c, std::string title) {
    return {std::move(title), c.author, c.url.value_or(c.authorUrl.value_or("")), c.authorUrl, c.license,
            c.licenseUrl.value_or(""), c.note};
}

ContentCredit carCredit(const ManifestCredit& c, std::string title) {
    return {std::move(title), c.author, c.url.value_or(c.authorUrl.value_or("")), c.authorUrl, c.license,
            c.licenseUrl.value_or(c.url.value_or("")), c.note};
}

std::string modContentId(const std::string& packageId, const std::string& id) { return "mod:" + packageId + "/" + id; }

/// The built-in Test Pad, as the web's `DEV_TRACKS` lists it
ContentTrack testPad(const fs::path& data) {
    ContentTrack t;
    t.id = "test_pad";
    t.name = "Test Pad";
    t.layout = "Full loop";
    t.country = kLibreCorsa;
    t.city = "Proving Ground";
    t.lengthM = 1800;
    t.turns = 7;
    t.direction = "clockwise";
    t.quality = "original";
    t.credit = ContentCredit{"Test Pad", kLibreCorsa, "https://github.com/librecorsa/librecorsa", std::nullopt, "CC0 1.0",
                             "https://creativecommons.org/publicdomain/zero/1.0/", std::nullopt};
    t.data = data;
    return t;
}

/// The physics check of a package's cars with their own physics file (the web's `readCarProfiles`): the ids of
/// those the web takes, and the problems of the rest added to the package's
std::set<std::string> carProfiles(ContentPackage& pkg) {
    std::set<std::string> taken;
    for (const ManifestCar& c : pkg.manifest->cars.value_or(std::vector<ManifestCar>{})) {
        if (!c.physicsFile)
            continue;
        const std::string& file = *c.physicsFile;
        std::string problem;
        const std::optional<std::string> text = textOf(pkg.folder / file, problem);
        if (!text) {
            pkg.errors.push_back(file + ": " + problem);
            continue;
        }
        if (!hasOwnCar(c.physicsModel)) {
            // The web checks it on that model's own physics, which this version hasn't: listed, not drivable
            taken.insert(c.id);
            continue;
        }
        try {
            const std::vector<std::string> problems = physicsFileProblems(c.physicsModel, jsonWithoutInfinities(*text));
            for (const std::string& p : problems)
                pkg.errors.push_back(file + ": " + p);
            if (problems.empty())
                taken.insert(c.id);
        } catch (const std::exception& error) {
            pkg.errors.push_back(file + ": " + error.what());
        }
    }
    return taken;
}

/// Why this version can't drive a car yet
std::optional<std::string> notDrivable(const ContentCar& car) {
    std::error_code error;
    if (!hasOwnCar(car.physics))
        return car.physicsFile ? "It changes the " + car.physics + "'s physics, which this version doesn't have yet"
                               : "It drives as the " + car.physics + ", which this version doesn't have yet";
    if (!fs::is_regular_file(car.model, error))
        return "Its model is missing: " + car.model.string();
    if (car.physicsFile) {
        std::string problem;
        const std::optional<std::string> text = textOf(*car.physicsFile, problem);
        try {
            if (text)
                changedCar(car.physics, jsonWithoutInfinities(*text));
        } catch (const std::exception& refused) {
            return std::string(refused.what());
        }
    }
    return std::nullopt;
}

} // namespace

const ContentCar* GameContent::car(const std::string& id) const {
    const auto it = std::ranges::find(cars, id, &ContentCar::id);
    return it == cars.end() ? nullptr : &*it;
}

const ContentTrack* GameContent::track(const std::string& id) const {
    const auto it = std::ranges::find(tracks, id, &ContentTrack::id);
    return it == tracks.end() ? nullptr : &*it;
}

const ContentVenue* GameContent::venueOf(const std::string& trackId) const {
    for (const ContentVenue& v : venues)
        for (const std::size_t i : v.layouts)
            if (tracks[i].id == trackId)
                return &v;
    return nullptr;
}

const ContentCar* startCar(const GameContent& content, const std::optional<std::string>& kept) {
    const auto drivable = [&](const std::string& id) {
        const ContentCar* car = content.car(id);
        return car != nullptr && !car->notDrivable ? car : nullptr;
    };
    if (const ContentCar* car = kept ? drivable(*kept) : nullptr)
        return car;
    if (const ContentCar* car = drivable(kDefaultCarId))
        return car;
    const auto first = std::ranges::find_if(content.cars, [](const ContentCar& c) { return !c.notDrivable; });
    return first == content.cars.end() ? nullptr : &*first;
}

const ContentTrack* startTrack(const GameContent& content, const std::optional<std::string>& kept) {
    if (const ContentTrack* track = kept ? content.track(*kept) : nullptr)
        return track;
    if (const ContentTrack* track = content.track(kDefaultTrackId))
        return track;
    return content.tracks.empty() ? nullptr : &content.tracks.front();
}

std::string circuitRegion(const std::string& country) {
    static const std::map<std::string, std::string> kRegions{
        {"Rwanda", "Africa"},
        {"South Africa", "Africa"},
        {"Morocco", "Africa"},
        {"Kenya", "Africa"},
        {"United States", "Americas"},
        {"Canada", "Americas"},
        {"Mexico", "Americas"},
        {"Brazil", "Americas"},
        {"Argentina", "Americas"},
        {"Japan", "Asia"},
        {"China", "Asia"},
        {"Malaysia", "Asia"},
        {"Singapore", "Asia"},
        {"South Korea", "Asia"},
        {"India", "Asia"},
        {"Indonesia", "Asia"},
        {"Thailand", "Asia"},
        {"Vietnam", "Asia"},
        {"Azerbaijan", "Asia"},
        {"United Arab Emirates", "Middle East"},
        {"Bahrain", "Middle East"},
        {"Saudi Arabia", "Middle East"},
        {"Qatar", "Middle East"},
        {"Turkey", "Europe"},
        {"United Kingdom", "Europe"},
        {"Italy", "Europe"},
        {"Belgium", "Europe"},
        {"Germany", "Europe"},
        {"France", "Europe"},
        {"Spain", "Europe"},
        {"Portugal", "Europe"},
        {"Monaco", "Europe"},
        {"Austria", "Europe"},
        {"Hungary", "Europe"},
        {"Netherlands", "Europe"},
        {"Russia", "Europe"},
        {"Croatia", "Europe"},
        {"Australia", "Oceania"},
        {"New Zealand", "Oceania"},
    };
    const auto it = kRegions.find(country);
    return it == kRegions.end() ? "Other" : it->second;
}

namespace {

bool isWordChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/// JavaScript's `/\bword\b/i` for an ASCII word: its letters in any case, with no word character either side
bool hasWord(const std::string& text, const std::string& word) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    for (std::size_t i = 0; i + word.size() <= text.size(); i++) {
        bool same = true;
        for (std::size_t k = 0; k < word.size() && same; k++)
            same = lower(text[i + k]) == word[k];
        if (same && (i == 0 || !isWordChar(text[i - 1])) &&
            (i + word.size() == text.size() || !isWordChar(text[i + word.size()])))
            return true;
    }
    return false;
}

} // namespace

std::string circuitType(const ContentTrack& t) {
    if (t.type)
        return *t.type;
    if (hasWord(t.layout, "oval"))
        return "oval";
    if (hasWord(t.name + " " + t.layout, "street"))
        return "street";
    return "permanent";
}

std::string circuitModder(const ContentTrack& t) { return t.credit ? t.credit->author : kLibreCorsa; }

std::vector<ContentVenue> groupVenues(const std::vector<ContentTrack>& tracks) {
    std::vector<ContentVenue> venues;
    const auto packageOf = [](const ContentTrack& t) { return t.mod ? std::optional(t.mod->packageId) : std::nullopt; };
    for (std::size_t i = 0; i < tracks.size(); i++) {
        const ContentTrack& t = tracks[i];
        const auto venue = std::ranges::find_if(venues, [&](const ContentVenue& v) {
            return v.name == t.name && v.country == t.country && packageOf(tracks[v.layouts.front()]) == packageOf(t);
        });
        if (venue != venues.end())
            venue->layouts.push_back(i);
        else
            venues.push_back({t.id, t.name, t.country, t.city, circuitRegion(t.country), {i}});
    }
    return venues;
}

std::vector<ShippedCredit> shippedCredits(const fs::path& shipped) {
    ContentPlaces places;
    places.shipped = shipped;
    std::vector<ShippedCredit> out;
    for (const ContentPackage& p : readGameContent(places).packages)
        if (p.manifest)
            out.push_back({p.name, p.manifest->credit, p.manifest->cars && !p.manifest->cars->empty()});
    std::ranges::sort(out, [](const ShippedCredit& a, const ShippedCredit& b) { return compareText(a.name, b.name) < 0; });
    return out;
}

GameContent readGameContent(const ContentPlaces& places) {
    GameContent content;
    std::vector<Found> entries;
    const auto add = [&entries](std::vector<Found> found, ContentPackage::Source source) {
        for (Found& f : found)
            entries.push_back({std::move(f.id), std::move(f.folder), source});
    };
    for (const fs::path& folder : places.modFolders)
        add(packagesIn(folder), ContentPackage::Source::Folder);
    if (places.own)
        add(discoverPackages(*places.own), ContentPackage::Source::Own);
    if (places.downloaded)
        add(discoverPackages(*places.downloaded), ContentPackage::Source::Downloaded);
    if (places.builtIn)
        add(discoverPackages(*places.builtIn), ContentPackage::Source::BuiltIn);
    if (places.shipped)
        add(discoverPackages(*places.shipped), ContentPackage::Source::Shipped);

    std::set<std::string> seen;
    std::vector<std::pair<std::size_t, std::set<std::string>>> read;
    for (const Found& e : entries) {
        if (!seen.insert(e.id).second)
            continue;
        ContentPackage pkg{e.id, e.id, "", e.folder, std::nullopt, {}, e.source};
        pkg.enabled = e.source == ContentPackage::Source::BuiltIn ||
                      e.source == ContentPackage::Source::Shipped || !places.off.contains(e.id);
        std::string problem;
        if (const std::optional<std::string> text = textOf(e.folder / "mod.json", problem); !text) {
            pkg.errors.push_back("mod.json: " + problem);
        } else if (ManifestResult checked = checkModManifest(*text); !checked.manifest) {
            pkg.errors = checked.errors;
        } else if (checked.manifest->id != e.id) {
            pkg.errors.push_back("mod.json names the package \"" + checked.manifest->id + "\", but it is installed as \"" +
                                 e.id + "\"");
        } else {
            pkg.name = checked.manifest->name;
            pkg.version = checked.manifest->version;
            pkg.manifest = std::move(checked.manifest);
        }
        std::set<std::string> profiles = pkg.manifest ? carProfiles(pkg) : std::set<std::string>{};
        content.packages.push_back(std::move(pkg));
        read.emplace_back(content.packages.size() - 1, std::move(profiles));
    }

    // The built-in circuits first, then the packages' (`registerModTracks`)
    if (places.builtIn) {
        std::error_code error;
        if (const fs::path data = *places.builtIn / "tracks" / "test_pad" / "track_data.json"; fs::is_regular_file(data, error))
            content.tracks.push_back(testPad(data));
    }
    for (const auto& [index, profiles] : read) {
        const ContentPackage& p = content.packages[index];
        if (!p.manifest || !p.enabled)
            continue;
        const Manifest& m = *p.manifest;
        const PackageOrigin origin{p.id, p.name, p.version};
        for (const ManifestTrack& t : m.tracks.value_or(std::vector<ManifestTrack>{})) {
            ContentTrack info;
            info.id = modContentId(m.id, t.id);
            info.name = t.name;
            info.layout = t.layout;
            info.country = t.country;
            info.city = t.city;
            info.lengthM = t.lengthM;
            info.turns = t.turns;
            info.direction = t.direction;
            info.type = t.type;
            info.quality = "mod";
            info.defaultTimeOfDay = t.defaultTimeOfDay;
            info.credit = trackCredit(t.credit.value_or(m.credit), t.name + " (" + m.name + ")");
            info.data = p.folder / t.data;
            info.package = p.folder;
            info.mod = origin;
            content.tracks.push_back(std::move(info));
        }
        for (const ManifestCar& c : m.cars.value_or(std::vector<ManifestCar>{})) {
            if (c.physicsFile && !profiles.contains(c.id))
                continue;
            ContentCar car;
            car.id = modContentId(m.id, c.id);
            car.classId = c.classId;
            car.title = c.title;
            car.sub = c.sub;
            car.badge = c.badge;
            car.credit = carCredit(c.credit.value_or(m.credit), c.title + " (" + m.name + ")");
            car.physics = c.physicsModel;
            car.year = c.year;
            car.model = p.folder / c.model;
            car.package = p.folder;
            if (c.physicsFile)
                car.physicsFile = p.folder / *c.physicsFile;
            car.bodyPlan = c.bodyPlan;
            car.skins = c.skins.value_or(std::vector<ManifestSkin>{});
            car.sound = c.sound;
            car.mod = origin;
            car.notDrivable = notDrivable(car);
            content.cars.push_back(std::move(car));
        }
    }
    content.venues = groupVenues(content.tracks);
    return content;
}

GameContent withOffers(const GameContent& installed, const Catalogue& catalogue) {
    GameContent out = installed;
    std::set<std::string> here;
    for (const ContentPackage& p : installed.packages)
        here.insert(p.id);
    for (const CataloguePackage& p : catalogue.packages) {
        // Installed, or switched off: the player has it
        if (here.contains(p.id))
            continue;
        const PackageOrigin origin{p.id, p.name, p.version};
        const auto offer = [&p] { return ContentOffer{p.id, p.bytes, {}, {}, p.description}; };
        for (const CatalogueTrack& t : p.tracks) {
            ContentTrack info;
            info.id = modContentId(p.id, t.id);
            info.name = t.name;
            info.layout = t.layout;
            info.country = t.country;
            info.city = t.city;
            info.lengthM = t.lengthM;
            info.turns = t.turns;
            info.direction = t.direction;
            info.quality = "mod";
            info.credit = trackCredit(p.credit, t.name + " (" + p.name + ")");
            info.mod = origin;
            info.offer = offer();
            info.offer->outline = t.outline;
            out.tracks.push_back(std::move(info));
        }
        for (const CatalogueCar& c : p.cars) {
            ContentCar car;
            car.id = modContentId(p.id, c.id);
            car.classId = c.classId;
            car.title = c.title;
            car.sub = c.sub;
            car.badge = c.badge;
            car.credit = carCredit(p.credit, c.title + " (" + p.name + ")");
            car.year = c.year.value_or(0);
            car.mod = origin;
            car.offer = offer();
            car.offer->preview = c.preview;
            out.cars.push_back(std::move(car));
        }
    }
    out.venues = groupVenues(out.tracks);
    return out;
}

} // namespace lcd
