#include "career/catalogue.hpp"

#include "content/game_content.hpp"
#include "embedded/kCareerCatalogue.hpp"

#include <nlohmann/json.hpp>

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

Installed::Installed(const GameContent& content) {
    for (const CarFacts& c : allCars())
        if (const ContentCar* car = content.car(c.id); car != nullptr && !car->notDrivable)
            cars_[c.id] = c.id;
    for (const CircuitFacts& c : allCircuits())
        if (content.track(c.id) != nullptr)
            circuits_[c.id] = c.id;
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
