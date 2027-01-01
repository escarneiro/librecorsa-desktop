#include "content/mod_manifest.hpp"

#include "content/json_numbers.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <set>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr int kFormat = 1;
constexpr std::size_t kMostProblems = 50;

/// The code points of UTF-8 text (bytes that aren't UTF-8 count one each: nlohmann refuses such text anyway)
std::vector<char32_t> codePoints(const std::string& text) {
    std::vector<char32_t> out;
    for (std::size_t i = 0; i < text.size();) {
        const auto b = static_cast<unsigned char>(text[i]);
        const int extra = b < 0x80 ? 0 : (b >> 5) == 0x6 ? 1 : (b >> 4) == 0xE ? 2 : (b >> 3) == 0x1E ? 3 : 0;
        char32_t cp = extra == 0 ? b : extra == 1 ? (b & 0x1F) : extra == 2 ? (b & 0x0F) : (b & 0x07);
        std::size_t j = 1;
        for (; j <= static_cast<std::size_t>(extra) && i + j < text.size(); j++)
            cp = (cp << 6) | (static_cast<unsigned char>(text[i + j]) & 0x3F);
        out.push_back(cp);
        i += j;
    }
    return out;
}

/// JavaScript's `length`: UTF-16 code units
std::size_t jsLength(const std::string& text) {
    std::size_t n = 0;
    for (const char32_t cp : codePoints(text))
        n += cp > 0xFFFF ? 2 : 1;
    return n;
}

/// What JavaScript's `trim` and `\s` take as space: WhiteSpace and LineTerminator
bool isJsSpace(char32_t c) {
    return c == 0x09 || c == 0x0A || c == 0x0B || c == 0x0C || c == 0x0D || c == 0x20 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 ||
           c == 0xFEFF;
}

bool isLower(char c) { return c >= 'a' && c <= 'z'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isHex(char c) { return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

/// `^[a-z0-9][a-z0-9_-]{0,most}$`
bool isIdPart(std::string_view s, std::size_t most) {
    if (s.empty() || s.size() > most + 1 || !(isLower(s[0]) || isDigit(s[0])))
        return false;
    return std::ranges::all_of(s.substr(1), [](char c) { return isLower(c) || isDigit(c) || c == '_' || c == '-'; });
}

bool isLocalId(const std::string& s) { return isIdPart(s, 15); }

bool isHexColour(const std::string& s) {
    return s.size() == 7 && s[0] == '#' && std::all_of(s.begin() + 1, s.end(), isHex);
}

bool endsWithNoCase(const std::string& s, std::string_view end) {
    if (s.size() < end.size())
        return false;
    return std::equal(end.begin(), end.end(), s.end() - static_cast<std::ptrdiff_t>(end.size()), [](char a, char b) {
        return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b - 'A' + 'a') : b);
    });
}

/// A file ending the web's pattern asks for, and how its message writes the pattern
struct Ending {
    std::vector<std::string_view> ends;
    const char* said;

    bool fits(const std::string& path) const {
        return std::ranges::any_of(ends, [&](std::string_view e) { return endsWithNoCase(path, e); });
    }
};
const Ending kImages{{".png", ".jpg", ".jpeg", ".webp", ".ktx2"}, ".(png|jpe?g|webp|ktx2)"};
const Ending kAtlas{{".png", ".jpg", ".jpeg", ".webp"}, ".(png|jpe?g|webp)"};
const Ending kJson{{".json"}, ".json"};
const Ending kGlb{{".glb"}, ".glb"};

const std::vector<std::string> kDirections{"clockwise", "anticlockwise"};
const std::vector<std::string> kCircuitTypes{"permanent", "street", "oval", "hillclimb"};
const std::vector<std::string> kCarClasses{"f1",    "gt3",     "hypercar", "proto",
                                           "stock", "classic", "road",     "fs"};
const std::vector<std::string> kFinishes{"gloss", "satin", "matte", "metallic", "chrome"};
const std::vector<std::string> kAtlasLayouts{"views", "unfolded"};
const std::vector<std::string> kTimesOfDay{"dawn", "morning", "noon", "midday", "afternoon", "golden_hour", "dusk",
                                           "night"};

std::string joined(const std::vector<std::string>& words) {
    std::string out;
    for (const std::string& w : words)
        out += (out.empty() ? "" : ", ") + w;
    return out;
}

bool has(const std::vector<std::string>& words, const std::string& w) { return std::ranges::find(words, w) != words.end(); }

/// The ids of both lists, in order, each once (a JavaScript Set made of two)
std::vector<std::string> unionOf(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    std::vector<std::string> out = a;
    for (const std::string& w : b)
        if (!has(out, w))
            out.push_back(w);
    return out;
}

/// Accepted by WHATWG's URL parser as an https address with a host (`new URL(v)` doesn't throw, `hostname` isn't
/// empty), for text that already starts "https://" and has no space or control character
bool hasHttpsHost(const std::string& url) {
    std::size_t i = std::string_view("https:").size();
    while (i < url.size() && (url[i] == '/' || url[i] == '\\'))
        i++;
    const std::size_t end = url.find_first_of("/\\?#", i);
    std::string authority = url.substr(i, end == std::string::npos ? std::string::npos : end - i);
    if (const std::size_t at = authority.rfind('@'); at != std::string::npos)
        authority = authority.substr(at + 1);
    std::string host;
    std::string port;
    if (!authority.empty() && authority[0] == '[') {
        const std::size_t close = authority.find(']');
        if (close == std::string::npos)
            return false;
        const std::string inside = authority.substr(1, close - 1);
        if (inside.empty() || !std::ranges::all_of(inside, [](char c) { return isHex(c) || c == ':' || c == '.'; }) ||
            inside.find(':') == std::string::npos)
            return false;
        host = authority.substr(0, close + 1);
        const std::string after = authority.substr(close + 1);
        if (!after.empty()) {
            if (after[0] != ':')
                return false;
            port = after.substr(1);
        }
    } else {
        const std::size_t colon = authority.find(':');
        host = authority.substr(0, colon);
        if (colon != std::string::npos)
            port = authority.substr(colon + 1);
    }
    if (!std::ranges::all_of(port, isDigit))
        return false;
    if (!port.empty()) {
        const std::string digits = port.substr(std::min(port.find_first_not_of('0'), port.size()));
        if (digits.size() > 5 || (!digits.empty() && std::stol(digits) > 65535))
            return false;
    }
    if (host.empty())
        return false;
    if (host[0] == '[')
        return true;
    // Percent-decoded, then no code point a domain may not hold
    std::string decoded;
    for (std::size_t k = 0; k < host.size(); k++) {
        if (host[k] == '%' && k + 2 < host.size() && isHex(host[k + 1]) && isHex(host[k + 2])) {
            decoded += static_cast<char>(std::stoi(host.substr(k + 1, 2), nullptr, 16));
            k += 2;
        } else {
            decoded += host[k];
        }
    }
    for (const char32_t c : codePoints(decoded)) {
        if (c <= 0x20 || c == 0x7F || c == '#' || c == '%' || c == '/' || c == ':' || c == '<' || c == '>' ||
            c == '?' || c == '@' || c == '[' || c == '\\' || c == ']' || c == '^' || c == '|')
            return false;
    }
    std::string lower;
    for (const char c : decoded)
        lower += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    // Ends in a number: an IPv4 address, every part a number that fits
    std::vector<std::string> parts;
    for (std::size_t from = 0;;) {
        const std::size_t dot = lower.find('.', from);
        parts.push_back(lower.substr(from, dot == std::string::npos ? std::string::npos : dot - from));
        if (dot == std::string::npos)
            break;
        from = dot + 1;
    }
    if (parts.size() > 1 && parts.back().empty())
        parts.pop_back();
    const auto numberOf = [](const std::string& part) -> std::optional<double> {
        if (part.empty())
            return std::nullopt;
        int base = 10;
        std::string digits = part;
        if (part.size() >= 2 && part[0] == '0' && part[1] == 'x') {
            base = 16;
            digits = part.substr(2);
        } else if (part.size() >= 2 && part[0] == '0') {
            base = 8;
            digits = part.substr(1);
        }
        double value = 0.0;
        for (const char c : digits) {
            const int d = isDigit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : 99;
            if (d >= base)
                return std::nullopt;
            value = value * base + d;
        }
        return value;
    };
    const std::string& last = parts.back();
    const bool endsInNumber = (!last.empty() && std::ranges::all_of(last, isDigit)) ||
                              (last.size() >= 2 && last[0] == '0' && last[1] == 'x' &&
                               std::all_of(last.begin() + 2, last.end(), isHex));
    if (endsInNumber) {
        if (parts.size() > 4)
            return false;
        std::vector<double> numbers;
        for (const std::string& part : parts) {
            const std::optional<double> n = numberOf(part);
            if (!n)
                return false;
            numbers.push_back(*n);
        }
        for (std::size_t k = 0; k + 1 < numbers.size(); k++)
            if (numbers[k] > 255)
                return false;
        if (numbers.back() >= std::pow(256.0, static_cast<double>(5 - numbers.size())))
            return false;
    }
    return true;
}

class Problems {
public:
    void add(const std::string& where, const std::string& what) {
        if (list_.size() < kMostProblems)
            list_.push_back(where + ": " + what);
    }
    const std::vector<std::string>& list() const { return list_; }

private:
    std::vector<std::string> list_;
};

/// A field of an object; nullptr where it is missing (JavaScript's undefined)
const Json* fieldOf(const Json& object, const char* key) {
    if (!object.is_object())
        return nullptr;
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
}

std::optional<std::string> str(Problems& p, const std::string& where, const Json* v, std::size_t most = 200,
                               bool optional = false) {
    if (v == nullptr && optional)
        return std::nullopt;
    if (v == nullptr || !v->is_string() ||
        std::ranges::all_of(codePoints(v->get<std::string>()), isJsSpace)) {
        p.add(where, "must be a non-empty string");
        return std::nullopt;
    }
    const std::string s = v->get<std::string>();
    if (jsLength(s) > most)
        p.add(where, "must be at most " + std::to_string(most) + " characters");
    return s;
}

std::optional<double> num(Problems& p, const std::string& where, const Json* v, long lo, long hi, bool optional = false,
                          bool integer = false) {
    if (v == nullptr && optional)
        return std::nullopt;
    const bool ok = v != nullptr && v->is_number() && std::isfinite(v->get<double>()) &&
                    v->get<double>() >= static_cast<double>(lo) && v->get<double>() <= static_cast<double>(hi) &&
                    (!integer || std::floor(v->get<double>()) == v->get<double>());
    if (!ok) {
        p.add(where, std::string("must be ") + (integer ? "an integer" : "a number") + " from " + std::to_string(lo) +
                         " to " + std::to_string(hi));
        return std::nullopt;
    }
    return v->get<double>();
}

std::optional<std::string> oneOf(Problems& p, const std::string& where, const Json* v,
                                 const std::vector<std::string>& options, bool optional = false) {
    if (v == nullptr && optional)
        return std::nullopt;
    if (v == nullptr || !v->is_string() || !has(options, v->get<std::string>())) {
        p.add(where, "must be one of " + joined(options));
        return std::nullopt;
    }
    return v->get<std::string>();
}

std::optional<std::string> path(Problems& p, const std::string& where, const Json* v, const Ending* ending = nullptr,
                                bool optional = false) {
    if (v == nullptr && optional)
        return std::nullopt;
    if (v == nullptr || !v->is_string() || !isSafeModPath(v->get<std::string>())) {
        p.add(where, "must be a relative path inside the package (no leading /, no .., no backslashes)");
        return std::nullopt;
    }
    const std::string s = v->get<std::string>();
    if (ending != nullptr && !ending->fits(s))
        p.add(where, std::string("must end in ") + ending->said);
    return s;
}

std::optional<std::string> localId(Problems& p, const std::string& where, const Json* v, std::set<std::string>& seen) {
    if (v == nullptr || !v->is_string() || !isLocalId(v->get<std::string>())) {
        p.add(where, "must be lowercase letters, digits, - or _ (at most 16)");
        return std::nullopt;
    }
    const std::string s = v->get<std::string>();
    if (seen.contains(s))
        p.add(where, "\"" + s + "\" is used twice");
    seen.insert(s);
    return s;
}

std::optional<std::string> httpsUrl(Problems& p, const std::string& where, const Json* v) {
    if (v == nullptr)
        return std::nullopt;
    bool ok = v->is_string();
    if (ok) {
        const std::string s = v->get<std::string>();
        const std::vector<char32_t> cps = codePoints(s);
        ok = jsLength(s) <= 500 && s.starts_with("https://") && s.size() > 8 &&
             std::none_of(cps.begin() + 8, cps.end(), isJsSpace) &&
             std::ranges::none_of(cps, [](char32_t c) { return c < 0x20 || (c >= 0x7F && c <= 0x9F); }) &&
             hasHttpsHost(s);
    }
    if (!ok) {
        p.add(where, "must be an https:// address");
        return std::nullopt;
    }
    return v->get<std::string>();
}

std::optional<ManifestCredit> credit(Problems& p, const std::string& where, const Json* v, bool optional) {
    if (v == nullptr && optional)
        return std::nullopt;
    if (v == nullptr || !v->is_object()) {
        p.add(where, "must be an object with author and license");
        return std::nullopt;
    }
    ManifestCredit c;
    c.author = str(p, where + ".author", fieldOf(*v, "author"), 80).value_or("");
    c.url = httpsUrl(p, where + ".url", fieldOf(*v, "url"));
    c.authorUrl = httpsUrl(p, where + ".authorUrl", fieldOf(*v, "authorUrl"));
    c.license = str(p, where + ".license", fieldOf(*v, "license"), 120).value_or("");
    c.licenseUrl = httpsUrl(p, where + ".licenseUrl", fieldOf(*v, "licenseUrl"));
    c.note = str(p, where + ".note", fieldOf(*v, "note"), 500, true);
    return c;
}

std::vector<std::string> swatch(Problems& p, const std::string& where, const Json* v) {
    const bool ok = v != nullptr && v->is_array() && (v->size() == 2 || v->size() == 3) &&
                    std::ranges::all_of(*v, [](const Json& c) { return c.is_string() && isHexColour(c.get<std::string>()); });
    if (!ok) {
        p.add(where, "must be two or three \"#rrggbb\" colours");
        return {"#808080", "#404040"};
    }
    std::vector<std::string> out;
    for (const Json& c : *v)
        out.push_back(c.get<std::string>());
    return out;
}

/// The web's `list`: none for a missing field, a problem for anything but a list, the first `most` items read
template <class T>
std::optional<std::vector<T>> list(Problems& p, const std::string& where, const Json* v, std::size_t most,
                                   const std::function<std::optional<T>(const Json&, const std::string&)>& item) {
    if (v == nullptr)
        return std::nullopt;
    if (!v->is_array()) {
        p.add(where, "must be a list");
        return std::nullopt;
    }
    if (v->size() > most)
        p.add(where, "may hold at most " + std::to_string(most));
    std::vector<T> out;
    for (std::size_t i = 0; i < std::min(most, v->size()); i++)
        if (std::optional<T> x = item((*v)[i], where + "[" + std::to_string(i) + "]"))
            out.push_back(std::move(*x));
    return out;
}

std::optional<ManifestSkin> skin(Problems& p, const std::string& where, const Json& v, std::set<std::string>& seen) {
    if (!v.is_object()) {
        p.add(where, "must be an object");
        return std::nullopt;
    }
    const std::optional<std::string> id = localId(p, where + ".id", fieldOf(v, "id"), seen);
    const std::optional<std::vector<std::string>> files = list<std::string>(
        p, where + ".files", fieldOf(v, "files"), 64,
        [&](const Json& f, const std::string& w) { return path(p, w, &f, &kImages); });
    const std::optional<std::string> atlas = path(p, where + ".atlas", fieldOf(v, "atlas"), &kAtlas, true);
    const std::optional<std::string> finish = oneOf(p, where + ".finish", fieldOf(v, "finish"), kFinishes, true);
    const std::optional<std::string> layout = oneOf(p, where + ".layout", fieldOf(v, "layout"), kAtlasLayouts, true);
    if (atlas && files)
        p.add(where + ".files", "cannot be used together with \"atlas\"");
    if (layout && !atlas)
        p.add(where + ".layout", "needs an \"atlas\" image");
    ManifestSkin out;
    out.id = id.value_or("");
    out.name = str(p, where + ".name", fieldOf(v, "name"), 80).value_or("");
    out.swatch = swatch(p, where + ".swatch", fieldOf(v, "swatch"));
    out.dir = path(p, where + ".dir", fieldOf(v, "dir"), nullptr, true);
    out.files = files;
    out.atlas = atlas;
    out.finish = finish;
    out.layout = layout;
    out.variant = str(p, where + ".variant", fieldOf(v, "variant"), 64, true);
    if (const Json* paint = fieldOf(v, "paint"); paint && paint->is_object()) {
        const std::string at = where + ".paint";
        out.picture = path(p, at + ".picture", fieldOf(*paint, "picture"), &kAtlas, true);
        out.finishPicture = path(p, at + ".finishPicture", fieldOf(*paint, "finishPicture"), &kAtlas, true);
        out.laidOn = path(p, at + ".atlas", fieldOf(*paint, "atlas"), &kAtlas, true);
        out.laidOnFinish = oneOf(p, at + ".finish", fieldOf(*paint, "finish"), kFinishes, true);
        if (const Json* wing = fieldOf(*paint, "wingPanel"); wing && wing->is_boolean())
            out.wingPanel = wing->get<bool>();
        if (const Json* carbon = fieldOf(*paint, "carbon"); carbon && carbon->is_number())
            out.carbon = std::clamp(carbon->get<double>(), 0.0, 1.0);
        if (const Json* rim = fieldOf(*paint, "rim");
            rim && rim->is_string() && isHexColour(rim->get<std::string>()))
            out.rim = rim->get<std::string>();
    }
    return out;
}

std::optional<ManifestTrack> track(Problems& p, const std::string& where, const Json& v, std::set<std::string>& ids) {
    if (!v.is_object()) {
        p.add(where, "must be an object");
        return std::nullopt;
    }
    ManifestTrack t;
    t.id = localId(p, where + ".id", fieldOf(v, "id"), ids).value_or("");
    t.name = str(p, where + ".name", fieldOf(v, "name"), 80).value_or("");
    t.layout = str(p, where + ".layout", fieldOf(v, "layout"), 80).value_or("");
    t.country = str(p, where + ".country", fieldOf(v, "country"), 60).value_or("");
    t.city = str(p, where + ".city", fieldOf(v, "city"), 60).value_or("");
    t.lengthM = num(p, where + ".lengthM", fieldOf(v, "lengthM"), 100, 100'000).value_or(0.0);
    t.turns = num(p, where + ".turns", fieldOf(v, "turns"), 0, 500, false, true).value_or(0.0);
    t.direction = oneOf(p, where + ".direction", fieldOf(v, "direction"), kDirections).value_or("clockwise");
    t.type = oneOf(p, where + ".type", fieldOf(v, "type"), kCircuitTypes, true);
    t.data = path(p, where + ".data", fieldOf(v, "data"), &kJson).value_or("");
    t.defaultTimeOfDay = oneOf(p, where + ".defaultTimeOfDay", fieldOf(v, "defaultTimeOfDay"), kTimesOfDay, true);
    t.credit = credit(p, where + ".credit", fieldOf(v, "credit"), true);
    return t;
}

std::optional<ManifestSkin> gameCarSkin(Problems& p, const std::string& where, const Json& v,
                                        std::set<std::string>& seen, const ModKnownIds& known) {
    std::optional<ManifestSkin> s = skin(p, where, v, seen);
    if (!s || !v.is_object())
        return std::nullopt;
    const std::vector<std::string>& skinCars = known.skinCars;
    const std::vector<std::string>& atlasCars = known.atlasCars;
    const std::vector<std::string> allSkinCars = unionOf(skinCars, atlasCars);
    const Json* car = fieldOf(v, "car");
    if (car == nullptr || !car->is_string() || !has(allSkinCars, car->get<std::string>())) {
        p.add(where + ".car", "must be one of the game's cars with liveries (" + joined(allSkinCars) + ")");
        return std::nullopt;
    }
    const std::string id = car->get<std::string>();
    if (s->atlas || fieldOf(v, "atlas") != nullptr) {
        if (!has(atlasCars, id)) {
            p.add(where + ".car", "atlas liveries are supported for " + joined(atlasCars));
            return std::nullopt;
        }
        if (s->layout == "unfolded" && !has(known.unfoldedCars, id)) {
            p.add(where + ".layout", "\"unfolded\" is supported for " +
                                         (known.unfoldedCars.empty() ? std::string("no car") : joined(known.unfoldedCars)));
            return std::nullopt;
        }
    } else if (!has(skinCars, id)) {
        p.add(where + ".car", "requires an \"atlas\" image file for " + id + " (atlas cars: " + joined(atlasCars) +
                                  "; file-based skin cars: " + joined(skinCars) + ")");
        return std::nullopt;
    }
    s->car = id;
    return s;
}

std::optional<ManifestCar> car(Problems& p, const std::string& where, const Json& v, std::set<std::string>& ids,
                               const ModKnownIds& known) {
    if (!v.is_object()) {
        p.add(where, "must be an object");
        return std::nullopt;
    }
    ManifestCar c;
    const Json* physics = fieldOf(v, "physics");
    if (physics != nullptr && physics->is_string()) {
        if (has(known.vehicles, physics->get<std::string>()))
            c.physicsModel = physics->get<std::string>();
        else
            p.add(where + ".physics", "must be one of the game's vehicle models (" + joined(known.vehicles) +
                                          ") or { \"base\": \"<model>\", \"file\": \"<physics.json>\" }");
    } else if (physics != nullptr && physics->is_object()) {
        const Json* base = fieldOf(*physics, "base");
        if (base != nullptr && base->is_string() && has(known.physicsBases, base->get<std::string>()))
            c.physicsModel = base->get<std::string>();
        else
            p.add(where + ".physics.base",
                  "must be the vehicle model the physics file changes (" + joined(known.physicsBases) + ")");
        c.physicsFile = path(p, where + ".physics.file", fieldOf(*physics, "file"), &kJson).value_or("");
    } else {
        p.add(where + ".physics", "must name a vehicle model, or { \"base\": \"<model>\", \"file\": \"<physics.json>\" }");
    }
    const Json* sound = fieldOf(v, "sound");
    if (sound != nullptr && sound->is_object() && fieldOf(*sound, "dir") != nullptr) {
        c.sound.dir = path(p, where + ".sound.dir", fieldOf(*sound, "dir")).value_or("");
        c.sound.limiterRpm = num(p, where + ".sound.limiterRpm", fieldOf(*sound, "limiterRpm"), 1000, 25'000).value_or(0.0);
    } else if (const Json* borrowed = sound != nullptr ? fieldOf(*sound, "car") : nullptr;
               sound != nullptr && sound->is_object() && borrowed != nullptr && borrowed->is_string() &&
               has(known.cars, borrowed->get<std::string>())) {
        c.sound.car = borrowed->get<std::string>();
    } else {
        c.sound.car = "";
        p.add(where + ".sound", "must be { \"dir\": \"<folder>\", \"limiterRpm\": <rpm> } or { \"car\": \"<a game car id>\" }");
    }
    if (const Json* plan = fieldOf(v, "bodyPlan"); plan != nullptr) {
        const bool ok = plan->is_array() && plan->size() >= 3 && plan->size() <= 64 &&
                        std::ranges::all_of(*plan, [](const Json& pt) {
                            return pt.is_array() && pt.size() == 2 && std::ranges::all_of(pt, [](const Json& n) {
                                       return n.is_number() && std::isfinite(n.get<double>()) &&
                                              std::abs(n.get<double>()) < 10.0;
                                   });
                        });
        if (ok) {
            std::vector<std::array<double, 2>> points;
            for (const Json& pt : *plan)
                points.push_back({pt[0].get<double>(), pt[1].get<double>()});
            c.bodyPlan = points;
        } else {
            p.add(where + ".bodyPlan", "must be 3 to 64 [x, z] points in metres");
        }
    }
    c.id = localId(p, where + ".id", fieldOf(v, "id"), ids).value_or("");
    c.title = str(p, where + ".title", fieldOf(v, "title"), 80).value_or("");
    c.sub = str(p, where + ".sub", fieldOf(v, "sub"), 120).value_or("");
    c.badge = str(p, where + ".badge", fieldOf(v, "badge"), 16).value_or("");
    c.classId = oneOf(p, where + ".classId", fieldOf(v, "classId"), kCarClasses).value_or("road");
    c.year = num(p, where + ".year", fieldOf(v, "year"), 1890, 2100, false, true).value_or(2000.0);
    c.model = path(p, where + ".model", fieldOf(v, "model"), &kGlb).value_or("");
    std::set<std::string> skinIds;
    c.skins = list<ManifestSkin>(
        p, where + ".skins", fieldOf(v, "skins"), 128, [&](const Json& s, const std::string& w) {
            std::optional<ManifestSkin> parsed = skin(p, w, s, skinIds);
            if (parsed && parsed->atlas)
                p.add(w + ".atlas", "atlas liveries are only supported for built-in cars");
            return parsed;
        });
    c.credit = credit(p, where + ".credit", fieldOf(v, "credit"), true);
    return c;
}

ManifestResult validate(const Json& raw, const ModKnownIds& known) {
    Problems p;
    if (!raw.is_object())
        return {std::nullopt, {"mod.json: must be a JSON object"}};
    const Json* format = fieldOf(raw, "format");
    if (format == nullptr || !format->is_number() || format->get<double>() != kFormat) {
        p.add("format", "must be 1 (this game reads mod format 1)");
        return {std::nullopt, p.list()};
    }
    const Json* id = fieldOf(raw, "id");
    if (id == nullptr || !id->is_string() || !isModPackageId(id->get<std::string>()))
        p.add("id", "must be \"author.name\": lowercase letters, digits, - or _, one dot (author at most 16, name at most 24)");
    Manifest m;
    m.id = id != nullptr && id->is_string() ? id->get<std::string>() : "";
    m.name = str(p, "name", fieldOf(raw, "name"), 80).value_or("");
    m.version = str(p, "version", fieldOf(raw, "version"), 32).value_or("");
    m.description = str(p, "description", fieldOf(raw, "description"), 1000, true);
    m.credit = credit(p, "credit", fieldOf(raw, "credit"), false).value_or(ManifestCredit{});

    std::set<std::string> trackIds;
    m.tracks = list<ManifestTrack>(p, "tracks", fieldOf(raw, "tracks"), 32,
                                   [&](const Json& v, const std::string& w) { return track(p, w, v, trackIds); });
    std::set<std::string> skinIds;
    m.skins = list<ManifestSkin>(p, "skins", fieldOf(raw, "skins"), 256, [&](const Json& v, const std::string& w) {
        return gameCarSkin(p, w, v, skinIds, known);
    });
    std::set<std::string> carIds;
    m.cars = list<ManifestCar>(p, "cars", fieldOf(raw, "cars"), 16,
                               [&](const Json& v, const std::string& w) { return car(p, w, v, carIds, known); });

    const auto empty = [](const auto& items) { return !items || items->empty(); };
    if (empty(m.tracks) && empty(m.cars) && empty(m.skins))
        p.add("mod.json", "adds nothing: list at least one of tracks, cars or skins");
    if (!p.list().empty())
        return {std::nullopt, p.list()};
    return {std::move(m), {}};
}

void put(Json& out, const char* key, const std::optional<std::string>& value) {
    if (value)
        out[key] = *value;
}

Json creditJson(const ManifestCredit& c) {
    Json out = {{"author", c.author}, {"license", c.license}};
    put(out, "url", c.url);
    put(out, "authorUrl", c.authorUrl);
    put(out, "licenseUrl", c.licenseUrl);
    put(out, "note", c.note);
    return out;
}

Json skinJson(const ManifestSkin& s) {
    Json out = {{"id", s.id}, {"name", s.name}, {"swatch", s.swatch}};
    put(out, "dir", s.dir);
    if (s.files)
        out["files"] = *s.files;
    put(out, "atlas", s.atlas);
    put(out, "finish", s.finish);
    put(out, "layout", s.layout);
    put(out, "variant", s.variant);
    put(out, "car", s.car);
    return out;
}

} // namespace

const ModKnownIds& gameKnownIds() {
    static const ModKnownIds known{
        {"lc26",
         "lc25",
         "f1-2007",
         "cat04",
         "amg-gt3",
         "bmw-m4-gt3",
         "bmw-m6-gt3",
         "mx5-gt4",
         "aston-vantage-gte",
         "porsche-911-rsr",
         "ferrari-488-gte",
         "nissan-gtr-gt1",
         "lc-gt3",
         "mtr-496r",
         "zonda-c12r",
         "ligier-jsp4",
         "audi-r8-hit",
         "oreca-07",
         "vanwall-680",
         "lc-lmdh",
         "liana",
         "nissan-r33-jgtc",
         "nissan-r32-jtcc",
         "bmw-m1-procar",
         "vw-scirocco-gtx",
         "chaparral-2d",
         "chaparral-2d-67",
         "porsche-934-rsr",
         "copa-montana",
         "ka100"},
        {"f1-2007",
         "cat04",
         "amg-gt3",
         "bmw-m4-gt3",
         "bmw-m6-gt3",
         "mx5-gt4",
         "aston-vantage-gte",
         "porsche-911-rsr",
         "ferrari-488-gte",
         "nissan-gtr-gt1",
         "lc-gt3",
         "mtr-496r",
         "zonda-c12r",
         "ligier-jsp4",
         "audi-r8-hit",
         "oreca-07",
         "vanwall-680",
         "lc-lmdh",
         "liana",
         "nissan-r33-jgtc",
         "nissan-r32-jtcc",
         "bmw-m1-procar",
         "vw-scirocco-gtx",
         "chaparral-2d",
         "chaparral-2d-67",
         "porsche-934-rsr",
         "copa-montana"},
        {"lc26", "lc25", "amg-gt3", "bmw-m4-gt3", "lc-lmdh"},
        {"lc26", "lc25"},
        {"lc26",
         "lc25",
         "f12026-car",
         "amg-gt3",
         "liana",
         "mtr-496r",
         "lc-lmdh",
         "nissan-r33-jgtc",
         "nissan-r32-jtcc",
         "bmw-m1-procar",
         "vw-scirocco-gtx",
         "chaparral-2d",
         "chaparral-2d-67",
         "porsche-934-rsr",
         "copa-montana",
         "f1-2007",
         "cat04",
         "bmw-m6-gt3",
         "mx5-gt4",
         "aston-vantage-gte",
         "porsche-911-rsr",
         "ferrari-488-gte",
         "nissan-gtr-gt1",
         "lc-gt3",
         "zonda-c12r",
         "ligier-jsp4",
         "audi-r8-hit",
         "oreca-07",
         "vanwall-680",
         "ka100"},
        {"lc26",
         "lc25",
         "f12026-car",
         "amg-gt3",
         "liana",
         "mtr-496r",
         "lc-lmdh",
         "nissan-r33-jgtc",
         "nissan-r32-jtcc",
         "bmw-m1-procar",
         "vw-scirocco-gtx",
         "chaparral-2d",
         "chaparral-2d-67",
         "porsche-934-rsr",
         "copa-montana",
         "f1-2007",
         "cat04",
         "bmw-m6-gt3",
         "mx5-gt4",
         "aston-vantage-gte",
         "porsche-911-rsr",
         "ferrari-488-gte",
         "nissan-gtr-gt1",
         "lc-gt3",
         "zonda-c12r",
         "ligier-jsp4",
         "audi-r8-hit",
         "oreca-07",
         "vanwall-680",
         "ka100"},
    };
    return known;
}

bool isSafeModPath(const std::string& path) {
    const std::size_t length = jsLength(path);
    if (length == 0 || length > 240)
        return false;
    if (path.starts_with('/') || path.find_first_of("\\:?#") != std::string::npos)
        return false;
    if (std::ranges::any_of(path, [](char c) { return (c >= 0 && c < 0x20) || c == 0x7F; }))
        return false;
    for (std::size_t from = 0;;) {
        const std::size_t slash = path.find('/', from);
        const std::string segment = path.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
        if (segment.empty() || segment == "." || segment == "..")
            return false;
        if (slash == std::string::npos)
            return true;
        from = slash + 1;
    }
}

bool isModPackageId(const std::string& id) {
    const std::size_t dot = id.find('.');
    if (dot == std::string::npos || id.find('.', dot + 1) != std::string::npos)
        return false;
    return isIdPart(std::string_view(id).substr(0, dot), 15) && isIdPart(std::string_view(id).substr(dot + 1), 23);
}

bool isModContentId(const std::string& id) {
    constexpr std::string_view kPrefix = "mod:";
    const std::size_t slash = id.find('/');
    return id.starts_with(kPrefix) && slash != std::string::npos &&
           isModPackageId(id.substr(kPrefix.size(), slash - kPrefix.size())) && isLocalId(id.substr(slash + 1));
}

ManifestResult checkModManifest(const std::string& text, const ModKnownIds& known) {
    Json raw;
    try {
        raw = Json::parse(jsonWithoutInfinities(text));
    } catch (const Json::exception& error) {
        return {std::nullopt, {std::string("mod.json: ") + error.what()}};
    }
    return validate(raw, known);
}

std::string manifestJson(const Manifest& m) {
    Json out = {{"format", kFormat}, {"id", m.id}, {"name", m.name}, {"version", m.version}, {"credit", creditJson(m.credit)}};
    put(out, "description", m.description);
    if (m.tracks) {
        out["tracks"] = Json::array();
        for (const ManifestTrack& t : *m.tracks) {
            Json j = {{"id", t.id},           {"name", t.name},   {"layout", t.layout},       {"country", t.country},
                      {"city", t.city},       {"lengthM", t.lengthM}, {"turns", t.turns}, {"direction", t.direction},
                      {"data", t.data}};
            put(j, "type", t.type);
            put(j, "defaultTimeOfDay", t.defaultTimeOfDay);
            if (t.credit)
                j["credit"] = creditJson(*t.credit);
            out["tracks"].push_back(j);
        }
    }
    if (m.skins) {
        out["skins"] = Json::array();
        for (const ManifestSkin& s : *m.skins)
            out["skins"].push_back(skinJson(s));
    }
    if (m.cars) {
        out["cars"] = Json::array();
        for (const ManifestCar& c : *m.cars) {
            Json j = {{"id", c.id},       {"title", c.title}, {"sub", c.sub},     {"badge", c.badge},
                      {"classId", c.classId}, {"year", c.year},   {"model", c.model}};
            if (c.physicsFile)
                j["physics"] = {{"base", c.physicsModel}, {"file", *c.physicsFile}};
            else
                j["physics"] = c.physicsModel;
            if (c.bodyPlan) {
                j["bodyPlan"] = Json::array();
                for (const auto& pt : *c.bodyPlan)
                    j["bodyPlan"].push_back({pt[0], pt[1]});
            }
            if (c.skins) {
                j["skins"] = Json::array();
                for (const ManifestSkin& s : *c.skins)
                    j["skins"].push_back(skinJson(s));
            }
            if (c.sound.dir)
                j["sound"] = {{"dir", *c.sound.dir}, {"limiterRpm", c.sound.limiterRpm}};
            else
                j["sound"] = {{"car", c.sound.car.value_or("")}};
            if (c.credit)
                j["credit"] = creditJson(*c.credit);
            out["cars"].push_back(j);
        }
    }
    return out.dump();
}

} // namespace lcd
