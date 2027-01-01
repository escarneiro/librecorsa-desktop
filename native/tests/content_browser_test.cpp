// The packages, cars and circuits the web version lists, and its car and circuit browsers' lists, against
// tests/content_browser_reference.json (from tools/content-browser-reference.ts)
#include "content/content_browser.hpp"
#include "content/game_content.hpp"
#include "content/locale_text.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using namespace lcd;

const fs::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json ref = [] {
        std::ifstream in(kRepository / "native/tests/content_browser_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return ref;
}

/// A folder of its own under the system's temporary one, gone afterwards
struct Folder {
    fs::path path;
    Folder() {
        std::random_device random;
        path = fs::temp_directory_path() / ("lcd-content-" + std::to_string(random()));
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};

/// The reference's packages written out, and read
struct Written {
    Folder folder;
    GameContent content;

    Written() {
        for (const auto& [path, text] : reference()["files"].items()) {
            const fs::path file = folder.path / path;
            fs::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << text.get<std::string>();
        }
        ContentPlaces places;
        for (const Json& f : reference()["places"]["modFolders"])
            places.modFolders.push_back(folder.path / f.get<std::string>());
        places.builtIn = folder.path / reference()["places"]["builtIn"].get<std::string>();
        content = readGameContent(places);
    }

    std::string local(const fs::path& path) const { return path.lexically_relative(folder.path).generic_string(); }
};

const Written& written() {
    static const Written w;
    return w;
}

Json optional(const std::optional<std::string>& v) { return v ? Json(*v) : Json(); }

Json creditJson(const ContentCredit& c) {
    Json out = {{"title", c.title}, {"author", c.author}, {"url", c.url}, {"license", c.license},
                {"licenseUrl", c.licenseUrl}};
    if (c.authorUrl)
        out["authorUrl"] = *c.authorUrl;
    if (c.note)
        out["note"] = *c.note;
    return out;
}

Json originJson(const PackageOrigin& o) {
    return {{"packageId", o.packageId}, {"packageName", o.packageName}, {"version", o.version}};
}

/// The reference's credit without the fields JSON.stringify left out
Json creditOf(Json c) {
    for (const char* key : {"authorUrl", "note"})
        if (c.contains(key) && c[key].is_null())
            c.erase(key);
    return c;
}

ContentLibrary libraryOf(const Json& j) {
    ContentLibrary lib;
    lib.favoriteCars = j["favorites"]["cars"].get<std::vector<std::string>>();
    lib.favoriteCircuits = j["favorites"]["circuits"].get<std::vector<std::string>>();
    lib.recentCars = j["recent"]["cars"].get<std::vector<std::string>>();
    lib.recentCircuits = j["recent"]["circuits"].get<std::vector<std::string>>();
    return lib;
}

Json viewJson(const BrowserDefinition& d, const BrowserView& view) {
    const auto ids = [&](const std::vector<std::size_t>& items) {
        Json out = Json::array();
        for (const std::size_t i : items)
            out.push_back(d.idOf(i));
        return out;
    };
    Json groups = Json::array();
    for (const BrowserGroup& g : view.groups) {
        Json runs = Json::array();
        for (const BrowserRun& r : g.runs)
            runs.push_back({{"key", r.key}, {"items", ids(r.items)}});
        groups.push_back({{"key", g.key}, {"label", g.label}, {"items", ids(g.items)}, {"runs", runs}});
    }
    Json picked = Json::array();
    for (std::size_t g = 0; g < d.filterGroups.size(); g++)
        picked.push_back(view.picked[g] ? Json(d.filterGroups[g].filters[*view.picked[g]].id) : Json());
    return {{"visible", ids(view.visible)},
            {"groups", groups},
            {"counts", view.counts},
            {"picked", picked},
            {"selected", view.selected ? Json(d.idOf(*view.selected)) : Json()},
            {"narrowLabels", view.narrowLabels},
            {"filtered", view.filtered},
            {"sort", d.sorts[view.sort].id}};
}

Json groupsJson(const BrowserDefinition& d) {
    Json out = Json::array();
    for (const BrowserFilterGroup& g : d.filterGroups) {
        Json filters = Json::array();
        for (const BrowserFilter& f : g.filters)
            filters.push_back({{"id", f.id}, {"label", f.label}});
        out.push_back({{"id", g.id}, {"label", g.label}, {"anyLabel", optional(g.anyLabel)}, {"filters", filters}});
    }
    return out;
}

Json sortsJson(const BrowserDefinition& d) {
    Json out = Json::array();
    for (const BrowserSort& s : d.sorts)
        out.push_back({{"id", s.id}, {"label", s.label}, {"heading", optional(s.heading)}, {"groupOrder", s.groupOrder}});
    return out;
}

BrowserState stateOf(const Json& c) {
    BrowserState state;
    state.query = c["query"].get<std::string>();
    for (const Json& step : c["steps"])
        pickFilter(state, step[0].get<std::string>(), step[1].get<std::string>());
    state.sortId = c["sortId"].get<std::string>();
    if (!c["selectedId"].is_null())
        state.selectedId = c["selectedId"].get<std::string>();
    return state;
}

} // namespace

TEST_CASE("packages are found, read and checked as the web's loader reads them") {
    const Written& w = written();
    const Json& expected = reference()["packages"];
    REQUIRE(w.content.packages.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); i++) {
        const ContentPackage& p = w.content.packages[i];
        const Json& e = expected[i];
        INFO("package " << e["id"]);
        CHECK(p.id == e["id"].get<std::string>());
        CHECK(p.name == e["name"].get<std::string>());
        CHECK(p.version == e["version"].get<std::string>());
        CHECK(w.local(p.folder) == e["folder"].get<std::string>());
        CHECK(p.manifest.has_value() == e["ok"].get<bool>());
        const std::vector<std::string> errors = e["errors"].get<std::vector<std::string>>();
        REQUIRE(p.errors.size() == errors.size());
        for (std::size_t k = 0; k < errors.size(); k++) {
            // A file that isn't JSON: the parsers' words differ, only the file and that it is so are compared
            if (const std::string notJson = ": (not JSON)"; errors[k].ends_with(notJson)) {
                const std::string file = errors[k].substr(0, errors[k].size() - notJson.size());
                CHECK(p.errors[k].starts_with(file + ": "));
                CHECK(p.errors[k].find("parse_error") != std::string::npos);
            } else {
                CHECK(p.errors[k] == errors[k]);
            }
        }
    }
}

TEST_CASE("cars, circuits and venues are listed as the web's registries list them") {
    const Written& w = written();
    const Json& cars = reference()["cars"];
    REQUIRE(w.content.cars.size() == cars.size());
    for (std::size_t i = 0; i < cars.size(); i++) {
        const ContentCar& c = w.content.cars[i];
        const Json& e = cars[i];
        INFO("car " << e["id"]);
        CHECK(c.id == e["id"].get<std::string>());
        CHECK(c.classId == e["classId"].get<std::string>());
        CHECK(c.title == e["title"].get<std::string>());
        CHECK(c.sub == e["sub"].get<std::string>());
        CHECK(c.badge == e["badge"].get<std::string>());
        CHECK(c.quality == e["quality"].get<std::string>());
        CHECK(creditJson(c.credit) == creditOf(e["credit"]));
        CHECK(c.physics == e["physics"].get<std::string>());
        CHECK(c.year == e["year"].get<double>());
        CHECK(w.local(c.model) == e["model"].get<std::string>());
        CHECK(originJson(c.mod) == e["mod"]);
    }
    const Json& tracks = reference()["tracks"];
    REQUIRE(w.content.tracks.size() == tracks.size());
    for (std::size_t i = 0; i < tracks.size(); i++) {
        const ContentTrack& t = w.content.tracks[i];
        const Json& e = tracks[i];
        INFO("circuit " << e["id"]);
        CHECK(t.id == e["id"].get<std::string>());
        CHECK(t.name == e["name"].get<std::string>());
        CHECK(t.layout == e["layout"].get<std::string>());
        CHECK(t.country == e["country"].get<std::string>());
        CHECK(t.city == e["city"].get<std::string>());
        CHECK(t.lengthM == e["lengthM"].get<double>());
        CHECK(t.turns == e["turns"].get<double>());
        CHECK(t.direction == e["direction"].get<std::string>());
        CHECK(optional(t.type) == e.value("type", Json()));
        CHECK(t.quality == e["quality"].get<std::string>());
        CHECK(optional(t.defaultTimeOfDay) == e.value("defaultTimeOfDay", Json()));
        REQUIRE(t.credit.has_value() == e.contains("credit"));
        if (t.credit)
            CHECK(creditJson(*t.credit) == creditOf(e["credit"]));
        CHECK(w.local(t.data) == e["data"].get<std::string>());
        CHECK((t.mod ? originJson(*t.mod) : Json()) == e.value("mod", Json()));
    }
    const Json& venues = reference()["venues"];
    REQUIRE(w.content.venues.size() == venues.size());
    for (std::size_t i = 0; i < venues.size(); i++) {
        const ContentVenue& v = w.content.venues[i];
        Json layouts = Json::array();
        for (const std::size_t l : v.layouts)
            layouts.push_back(w.content.tracks[l].id);
        CHECK(Json({{"id", v.id}, {"name", v.name}, {"country", v.country}, {"city", v.city}, {"region", v.region},
                    {"layouts", layouts}}) == venues[i]);
    }
}

TEST_CASE("the browsers search in the web's text of each card") {
    const Written& w = written();
    const BrowserDefinition cars = carBrowser(w.content, {});
    const BrowserDefinition circuits = circuitBrowser(w.content, {});
    const Json& carSearch = reference()["carSearch"];
    REQUIRE(cars.count == carSearch.size());
    for (std::size_t i = 0; i < cars.count; i++)
        CHECK(cars.searchText(i) == carSearch[i].get<std::string>());
    const Json& circuitSearch = reference()["circuitSearch"];
    REQUIRE(circuits.count == circuitSearch.size());
    for (std::size_t i = 0; i < circuits.count; i++)
        CHECK(circuits.searchText(i) == circuitSearch[i].get<std::string>());
}

TEST_CASE("the car browser lists, counts and sorts as the web's") {
    const Written& w = written();
    int n = 0;
    for (const Json& c : reference()["carCases"]) {
        INFO("car case " << n << ": " << c.dump().substr(0, 600));
        const BrowserDefinition d = carBrowser(w.content, libraryOf(c["library"]));
        if (c.contains("groups")) {
            CHECK(groupsJson(d) == c["groups"]);
            CHECK(sortsJson(d) == c["sorts"]);
        }
        const Json view = viewJson(d, browse(d, stateOf(c)));
        CHECK(view == c["view"]);
        n++;
    }
    CHECK(n >= 300);
}

TEST_CASE("a browser opens where the web's does: as it was left, or on the one now in use") {
    const Written& w = written();
    int kept = 0;
    int moved = 0;
    int letGo = 0;
    for (const Json& c : reference()["startCases"]) {
        INFO(c.dump().substr(0, 900));
        const BrowserDefinition d = carBrowser(w.content, libraryOf(c["library"]));
        const std::string inUse = c["inUse"].get<std::string>();
        std::optional<BrowserLeft> left;
        if (!c["left"].is_null())
            left = BrowserLeft{stateOf(c["left"]), c["left"]["from"].get<std::string>(), 123.5};
        const BrowserStart start = browserStart(d, left, inUse);
        const Json& web = c["start"];
        CHECK(start.state.query == web["query"].get<std::string>());
        CHECK(start.state.picks == web["picks"].get<std::map<std::string, std::string>>());
        CHECK(start.state.sortId == web["sortId"].get<std::string>());
        CHECK((start.state.selectedId ? Json(*start.state.selectedId) : Json()) == web["selectedId"]);
        CHECK(start.scroll == (web["scrolled"].get<bool>() ? std::optional(123.5) : std::nullopt));
        if (left && start.scroll)
            kept++;
        else if (left && start.state.query == left->state.query && start.state.picks == left->state.picks)
            moved++;
        else if (left)
            letGo++;
    }
    CHECK(kept > 100);
    CHECK(moved > 100);
    CHECK(letGo > 100);
}

TEST_CASE("the circuit browser lists, counts and sorts as the web's") {
    const Written& w = written();
    int n = 0;
    for (const Json& c : reference()["circuitCases"]) {
        INFO("circuit case " << n << ": " << c.dump().substr(0, 600));
        const BrowserDefinition d = circuitBrowser(w.content, libraryOf(c["library"]), c["trackId"].get<std::string>(),
                                                   c["layoutOf"].get<std::map<std::string, std::string>>());
        if (c.contains("groups")) {
            CHECK(groupsJson(d) == c["groups"]);
            CHECK(sortsJson(d) == c["sorts"]);
        }
        std::vector<std::string> favorites;
        for (std::size_t i = 0; i < d.count; i++)
            if (d.isFavorite(i))
                favorites.push_back(d.idOf(i));
        CHECK(favorites == c["favorites"].get<std::vector<std::string>>());
        const Json view = viewJson(d, browse(d, stateOf(c)));
        CHECK(view == c["view"]);
        n++;
    }
    CHECK(n >= 300);
}

TEST_CASE("a car's lines of facts and search text are the web's") {
    GameContent content;
    const Json& facts = reference()["facts"];
    for (const Json& f : facts) {
        ContentCar car;
        car.title = f["title"].get<std::string>();
        car.sub = f["sub"].get<std::string>();
        car.classId = f["classId"].get<std::string>();
        car.year = f["year"].get<double>();
        car.badge = "B";
        content.cars.push_back(car);
    }
    const BrowserDefinition d = carBrowser(content, {});
    for (std::size_t i = 0; i < facts.size(); i++) {
        INFO(facts[i].dump());
        CHECK(carCardFacts(content.cars[i]) == facts[i]["card"].get<std::string>());
        CHECK(carDetailFacts(content.cars[i]) == facts[i]["detail"].get<std::string>());
    }
    CHECK(facts.size() >= 400);
}

TEST_CASE("each country is in the web's region") {
    int n = 0;
    for (const Json& r : reference()["regions"]) {
        CHECK(circuitRegion(r[0].get<std::string>()) == r[1].get<std::string>());
        n++;
    }
    CHECK(n > 30);
}

TEST_CASE("a filter group of one category is left out, as the web leaves it") {
    GameContent content;
    ContentTrack pad;
    pad.id = "test_pad";
    pad.name = "Test Pad";
    pad.layout = "Full loop";
    pad.country = "LibreCorsa";
    pad.quality = "original";
    ContentTrack oval = pad;
    oval.id = "mod:a.b/oval";
    oval.name = "Ring";
    oval.layout = "Oval";
    oval.quality = "mod";
    oval.mod = PackageOrigin{"a.b", "A", "1"};
    const auto groupIds = [&] {
        content.venues = groupVenues(content.tracks);
        std::vector<std::string> ids;
        for (const BrowserFilterGroup& g : circuitBrowser(content, {}).filterGroups)
            ids.push_back(g.id);
        return ids;
    };
    content.tracks = {pad};
    CHECK(groupIds() == std::vector<std::string>{"show"});
    // Two types, one country, one modder (LibreCorsa's own: no credit)
    content.tracks = {pad, oval};
    CHECK(groupIds() == std::vector<std::string>{"show", "type"});
    oval.country = "Italy";
    content.tracks = {pad, oval};
    CHECK(groupIds() == std::vector<std::string>{"show", "type", "location"});
}

TEST_CASE("search words are folded and split as JavaScript does") {
    CHECK(foldForSearch("\u0915\u093f") == "\u0915");
    CHECK(foldForSearch("a\u20dd") == "a");
    CHECK(foldForSearch("Osnabrück") == "osnabruck");
    CHECK(foldForSearch("ÅLESUND") == "alesund");
    CHECK(searchWords("  Ñandú\u3000 street\t") == std::vector<std::string>{"nandu", "street"});
    CHECK(searchWords("\u0301").empty());
    CHECK(isBlank(" \u00a0\u2028"));
    CHECK_FALSE(isBlank("\u0301"));
    CHECK(capitalized("élan") == "Élan");
    CHECK(capitalized("ßpeed") == "SSpeed");
    CHECK(compareText("a", "B") < 0);
    CHECK(compareText("Österreich", "Qatar") < 0);
}

TEST_CASE("the repository's built-in content: the test Bonneville can be driven, the Test Pad is listed") {
    ContentPlaces places;
    places.builtIn = kRepository / "test-content";
    const GameContent content = readGameContent(places);
    REQUIRE(content.packages.size() == 1);
    CHECK(content.packages[0].errors.empty());
    REQUIRE(content.cars.size() == 1);
    CHECK(content.cars[0].id == "mod:test.pontiac-1958/bonneville-58");
    CHECK_FALSE(content.cars[0].notDrivable);
    REQUIRE(content.tracks.size() == 1);
    CHECK(content.tracks[0].id == "test_pad");
    CHECK(fs::is_regular_file(content.tracks[0].data));
    REQUIRE(content.venues.size() == 1);
    CHECK(content.venueOf("test_pad") == &content.venues[0]);
    CHECK(content.car("mod:test.pontiac-1958/bonneville-58") == &content.cars[0]);
    CHECK(content.track("nowhere") == nullptr);
}

TEST_CASE("what comes with the game: listed after the player's own, never switched off, and credited") {
    const fs::path folder = fs::temp_directory_path() / ("lcd-shipped-" + std::to_string(std::random_device{}()));
    const auto package = [&](const char* place, const std::string& id, const std::string& name, const std::string& version) {
        const fs::path made = folder / place / id;
        fs::create_directories(made / "loop");
        std::ofstream(made / "loop" / "track_data.json") << "{}";
        std::ofstream(made / "mod.json")
            << R"({"format":1,"id":")" << id << R"(","name":")" << name << R"(","version":")" << version
            << R"(","credit":{"author":"Ann","license":"CC BY 4.0","url":"https://example.org","note":"Changed."},)"
            << R"("tracks":[{"id":"loop","name":")" << name
            << R"(","layout":"Full circuit","country":"Italy","city":"X","lengthM":5000,"turns":9,"direction":"clockwise","data":"loop/track_data.json"}]})";
    };
    package("shipped", "ann.zolder", "Zolder", "1.0.0");
    package("shipped", "zoe.imola", "imola", "1.0.0");
    package("own", "ann.zolder", "Zolder", "2.0.0");
    ContentPlaces places;
    places.own = folder / "own";
    places.shipped = folder / "shipped";
    places.off = {"zoe.imola"};
    const GameContent content = readGameContent(places);
    REQUIRE(content.packages.size() == 2);
    CHECK(content.packages[0].version == "2.0.0");
    CHECK(content.packages[0].source == ContentPackage::Source::Own);
    CHECK(content.packages[1].id == "zoe.imola");
    CHECK(content.packages[1].source == ContentPackage::Source::Shipped);
    CHECK(content.packages[1].enabled);
    CHECK(content.tracks.size() == 2);
    // The player's own copy takes no credit away
    const std::vector<ShippedCredit> credits = shippedCredits(*places.shipped);
    REQUIRE(credits.size() == 2);
    CHECK(credits[0].name == "imola");
    CHECK(credits[1].name == "Zolder");
    CHECK(credits[0].credit.author == "Ann");
    CHECK(credits[0].credit.note == "Changed.");
    CHECK_FALSE(credits[0].car);
    const fs::path car = folder / "shipped" / "bea.coupe";
    fs::create_directories(car);
    std::ofstream(car / "coupe.glb") << "glTF";
    std::ofstream(car / "mod.json")
        << R"({"format":1,"id":"bea.coupe","name":"Coupe","version":"1.0.0","credit":{"author":"Bea","license":"CC BY 4.0"},)"
        << R"("cars":[{"id":"coupe","title":"Coupe","sub":"A car","badge":"GT","classId":"gt3","year":2020,"model":"coupe.glb","physics":"amg-gt3","sound":{"car":"amg-gt3"}}]})";
    const std::vector<ShippedCredit> both = shippedCredits(*places.shipped);
    REQUIRE(both.size() == 3);
    CHECK(both[0].name == "Coupe");
    CHECK(both[0].car);
    CHECK(shippedCredits(folder / "nowhere").empty());
    fs::remove_all(folder);
}

TEST_CASE("the car and circuit to start with: the kept ones, else the defaults, else the first") {
    GameContent content;
    const auto car = [](std::string id, bool drivable) {
        ContentCar c;
        c.id = std::move(id);
        if (!drivable)
            c.notDrivable = "not yet";
        return c;
    };
    const auto track = [](std::string id) {
        ContentTrack t;
        t.id = std::move(id);
        return t;
    };
    CHECK(startCar(content, std::nullopt) == nullptr);
    CHECK(startTrack(content, "test_pad") == nullptr);
    content.cars = {car("mod:a.b/slow", false), car("mod:a.b/fast", true), car(kDefaultCarId, true),
                    car("mod:a.b/other", true)};
    content.tracks = {track("mod:a.b/ring"), track(kDefaultTrackId), track("mod:a.b/hill")};
    CHECK(startCar(content, std::nullopt)->id == kDefaultCarId);
    CHECK(startCar(content, "mod:a.b/other")->id == "mod:a.b/other");
    // Gone, or one this version can't drive: the default
    CHECK(startCar(content, "mod:x.y/gone")->id == kDefaultCarId);
    CHECK(startCar(content, "mod:a.b/slow")->id == kDefaultCarId);
    CHECK(startTrack(content, std::nullopt)->id == kDefaultTrackId);
    CHECK(startTrack(content, "mod:a.b/hill")->id == "mod:a.b/hill");
    CHECK(startTrack(content, "nowhere")->id == kDefaultTrackId);
    // Without the defaults: the first that can be driven, the first circuit
    content.cars.erase(content.cars.begin() + 2);
    content.tracks.erase(content.tracks.begin() + 1);
    CHECK(startCar(content, std::nullopt)->id == "mod:a.b/fast");
    CHECK(startTrack(content, "nowhere")->id == "mod:a.b/ring");
    content.cars = {car("mod:a.b/slow", false)};
    CHECK(startCar(content, "mod:a.b/slow") == nullptr);
}

TEST_CASE("what the content server offers is listed beside the rest, and told apart") {
    const GameContent& here = written().content;
    REQUIRE_FALSE(here.packages.empty());

    Catalogue catalogue;
    catalogue.published = 3;
    // One the player has already: never offered, whatever the server has of it
    CataloguePackage had;
    had.id = here.packages.front().id;
    had.cars = {{"other", "Another", "", "", "gt3", 2020, ""}};
    had.tracks = {{"elsewhere", "Elsewhere", "GP", "Italy", "", "clockwise", 4000, 12, {}}};
    CataloguePackage cars;
    cars.id = "far.cars";
    cars.name = "Far cars";
    cars.version = "2.0.0";
    cars.description = "Two cars";
    cars.credit.author = "Somebody";
    cars.credit.license = "CC BY 4.0";
    cars.bytes = 29'000'000;
    cars.cars = {{"one", "Far One", "500 bhp", "F1", "gt3", 2021, "previews/0123456789abcdef.webp"},
                 {"two", "Far Two", "", "", "road", std::nullopt, ""}};
    CataloguePackage ring;
    ring.id = "far.ring";
    ring.name = "Far ring";
    ring.credit.author = "Maker";
    ring.bytes = 1'500'000'000;
    ring.tracks = {
        {"gp", "Far Ring", "GP", "Japan", "Far", "clockwise", 5800, 16, {{0, 0}, {100, 0}, {100, 50}}},
        {"short", "Far Ring", "Short", "Japan", "Far", "clockwise", 3000, 9, {{0, 0}, {50, 0}, {50, 50}}}};
    catalogue.packages = {had, cars, ring};

    const GameContent all = withOffers(here, catalogue);
    CHECK(all.cars.size() == here.cars.size() + 2);
    CHECK(all.tracks.size() == here.tracks.size() + 2);
    CHECK(all.venues.size() == here.venues.size() + 1);
    CHECK(all.packages.size() == here.packages.size());
    CHECK(all.car("mod:" + had.id + "/other") == nullptr);
    CHECK(all.track("mod:" + had.id + "/elsewhere") == nullptr);
    for (std::size_t i = 0; i < here.cars.size(); i++)
        CHECK_FALSE(all.cars[i].offer.has_value());

    const ContentCar* one = all.car("mod:far.cars/one");
    REQUIRE(one != nullptr);
    REQUIRE(one->offer.has_value());
    CHECK(one->offer->packageId == "far.cars");
    CHECK(one->offer->bytes == 29'000'000);
    CHECK(one->offer->preview == "previews/0123456789abcdef.webp");
    CHECK(one->offer->description == "Two cars");
    CHECK(one->title == "Far One");
    CHECK(one->sub == "500 bhp");
    CHECK(one->classId == "gt3");
    CHECK(one->year == 2021);
    CHECK(one->credit.author == "Somebody");
    CHECK(one->mod.packageId == "far.cars");
    CHECK(all.car("mod:far.cars/two")->year == 0);

    const ContentTrack* gp = all.track("mod:far.ring/gp");
    REQUIRE(gp != nullptr);
    REQUIRE(gp->offer.has_value());
    CHECK(gp->offer->outline.size() == 3);
    CHECK(gp->lengthM == 5800);
    CHECK(gp->quality == "mod");
    const ContentVenue* venue = all.venueOf("mod:far.ring/short");
    REQUIRE(venue != nullptr);
    CHECK(venue->layouts.size() == 2);
    CHECK(venue->region == "Asia");

    // Told apart in the Show group: only when something is offered, so the web's lists are as they were
    const auto filterIds = [](const BrowserDefinition& d) {
        std::vector<std::string> ids;
        for (const BrowserFilter& f : d.filterGroups.front().filters)
            ids.push_back(f.id);
        return ids;
    };
    for (const bool circuits : {false, true}) {
        INFO("circuits " << circuits);
        const BrowserDefinition plain = circuits ? circuitBrowser(here, {}) : carBrowser(here, {});
        const BrowserDefinition offered = circuits ? circuitBrowser(all, {}) : carBrowser(all, {});
        const std::vector<std::string> plainIds = filterIds(plain);
        CHECK(std::ranges::find(plainIds, "offered") == plainIds.end());
        CHECK(std::ranges::find(plainIds, "installed") == plainIds.end());
        const std::vector<std::string> ids = filterIds(offered);
        REQUIRE(ids.size() >= 2);
        CHECK(ids[ids.size() - 2] == "installed");
        CHECK(ids.back() == "offered");
        BrowserState state;
        pickFilter(state, "show", "offered");
        const BrowserView onServer = browse(offered, state);
        CHECK(onServer.visible.size() == (circuits ? 1U : 2U));
        pickFilter(state, "show", "installed");
        CHECK(browse(offered, state).visible.size() == plain.count);
    }
}
