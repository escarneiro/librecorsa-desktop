#include "content/player_settings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace lcd {

namespace {

using Json = nlohmann::ordered_json;

/// The web's `CameraMode`s (types/f1.ts) but "free", which is never saved
constexpr std::array kDrivingViews{"chase_close", "chase",   "chase_far", "chase_low",  "tv_pod",  "cockpit_shoulder",
                                   "cockpit",     "dash",    "nose",      "helicopter", "tv_side"};

/// Not a document of fields: null, a number, a list... (`isObj`)
bool isObject(const Json& v) { return v.is_object(); }

const Json* field(const Json& object, const char* key) {
    if (!isObject(object))
        return nullptr;
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

/// A field's place in the document, from the top
using Path = std::initializer_list<const char*>;

const Json* at(const Json& doc, Path path) {
    const Json* here = &doc;
    for (const char* key : path)
        if (here = field(*here, key); here == nullptr)
            return nullptr;
    return here;
}

/// The member `key` of `object` as an object, made one if it is missing or something else
Json& objectAt(Json& object, const char* key) {
    Json& member = object[key];
    if (!member.is_object())
        member = Json::object();
    return member;
}

/// Where a field is written: its parents made objects on the way
Json& placeOf(Json& doc, Path path) {
    Json* here = &doc;
    const char* const* key = path.begin();
    for (; key + 1 != path.end(); ++key)
        here = &objectAt(*here, *key);
    return (*here)[*key];
}

/// Every field this program keeps, each with the web's rule: `number` clamps a finite number into its range,
/// `boolean` takes true or false, `choice` one of its words; anything else, or nothing, leaves the default
template <class Visit> void eachField(PlayerSettings& s, Visit&& visit) {
    visit.choice({"assistPreset"}, s.assistPreset, {"pro", "semi_pro", "assisted"});
    visit.boolean({"gamepadAssist"}, s.gamepadAssist);
    visit.boolean({"autoGearbox"}, s.autoGearbox);
    visit.boolean({"autoClutch"}, s.autoClutch);
    visit.choice({"padSensitivity"}, s.padSensitivity, {"smooth", "default", "sharp"});

    const auto assist = [&visit](const char* group, AssistSliders& a) {
        visit.number({group, "selfSteerStrength"}, a.selfSteerStrength, 0.0, 1.0);
        visit.number({group, "dampingStrength"}, a.dampingStrength, 0.0, 1.0);
        visit.number({group, "speedSensitivity"}, a.speedSensitivity, 0.0, 1.0);
        visit.number({group, "slipLimitMargin"}, a.slipLimitMargin, -0.25, 0.25);
        visit.number({group, "maxSelfSteerAngleDeg"}, a.maxSelfSteerAngleDeg, 5.0, 30.0);
    };
    KeyboardSettings& k = s.keyboard;
    visit.number({"keyboardTuning", "throttleRiseS"}, k.throttleRiseS, 0.0, 1.0);
    visit.number({"keyboardTuning", "brakeRiseS"}, k.brakeRiseS, 0.0, 1.0);
    visit.number({"keyboardTuning", "steerRiseS"}, k.steerRiseS, 0.05, 1.0);
    visit.number({"keyboardTuning", "steerReturnS"}, k.steerReturnS, 0.05, 1.0);
    visit.number({"keyboardTuning", "halfThrottle"}, k.halfThrottle, 0.2, 0.9);
    visit.number({"keyboardTuning", "halfBrake"}, k.halfBrake, 0.2, 0.9);
    visit.boolean({"keyboardTuning", "exitAssist"}, k.exitAssist);
    visit.boolean({"keyboardTuning", "brakeAssist"}, k.brakeAssist);
    visit.number({"keyboardTuning", "pedalAssistStrength"}, k.pedalAssistStrength, 0.0, 1.0);
    assist("keyboardTuning", k.assist);

    PadSettings& p = s.pad;
    visit.number({"padTuning", "steeringRate"}, p.steeringRate, 0.1, 1.5);
    visit.number({"padTuning", "deadzone"}, p.deadzone, 0.0, 0.3);
    visit.number({"padTuning", "outerDeadzone"}, p.outerDeadzone, 0.0, 0.3);
    visit.number({"padTuning", "linearity"}, p.linearity, 0.5, 3.0);
    visit.number({"padTuning", "throttleGamma"}, p.throttleGamma, 0.5, 3.0);
    visit.number({"padTuning", "brakeGamma"}, p.brakeGamma, 0.5, 3.0);
    visit.number({"padTuning", "stickPedalDeadzone"}, p.stickPedalDeadzone, 0.0, 0.3);
    assist("padTuning", p.assist);

    WheelSettings& w = s.wheel;
    visit.wheelType(w);
    visit.number({"wheel", "rotationDeg"}, w.rotationDeg, 180.0, 2520.0);
    visit.number({"wheel", "brakeGamma"}, w.brakeGamma, 0.5, 3.0);
    visit.number({"wheel", "steerDeadzone"}, w.steerDeadzone, 0.0, 0.2);
    visit.number({"wheel", "steerSmoothingS"}, w.steerSmoothingS, 0.0, 0.2);
    visit.boolean({"wheel", "ffbEnabled"}, w.ffbEnabled);
    visit.number({"wheel", "ffbGain"}, w.ffbGain, 0.0, 2.0);
    visit.number({"wheel", "ffbMinForce"}, w.ffbMinForce, 0.0, 0.2);
    visit.number({"wheel", "ffbCurve"}, w.ffbCurve, 0.5, 2.0);
    visit.number({"wheel", "ffbKerb"}, w.ffbKerb, 0.0, 1.0);
    visit.number({"wheel", "ffbAbs"}, w.ffbAbs, 0.0, 1.0);
    visit.number({"wheel", "ffbSlip"}, w.ffbSlip, 0.0, 1.0);
    visit.number({"wheel", "ffbShift"}, w.ffbShift, 0.0, 1.0);
    visit.boolean({"wheel", "ffbInvert"}, w.ffbInvert);
    visit.number({"wheel", "ffbDamping"}, w.ffbDamping, 0.0, 1.0);
    visit.number({"wheel", "ffbFilterS"}, w.ffbFilterS, 0.0, 0.05);
    visit.number({"wheel", "ffbDownforceComp"}, w.ffbDownforceComp, 0.0, 1.0);
    visit.boolean({"wheel", "ffbCollisionGuard"}, w.ffbCollisionGuard);

    visit.number({"audio", "volume"}, s.audio.volume, 0.0, 1.0);
    visit.number({"audio", "kerbs"}, s.audio.kerbs, 0.0, 1.5);
    visit.boolean({"audio", "muted"}, s.audio.muted);
    visit.choice({"ui", "units", "speed"}, s.speedUnit, {"kmh", "mph"});
    visit.choice({"ui", "detail"}, s.detail, {"simple", "advanced"});
    visit.choice({"desktop", "windowMode"}, s.windowMode, {"windowed", "fullscreen"});
}

/// Reads each field from a document, as `parsePlayerSettings` does
struct Reader {
    const Json& doc;

    void number(Path path, double& value, double lo, double hi) const {
        // isNum: a finite number; JSON.parse makes every number a double
        if (const Json* v = at(doc, path); v && v->is_number()) {
            const double x = v->get<double>();
            if (std::isfinite(x))
                value = std::min(hi, std::max(lo, x));
        }
    }
    void boolean(Path path, bool& value) const {
        if (const Json* v = at(doc, path); v && v->is_boolean())
            value = v->get<bool>();
    }
    void choice(Path path, std::string& value, std::initializer_list<const char*> words) const {
        if (const Json* v = at(doc, path); v && v->is_string())
            for (const char* word : words)
                if (*v == word)
                    value = word;
    }
    void wheelType(WheelSettings& wheel) const {
        std::string type;
        choice({"wheel", "type"}, type, {"direct_drive", "belt_gear"});
        if (!type.empty()) {
            wheel.type = type;
            wheel.typeChosen = true;
        }
    }
};

/// Writes each field into a document, keeping the rest of it
struct Writer {
    Json& doc;

    void number(Path path, const double& value, double, double) const { placeOf(doc, path) = value; }
    void boolean(Path path, const bool& value) const { placeOf(doc, path) = value; }
    void choice(Path path, const std::string& value, std::initializer_list<const char*>) const {
        placeOf(doc, path) = value;
    }
    void wheelType(const WheelSettings& wheel) const {
        // A type the player never chose stays unsaved, as the web's first-run setup would still ask for it
        if (wheel.typeChosen)
            placeOf(doc, {"wheel", "type"}) = wheel.type;
    }
};

std::string nameOf(Path path) {
    std::string out;
    for (const char* key : path)
        out += (out.empty() ? "" : ".") + std::string(key);
    return out;
}

/// Lists each field by its name
struct Lister {
    std::vector<std::pair<std::string, SettingValue>>& out;

    void number(Path path, const double& value, double, double) const { out.emplace_back(nameOf(path), value); }
    void boolean(Path path, const bool& value) const { out.emplace_back(nameOf(path), value); }
    void choice(Path path, const std::string& value, std::initializer_list<const char*>) const {
        out.emplace_back(nameOf(path), value);
    }
    void wheelType(const WheelSettings& wheel) const { out.emplace_back("wheel.type", wheel.type); }
};

/// Sets the field of one name, as the reader would read it
struct Setter {
    const std::string& key;
    const SettingValue& value;
    bool& done;

    void number(Path path, double& field, double lo, double hi) const {
        if (const double* v = std::get_if<double>(&value); v && nameOf(path) == key && std::isfinite(*v)) {
            field = std::min(hi, std::max(lo, *v));
            done = true;
        }
    }
    void boolean(Path path, bool& field) const {
        if (const bool* v = std::get_if<bool>(&value); v && nameOf(path) == key) {
            field = *v;
            done = true;
        }
    }
    void choice(Path path, std::string& field, std::initializer_list<const char*> words) const {
        if (const std::string* v = std::get_if<std::string>(&value); v && nameOf(path) == key)
            for (const char* word : words)
                if (*v == word) {
                    field = word;
                    done = true;
                }
    }
    void wheelType(WheelSettings& wheel) const {
        const std::string* v = std::get_if<std::string>(&value);
        if (key == "wheel.type" && v && (*v == "direct_drive" || *v == "belt_gear")) {
            wheel = withWheelType(wheel, *v);
            done = true;
        }
    }
};

/// The web's `PAD_SENSITIVITY`: a stick's rate and dead zone for a file from before `padTuning`
void padFromSensitivity(PadSettings& pad, const std::string& sensitivity) {
    if (sensitivity == "smooth") {
        pad.steeringRate = 0.35;
        pad.deadzone = 0.07;
    } else if (sensitivity == "sharp") {
        pad.steeringRate = 0.75;
        pad.deadzone = 0.04;
    } else {
        pad.steeringRate = 0.5;
        pad.deadzone = 0.05;
    }
}

PlayerSettings parsed(const Json& raw) {
    PlayerSettings settings;
    if (!isObject(raw))
        return settings;
    if (const Json* camera = field(raw, "camera"); camera && camera->is_string() &&
                                                    isDrivingCameraMode(camera->get<std::string>()))
        settings.camera = camera->get<std::string>();
    eachField(settings, Reader{raw});
    // Older saves only have the preset: the tuning starts from it
    if (const Json* pad = field(raw, "padTuning"); pad == nullptr || !isObject(*pad))
        padFromSensitivity(settings.pad, settings.padSensitivity);
    return settings;
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

/// The text with each number too big for a double written as null. JSON.parse reads such a number as Infinity,
/// which no field takes (`isNum` wants it finite) and JSON.stringify writes as null; nlohmann/json refuses the
/// whole document instead. Numbers too small become 0 in both.
std::string withoutInfinities(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    bool inString = false;
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (inString) {
            out += c;
            if (c == '\\' && i + 1 < text.size())
                out += text[++i];
            else if (c == '"')
                inString = false;
            i++;
            continue;
        }
        if (c == '"') {
            inString = true;
            out += c;
            i++;
            continue;
        }
        if (c != '-' && !isDigit(c)) {
            out += c;
            i++;
            continue;
        }
        // A number, as 0.d... times ten to `magnitude + exponent`: d its first digit other than 0
        const std::size_t start = i;
        if (text[i] == '-')
            i++;
        long wholeDigits = 0;
        long leadingZeros = 0;
        bool nonZero = false;
        bool afterPoint = false;
        for (; i < text.size() && (isDigit(text[i]) || text[i] == '.'); i++) {
            const char d = text[i];
            if (d == '.')
                afterPoint = true;
            else if (!afterPoint && (nonZero || d != '0'))
                wholeDigits++;
            else if (afterPoint && !nonZero && d == '0')
                leadingZeros++;
            nonZero = nonZero || (d != '0' && d != '.');
        }
        long exponent = 0;
        if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
            std::size_t e = i + 1;
            const bool negative = e < text.size() && text[e] == '-';
            if (e < text.size() && (text[e] == '-' || text[e] == '+'))
                e++;
            for (; e < text.size() && isDigit(text[e]); e++)
                exponent = std::min(exponent * 10 + (text[e] - '0'), 100000L);
            if (negative)
                exponent = -exponent;
            i = e;
        }
        const std::string number = text.substr(start, i - start);
        const long power = (wholeDigits > 0 ? wholeDigits : -leadingZeros) + exponent;
        // Below 10^308 always a double; 10^309 and up never; between, as it rounds
        bool tooBig = nonZero && power > 309;
        if (nonZero && power == 309) {
            double value = 0.0;
            tooBig = std::from_chars(number.data(), number.data() + number.size(), value).ec == std::errc::result_out_of_range;
        }
        out += tooBig ? "null" : number;
    }
    return out;
}

/// The file's document, null when there is none
Json read(const std::filesystem::path& path, std::string& problem) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return nullptr;
    std::stringstream text;
    text << in.rdbuf();
    try {
        return Json::parse(withoutInfinities(text.str()));
    } catch (const Json::parse_error& e) {
        problem = path.string() + " isn't JSON (" + e.what() + "): the settings are the defaults";
        return nullptr;
    }
}

} // namespace

bool isDrivingCameraMode(const std::string& mode) {
    for (const char* view : kDrivingViews)
        if (mode == view)
            return true;
    return false;
}

PlayerSettings parsePlayerSettings(const std::string& text) {
    try {
        return parsed(Json::parse(withoutInfinities(text)));
    } catch (const Json::parse_error&) {
        return {};
    }
}

std::vector<std::pair<std::string, SettingValue>> settingFields(const PlayerSettings& settings) {
    std::vector<std::pair<std::string, SettingValue>> out;
    out.emplace_back("camera", settings.camera.value_or(""));
    PlayerSettings copy = settings;
    eachField(copy, Lister{out});
    return out;
}

bool setSettingField(PlayerSettings& settings, const std::string& key, const SettingValue& value) {
    if (key == "camera") {
        const std::string* v = std::get_if<std::string>(&value);
        if (v == nullptr || (!v->empty() && !isDrivingCameraMode(*v)))
            return false;
        settings.camera = v->empty() ? std::nullopt : std::optional(*v);
        return true;
    }
    bool done = false;
    eachField(settings, Setter{key, value, done});
    return done;
}

WheelSettings withWheelType(const WheelSettings& wheel, const std::string& type) {
    // WHEEL_TYPE_DEFAULTS and WHEEL_TYPE_MIN_FORCE
    struct Defaults {
        double deadzone, smoothing, rotation, minForce;
    };
    const auto of = [](const std::string& t) {
        return t == "belt_gear" ? Defaults{0.01, 0.025, 900.0, 0.05} : Defaults{0.0, 0.0, 1080.0, 0.0};
    };
    const Defaults now = of(wheel.type);
    const Defaults next = of(type);
    WheelSettings out = wheel;
    out.type = type == "belt_gear" ? "belt_gear" : "direct_drive";
    out.typeChosen = true;
    out.steerDeadzone = next.deadzone;
    out.steerSmoothingS = next.smoothing;
    if (wheel.rotationDeg == now.rotation)
        out.rotationDeg = next.rotation;
    if (std::abs(wheel.ffbMinForce - now.minForce) <= 1e-9)
        out.ffbMinForce = next.minForce;
    return out;
}

PlayerSettings SettingsFile::load() {
    problem_.clear();
    return parsed(read(path_, problem_));
}

void SettingsFile::save(const PlayerSettings& settings) {
    std::string unreadable;
    Json doc = read(path_, unreadable);
    std::error_code error;
    if (!unreadable.empty()) {
        // Not ours to throw away: the player may want what was in it
        std::filesystem::rename(path_, std::filesystem::path(path_) += ".unreadable", error);
        if (error)
            throw std::runtime_error("Can't move the unreadable " + path_.string() + " aside: " + error.message());
    }
    if (!doc.is_object())
        doc = Json::object();
    if (settings.camera)
        doc["camera"] = *settings.camera;
    else
        doc["camera"] = nullptr;
    PlayerSettings copy = settings;
    eachField(copy, Writer{doc});

    std::filesystem::create_directories(path_.parent_path(), error);
    if (error)
        throw std::runtime_error("Can't make " + path_.parent_path().string() + ": " + error.message());
    const std::filesystem::path next = std::filesystem::path(path_) += ".new";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << doc.dump(2) << '\n';
        out.flush();
        if (!out)
            throw std::runtime_error("Can't write " + next.string());
    }
    std::filesystem::rename(next, path_, error);
    if (error)
        throw std::runtime_error("Can't replace " + path_.string() + ": " + error.message());
}

} // namespace lcd
