#include "content/extfx_values.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace lcd {

using Json = nlohmann::json;

Json carNotes(const Model& model, const ThreeTree& tree) {
    std::optional<std::size_t> car;
    std::optional<std::size_t> named;
    tree.traverse([&](std::size_t o) {
        if (!car && jsTruthy(tree.objects[o].userData, "wheelCentres"))
            car = o;
        if (!named && tree.objects[o].name == "CAR")
            named = o;
    });
    const std::optional<std::size_t> found = car ? car : named;
    if (found)
        return tree.objects[*found].userData;
    return model.scenes.empty() ? Json::object() : tree.objects.front().userData;
}

std::string textIn(const Json& object, const char* key) {
    return object.is_object() && object.contains(key) && object[key].is_string() ? object[key].get<std::string>()
                                                                                 : std::string();
}

std::optional<double> numberIn(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_number())
        return std::nullopt;
    const double value = object[key].get<double>();
    return std::isfinite(value) ? std::optional(value) : std::nullopt;
}

std::optional<std::array<double, 3>> threeIn(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_array() || object[key].size() < 3)
        return std::nullopt;
    std::array<double, 3> out{};
    for (std::size_t i = 0; i < 3; i++) {
        if (!object[key][i].is_number())
            return std::nullopt;
        out[i] = object[key][i].get<double>();
        if (!std::isfinite(out[i]))
            return std::nullopt;
    }
    return out;
}

std::vector<std::string> textsIn(const Json& object, const char* key) {
    std::vector<std::string> out;
    if (object.is_object() && object.contains(key) && object[key].is_array())
        for (const Json& one : object[key])
            if (one.is_string())
                out.push_back(one.get<std::string>());
    return out;
}

std::vector<Json> entriesIn(const Json& object, const char* key) {
    std::vector<Json> out;
    if (object.is_object() && object.contains(key) && object[key].is_array())
        for (const Json& one : object[key])
            if (one.is_object())
                out.push_back(one);
    return out;
}

Json effectsIn(const Json& notes) {
    if (notes.is_object() && notes.contains("extFx") && notes["extFx"].is_object() &&
        numberIn(notes["extFx"], "version") == 1.0)
        return notes["extFx"];
    return Json::object();
}

std::string lowerCase(std::string text) {
    std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; });
    return text;
}

std::string trimmed(const std::string& text) {
    constexpr std::string_view kSpaces = " \t\n\v\f\r";
    const std::size_t first = text.find_first_not_of(kSpaces);
    return first == std::string::npos ? std::string()
                                      : text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

std::vector<std::string> nameKeys(const std::string& name) {
    std::vector<std::string> keys;
    const auto push = [&](const std::string& key) {
        std::string low = lowerCase(key);
        if (!low.empty() && std::ranges::find(keys, low) == keys.end())
            keys.push_back(std::move(low));
    };
    push(name);
    // As the web's own copy of `sanitizeNodeName`: spaces in a row become one `_`, and `\` goes too
    std::string plain;
    bool space = false;
    for (const char c : name) {
        const bool here = c == ' ' || (c >= '\t' && c <= '\r');
        if (here && !space)
            plain += '_';
        space = here;
        if (!here && c != '.' && c != ':' && c != '[' && c != ']' && c != '/' && c != '\\')
            plain += c;
    }
    push(plain);
    const std::size_t last = plain.find_last_not_of("0123456789");
    if (last != std::string::npos && last > 0 && last + 1 < plain.size() && plain[last] == '_')
        push(plain.substr(0, last));
    return keys;
}

std::vector<std::string> keysUpTo(const ThreeTree& tree, std::size_t object, std::size_t top) {
    std::vector<std::string> out;
    for (std::optional<std::size_t> at = object; at; at = tree.objects[*at].parent) {
        for (std::string& key : nameKeys(tree.objects[*at].name))
            out.push_back(std::move(key));
        for (std::string& key : nameKeys(textIn(tree.objects[*at].userData, "rawName")))
            out.push_back(std::move(key));
        if (*at == top)
            break;
    }
    return out;
}

std::vector<OnBody> partsOnBody(const ThreeTree& tree) {
    std::vector<std::size_t> tops;
    for (const char* name : {"BODY", "STEER", "DRIVER"}) {
        std::optional<std::size_t> found;
        tree.traverse([&](std::size_t o) {
            if (!found && tree.objects[o].name == name)
                found = o;
        });
        if (found)
            tops.push_back(*found);
    }
    std::vector<OnBody> out;
    for (const std::size_t top : tops)
        tree.traverse(top, [&](std::size_t o) {
            // Not what another of them has taken with it
            for (std::size_t at = o; at != top; at = *tree.objects[at].parent)
                if (std::ranges::find(tops, at) != tops.end())
                    return;
            out.push_back({o, top});
        });
    return out;
}

std::optional<std::size_t> nodeNamed(const ThreeTree& tree, const std::string& name) {
    if (name.empty())
        return std::nullopt;
    std::optional<std::size_t> found;
    tree.traverse([&](std::size_t o) {
        if (!found && tree.objects[o].name == name)
            found = tree.objects[o].node;
    });
    for (const std::string& key : nameKeys(name))
        tree.traverse([&](std::size_t o) {
            if (!found && std::ranges::count(nameKeys(tree.objects[o].name), key) > 0)
                found = tree.objects[o].node;
        });
    return found;
}

} // namespace lcd
