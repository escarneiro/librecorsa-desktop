#include "career/catalogue.hpp"

#include "content/game_content.hpp"
#include "embedded/kCareerCatalogue.hpp"
#include "embedded/kCareerContentIds.hpp"

#include <nlohmann/json.hpp>

#include <array>

#include <algorithm>
#include <iterator>

namespace lcd::career {

namespace {

using Json = nlohmann::json;

struct Catalogue {
    std::vector<CircuitFacts> circuits;
    std::vector<CarFacts> cars;
};

const Catalogue& catalogue() {
    static const Catalogue kRead = [] {
        const Json from = Json::parse(std::begin(kCareerCatalogue), std::end(kCareerCatalogue));
        Catalogue out;
        for (const Json& c : from["circuits"]) {
            CircuitFacts facts{c["id"],    c["name"],  c["layout"], c["country"], c["city"], c["lengthM"],
                               c["turns"], c["night"], {}};
            if (const Json& o = c["outline"]; !o.is_null())
                facts.outline = {o["w"], o["h"], o["d"]};
            out.circuits.push_back(std::move(facts));
        }
        for (const Json& c : from["cars"])
            out.cars.push_back({c["id"], c["title"], c["year"], c["class"]});
        return out;
    }();
    return kRead;
}

template <typename T> const T* byId(const std::vector<T>& from, std::string_view id) {
    const auto found = std::ranges::find(from, id, &T::id);
    return found != from.end() ? &*found : nullptr;
}

} // namespace

const std::vector<CircuitFacts>& allCircuits() {
    return catalogue().circuits;
}

const std::vector<CarFacts>& allCars() {
    return catalogue().cars;
}

const CircuitFacts* circuitFacts(std::string_view id) {
    return byId(allCircuits(), id);
}

const CarFacts* carFacts(std::string_view id) {
    return byId(allCars(), id);
}

const Content& wholeContent() {
    static const Content kWhole = [] {
        Content out;
        for (const CircuitFacts& c : allCircuits())
            out.tracks.insert(c.id);
        for (const CarFacts& c : allCars())
            out.cars.insert(c.id);
        return out;
    }();
    return kWhole;
}

double lapLengthOf(const std::string& circuit) {
    const CircuitFacts* facts = circuitFacts(circuit);
    return facts != nullptr ? facts->length : 0.0;
}

std::optional<std::string> contentIdOf(bool car, std::string_view id) {
    static const std::array<std::map<std::string, std::string, std::less<>>, 2> kIds = [] {
        const Json from = Json::parse(std::begin(kCareerContentIds), std::end(kCareerContentIds));
        std::array<std::map<std::string, std::string, std::less<>>, 2> out;
        for (const auto& [k, v] : from["circuits"].items())
            out[0][k] = v.get<std::string>();
        for (const auto& [k, v] : from["cars"].items())
            out[1][k] = v.get<std::string>();
        return out;
    }();
    const auto& ids = kIds[car ? 1 : 0];
    const auto found = ids.find(id);
    return found != ids.end() ? std::optional(found->second) : std::nullopt;
}

Installed::Installed(const GameContent& content) {
    // By the career's own id, else as the package that ships or is downloaded names it (content_ids.json)
    const auto drivable = [&](const std::string& id) {
        const ContentCar* car = content.car(id);
        return car != nullptr && !car->notDrivable && !car->offer;
    };
    const auto raceable = [&](const std::string& id) {
        const ContentTrack* track = content.track(id);
        return track != nullptr && !track->offer;
    };
    for (const CarFacts& c : allCars()) {
        if (drivable(c.id))
            cars_[c.id] = c.id;
        else if (const std::optional<std::string> as = contentIdOf(true, c.id); as && drivable(*as))
            cars_[c.id] = *as;
    }
    for (const CircuitFacts& c : allCircuits()) {
        if (raceable(c.id))
            circuits_[c.id] = c.id;
        else if (const std::optional<std::string> as = contentIdOf(false, c.id); as && raceable(*as))
            circuits_[c.id] = *as;
    }
}

std::string Installed::standIn(std::string_view text, const GameContent& content) {
    const Json from = Json::parse(text, nullptr, false);
    if (!from.is_object())
        return "It isn't a JSON object";
    std::string wrong;
    const auto take = [&](const char* kind, Names& into, auto&& known, auto&& there) {
        const auto names = from.find(kind);
        if (names == from.end() || !names->is_object())
            return;
        for (const auto& [id, value] : names->items()) {
            const std::string as = value.is_string() ? value.template get<std::string>() : "";
            if (known(id) && there(as))
                into[id] = as;
            else
                wrong += (wrong.empty() ? "" : ", ") + id + ": " +
                         (known(id) ? "no " + as + " here" : "not of the career");
        }
    };
    take(
        "cars", cars_, [](const std::string& id) { return carFacts(id) != nullptr; },
        [&](const std::string& id) {
            const ContentCar* car = content.car(id);
            return car != nullptr && !car->notDrivable;
        });
    take(
        "circuits", circuits_, [](const std::string& id) { return circuitFacts(id) != nullptr; },
        [&](const std::string& id) { return content.track(id) != nullptr; });
    return wrong;
}

std::optional<std::string> Installed::find(const Names& names, const std::string& id) {
    const auto found = names.find(id);
    return found != names.end() ? std::optional(found->second) : std::nullopt;
}

std::optional<Missing> missingFor(const Career& career, const Installed& installed) {
    if (!career.season)
        return std::nullopt;
    const std::optional<TestPlace> at = testPlace(*career.season);
    if (!at)
        return std::nullopt;
    const std::string& car = career.season->settings.car;
    const Missing out{installed.car(car) ? "" : car, installed.circuit(at->track) ? "" : at->track};
    return out == Missing{} ? std::nullopt : std::optional(out);
}

} // namespace lcd::career
