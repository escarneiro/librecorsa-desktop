#pragma once

#include "content/three_tree.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// Reading what the converter noted on a car (`extFx` and the like). Mods come from anywhere: what isn't as it should be
// isn't there.

/// The extras of the car's own node (the web's `portedCarRoot`): the first with the wheels' centres, else "CAR"
nlohmann::json carNotes(const Model& model, const ThreeTree& tree);

/// "" for none
std::string textIn(const nlohmann::json& object, const char* key);
std::optional<double> numberIn(const nlohmann::json& object, const char* key);
std::optional<std::array<double, 3>> threeIn(const nlohmann::json& object, const char* key);
std::vector<std::string> textsIn(const nlohmann::json& object, const char* key);
/// The objects in a list, or none
std::vector<nlohmann::json> entriesIn(const nlohmann::json& object, const char* key);
/// What the mod's effects are, or an empty object for a car without any that are known here
nlohmann::json effectsIn(const nlohmann::json& carNotes);

/// ASCII letters only
std::string lowerCase(std::string text);
/// Without the spaces around it
std::string trimmed(const std::string& text);

/// The names an entry of `extFx` may mean by one: as it is, as Three.js's loader writes it, and without the number the
/// loader puts behind a name used twice (the web's `extNodeNameKeys`); in lower case
std::vector<std::string> nameKeys(const std::string& name);
/// The node of a car that an entry means by a name: the one of exactly that name, else the first that is alike
std::optional<std::size_t> nodeNamed(const ThreeTree& tree, const std::string& name);
/// The keys of each object, over those of all it hangs from as far as `top`
std::vector<std::string> keysUpTo(const ThreeTree& tree, std::size_t object, std::size_t top);

/// The car's parts that sit on its body, not on its wheels, and what each hangs from: the web takes these three out of
/// the car and puts them side by side on its body. Each object of the tree comes once.
struct OnBody {
    std::size_t object;
    /// "BODY", "STEER" or "DRIVER"
    std::size_t top;
};
std::vector<OnBody> partsOnBody(const ThreeTree& tree);

} // namespace lcd
