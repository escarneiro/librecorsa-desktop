#include "content/setup_share.hpp"

#include "content/car_file.hpp"
#include "content/full_garage.hpp"
#include "content/garage_file.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "embedded/kShareCars.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>

namespace lcd {

namespace {

// ---- Text as JavaScript has it ----

bool isSurrogate(char16_t c) {
    return c >= 0xD800 && c <= 0xDFFF;
}

/// JavaScript's WhiteSpace and LineTerminator (`String.prototype.trim`, `\s`)
bool isJsSpace(char16_t c) {
    switch (c) {
    case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20: case 0xA0: case 0x1680: case 0x2028:
    case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
        return true;
    default:
        return c >= 0x2000 && c <= 0x200A;
    }
}

} // namespace

std::u16string trimmed(std::u16string_view text) {
    std::size_t from = 0;
    std::size_t to = text.size();
    while (from < to && isJsSpace(text[from]))
        from++;
    while (to > from && isJsSpace(text[to - 1]))
        to--;
    return std::u16string(text.substr(from, to - from));
}

namespace {

std::u16string ascii(std::string_view text) {
    return {text.begin(), text.end()};
}

bool sameText(std::u16string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char16_t x, char y) { return x == static_cast<unsigned char>(y); });
}

// ---- JSON.parse ----

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool flag = false;
    double number = 0.0;
    std::u16string text;
    std::vector<Value> items;
    /// A key given twice keeps its first place and its last value, as in a JavaScript object. Apart, so that no
    /// pair needs the Value whole before it is
    std::vector<std::u16string> keys;
    std::vector<Value> values;

    bool isRecord() const { return type == Type::Object; }
    bool isFinite() const { return type == Type::Number && std::isfinite(number); }
    const Value* at(std::string_view key) const {
        for (std::size_t i = 0; i < keys.size(); i++)
            if (sameText(keys[i], key))
                return &values[i];
        return nullptr;
    }
    void set(std::u16string key, Value value) {
        for (std::size_t i = 0; i < keys.size(); i++)
            if (keys[i] == key) {
                values[i] = std::move(value);
                return;
            }
        keys.push_back(std::move(key));
        values.push_back(std::move(value));
    }
};

Value number(double x) {
    Value v;
    v.type = Value::Type::Number;
    v.number = x;
    return v;
}
Value string(std::u16string text) {
    Value v;
    v.type = Value::Type::String;
    v.text = std::move(text);
    return v;
}
Value object() {
    Value v;
    v.type = Value::Type::Object;
    return v;
}

class Reader {
public:
    explicit Reader(std::u16string_view text) : text_(text) {}

    std::optional<Value> whole() {
        std::optional<Value> v = value();
        space();
        if (!v || at_ != text_.size())
            return std::nullopt;
        return v;
    }

private:
    std::u16string_view text_;
    std::size_t at_ = 0;

    void space() {
        while (at_ < text_.size() &&
               (text_[at_] == u' ' || text_[at_] == u'\t' || text_[at_] == u'\n' || text_[at_] == u'\r'))
            at_++;
    }
    bool word(std::u16string_view w) {
        if (text_.substr(at_, w.size()) != w)
            return false;
        at_ += w.size();
        return true;
    }
    bool digit() const { return at_ < text_.size() && text_[at_] >= u'0' && text_[at_] <= u'9'; }

    std::optional<Value> value() {
        space();
        if (at_ >= text_.size())
            return std::nullopt;
        const char16_t c = text_[at_];
        if (c == u'{')
            return members();
        if (c == u'[')
            return items();
        if (c == u'"') {
            std::optional<std::u16string> s = quoted();
            if (!s)
                return std::nullopt;
            return string(std::move(*s));
        }
        Value v;
        if (word(u"true")) {
            v.type = Value::Type::Bool;
            v.flag = true;
            return v;
        }
        if (word(u"false")) {
            v.type = Value::Type::Bool;
            return v;
        }
        if (word(u"null"))
            return v;
        if (c == u'-' || (c >= u'0' && c <= u'9'))
            return numeral();
        return std::nullopt;
    }

    std::optional<Value> numeral() {
        const std::size_t from = at_;
        if (text_[at_] == u'-')
            at_++;
        if (!digit())
            return std::nullopt;
        if (text_[at_] == u'0')
            at_++;
        else
            while (digit())
                at_++;
        if (at_ < text_.size() && text_[at_] == u'.') {
            at_++;
            if (!digit())
                return std::nullopt;
            while (digit())
                at_++;
        }
        if (at_ < text_.size() && (text_[at_] == u'e' || text_[at_] == u'E')) {
            at_++;
            if (at_ < text_.size() && (text_[at_] == u'+' || text_[at_] == u'-'))
                at_++;
            if (!digit())
                return std::nullopt;
            while (digit())
                at_++;
        }
        const std::string digits(text_.begin() + static_cast<std::ptrdiff_t>(from),
                                 text_.begin() + static_cast<std::ptrdiff_t>(at_));
        double x = 0.0;
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), x);
        // Past a double's range: Infinity or 0, as JavaScript reads it
        if (error == std::errc::result_out_of_range)
            x = std::strtod(digits.c_str(), nullptr);
        return number(x);
    }

    std::optional<std::u16string> quoted() {
        at_++;
        std::u16string out;
        while (true) {
            if (at_ >= text_.size())
                return std::nullopt;
            const char16_t c = text_[at_++];
            if (c == u'"')
                return out;
            if (c < 0x20)
                return std::nullopt;
            if (c != u'\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size())
                return std::nullopt;
            switch (text_[at_++]) {
            case u'"': out += u'"'; break;
            case u'\\': out += u'\\'; break;
            case u'/': out += u'/'; break;
            case u'b': out += u'\b'; break;
            case u'f': out += u'\f'; break;
            case u'n': out += u'\n'; break;
            case u'r': out += u'\r'; break;
            case u't': out += u'\t'; break;
            case u'u': {
                if (at_ + 4 > text_.size())
                    return std::nullopt;
                char16_t code = 0;
                for (int i = 0; i < 4; i++) {
                    const char16_t h = text_[at_++];
                    const int d = h >= u'0' && h <= u'9'   ? h - u'0'
                                  : h >= u'a' && h <= u'f' ? h - u'a' + 10
                                  : h >= u'A' && h <= u'F' ? h - u'A' + 10
                                                           : -1;
                    if (d < 0)
                        return std::nullopt;
                    code = static_cast<char16_t>(code * 16 + d);
                }
                out += code;
                break;
            }
            default:
                return std::nullopt;
            }
        }
    }

    std::optional<Value> items() {
        at_++;
        Value out;
        out.type = Value::Type::Array;
        space();
        if (at_ < text_.size() && text_[at_] == u']') {
            at_++;
            return out;
        }
        while (true) {
            std::optional<Value> item = value();
            if (!item)
                return std::nullopt;
            out.items.push_back(std::move(*item));
            space();
            if (at_ >= text_.size())
                return std::nullopt;
            const char16_t c = text_[at_++];
            if (c == u']')
                return out;
            if (c != u',')
                return std::nullopt;
        }
    }

    std::optional<Value> members() {
        at_++;
        Value out = object();
        space();
        if (at_ < text_.size() && text_[at_] == u'}') {
            at_++;
            return out;
        }
        while (true) {
            space();
            if (at_ >= text_.size() || text_[at_] != u'"')
                return std::nullopt;
            std::optional<std::u16string> key = quoted();
            if (!key)
                return std::nullopt;
            space();
            if (at_ >= text_.size() || text_[at_] != u':')
                return std::nullopt;
            at_++;
            std::optional<Value> item = value();
            if (!item)
                return std::nullopt;
            out.set(std::move(*key), std::move(*item));
            space();
            if (at_ >= text_.size())
                return std::nullopt;
            const char16_t c = text_[at_++];
            if (c == u'}')
                return out;
            if (c != u',')
                return std::nullopt;
        }
    }
};

// ---- JSON.stringify ----

void quote(std::u16string& out, std::u16string_view text) {
    static constexpr char kHex[] = "0123456789abcdef";
    out += u'"';
    for (std::size_t i = 0; i < text.size(); i++) {
        const char16_t c = text[i];
        const auto escaped = [&out](char16_t code) {
            out += u"\\u";
            for (int shift = 12; shift >= 0; shift -= 4)
                out += static_cast<char16_t>(kHex[(code >> shift) & 0xF]);
        };
        switch (c) {
        case u'"': out += u"\\\""; continue;
        case u'\\': out += u"\\\\"; continue;
        case u'\b': out += u"\\b"; continue;
        case u'\f': out += u"\\f"; continue;
        case u'\n': out += u"\\n"; continue;
        case u'\r': out += u"\\r"; continue;
        case u'\t': out += u"\\t"; continue;
        default: break;
        }
        if (c < 0x20) {
            escaped(c);
        } else if (c >= 0xD800 && c <= 0xDBFF) {
            // A pair stays as it is; a lone half is written as its escape (well-formed JSON.stringify)
            if (i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) {
                out += c;
                out += text[++i];
            } else {
                escaped(c);
            }
        } else if (c >= 0xDC00 && c <= 0xDFFF) {
            escaped(c);
        } else {
            out += c;
        }
    }
    out += u'"';
}

/// An object written as JSON.stringify writes it, with `indent` spaces a level or on one line
class Writer {
public:
    explicit Writer(int indent) : indent_(indent) {}

    void open() {
        out_ += u'{';
        depth_++;
        first_ = true;
    }
    void close() {
        depth_--;
        if (!first_)
            line();
        out_ += u'}';
        first_ = false;
    }
    void key(std::string_view name) {
        if (!first_)
            out_ += u',';
        line();
        quote(out_, ascii(name));
        out_ += u':';
        if (indent_ > 0)
            out_ += u' ';
        first_ = false;
    }
    void number(std::string_view name, double x) {
        key(name);
        // JSON has no word for NaN or the infinities
        out_ += ascii(std::isfinite(x) ? js::text(x) : "null");
    }
    void text(std::string_view name, std::u16string_view value) {
        key(name);
        quote(out_, value);
    }
    void inside(std::string_view name) {
        key(name);
        open();
    }
    std::u16string done() { return std::move(out_); }

private:
    int indent_;
    int depth_ = 0;
    bool first_ = true;
    std::u16string out_;

    void line() {
        if (indent_ <= 0)
            return;
        out_ += u'\n';
        out_.append(static_cast<std::size_t>(depth_ * indent_), u' ');
    }
};

std::u16string setupJson(const SharedSetup& setup, int indent) {
    Writer w(indent);
    w.open();
    w.number("v", 1);
    w.text("vehicle", ascii(setup.vehicle));
    if (setup.name)
        w.text("name", *setup.name);
    if (!setup.chassis.empty()) {
        w.inside("chassis");
        for (const auto& [field, value] : setup.chassis)
            w.number(kChassisFieldNames[field], value);
        w.close();
    }
    if (setup.tyres) {
        w.inside("tyre");
        w.inside("coldPressurePsi");
        static constexpr std::array<std::string_view, 4> kWheels{"fl", "fr", "rl", "rr"};
        for (std::size_t i = 0; i < 4; i++)
            w.number(kWheels[i], setup.tyres->pressures[i]);
        w.close();
        w.inside("camberDeg");
        w.number("front", setup.tyres->frontCamber);
        w.number("rear", setup.tyres->rearCamber);
        w.close();
        w.close();
    }
    if (setup.compound)
        w.text("compound", ascii(*setup.compound));
    if (setup.aero)
        w.text("aero", ascii(*setup.aero));
    if (!setup.tuner.empty()) {
        w.inside("tuner");
        for (const auto& [dial, value] : setup.tuner)
            w.number(kTunerDialNames[dial], value);
        w.close();
    }
    if (setup.tcScale)
        w.number("tcScale", kSetupScale);
    if (setup.absScale)
        w.number("absScale", kSetupScale);
    w.close();
    return w.done();
}

// ---- The cars ----

const std::map<std::string, ShareCar, std::less<>>& shareCars() {
    static const auto cars = [] {
        std::map<std::string, ShareCar, std::less<>> out;
        const auto all = nlohmann::ordered_json::parse(std::begin(kShareCars), std::end(kShareCars));
        for (const auto& [id, car] : all.items()) {
            ShareCar one;
            one.label = car.at("label").get<std::string>();
            one.f1 = car.at("f1").get<bool>();
            one.compound = car.at("compound").get<std::string>();
            one.garage = garageTablesOf(car.at("garage").dump(), "setup-share-cars." + id);
            out.emplace(id, std::move(one));
        }
        return out;
    }();
    return cars;
}

constexpr std::array<std::string_view, 6> kCompounds{"supersoft", "soft", "medium", "hard", "intermediate", "wet"};
constexpr std::array<std::string_view, 3> kAeroPresets{"low_downforce", "balanced", "high_downforce"};

struct Bounds {
    double min;
    double max;
    double step;
};
/// `TUNER_BOUNDS`, by `kTunerDialNames`
constexpr std::array<Bounds, kTunerDials> kTunerBounds{{{0, 12, 1},
                                                       {1, 12, 1},
                                                       {0, 12, 1},
                                                       {0, 12, 1},
                                                       {45, 80, 0.1},
                                                       {0, 6, 0.1},
                                                       {1, 12, 1},
                                                       {1, 12, 1},
                                                       {1, 12, 1},
                                                       {1, 5, 1},
                                                       {0, 500, 5},
                                                       {0, 500, 5}}};

constexpr std::size_t kArbFront = 6;
constexpr std::size_t kArbRear = 7;
/// A bar at or below this is taken off (`ARB_DETACHED_PCT`)
constexpr double kArbDetached = -100.0;

std::size_t chassisField(std::string_view name) {
    const auto found = std::ranges::find(kChassisFieldNames, name);
    return static_cast<std::size_t>(found - kChassisFieldNames.begin());
}

double clampStep(double n, double min, double max, double step) {
    return js::fixed(js::max(min, js::min(max, js::round(n / step) * step)), 3);
}

/// The chassis offsets other than 0 once clamped to the car's sheet (`clampChassisToCarSheet`)
std::vector<std::pair<std::size_t, double>> chassisChanges(const ShareCar& car, const ChassisSetup& chassis) {
    const ChassisSetup clamped =
        clampedToSheet(car.garage.sheet, SetupState{.chassis = chassis, .tyres = {}, .tuner = {}}).chassis;
    std::vector<std::pair<std::size_t, double>> out;
    for (std::size_t i = 0; i < kChassisFields; i++)
        if (clamped.values[i] != 0.0)
            out.emplace_back(i, clamped.values[i]);
    return out;
}

/// The dials clamped to the car's sheet in the order it sets them (`clampTunerToCarSheet`)
std::vector<std::pair<std::size_t, double>> tunerOnSheet(const std::vector<SetupGroup>& sheet, bool f1,
                                                         const GarageTuner& tuner) {
    const SetupState clamped = clampedToSheet(sheet, SetupState{.chassis = {}, .tyres = {}, .tuner = tuner});
    std::vector<std::pair<std::size_t, double>> out;
    for (const SetupGroup& group : sheet)
        for (const SetupRow& row : group.rows)
            if (row.kind == SetupRow::Kind::Tuner && clamped.tuner[row.field] &&
                std::ranges::find(out, row.field, &std::pair<std::size_t, double>::first) == out.end())
                out.emplace_back(row.field, *clamped.tuner[row.field]);
    // The differential's dials: the F1 sheet's cars turn them in the cockpit, any other car's are dropped
    for (const TunerDial dial : {TunerDial::DiffEntry, TunerDial::DiffMid, TunerDial::DiffExit}) {
        const auto i = static_cast<std::size_t>(dial);
        const auto kept = std::ranges::find(out, i, &std::pair<std::size_t, double>::first);
        if (!f1) {
            if (kept != out.end())
                out.erase(kept);
        } else if (kept == out.end() && tuner[i] && std::isfinite(*tuner[i])) {
            out.emplace_back(i, js::min(12.0, js::max(1.0, js::round(*tuner[i]))));
        }
    }
    return out;
}

GarageTuner asTuner(const std::vector<std::pair<std::size_t, double>>& dials) {
    GarageTuner out{};
    for (const auto& [dial, value] : dials)
        out[dial] = value;
    return out;
}

/// A level from before the one scale on the car it was set on (`tcLevelOnScale`, `absLevelOnScale`)
double onScale(double level, const Value* scale, const std::optional<std::array<int, 13>>& old) {
    if (scale && scale->type == Value::Type::Number && scale->number == kSetupScale)
        return level;
    const auto at = static_cast<std::size_t>(js::max(0.0, js::min(12.0, js::round(level))));
    return old ? (*old)[at] : static_cast<double>(at);
}

std::optional<SharedSetup> parsed(const Value& raw) {
    if (!raw.isRecord())
        return std::nullopt;
    if (const Value* v = raw.at("v"); v && !(v->type == Value::Type::Number && v->number == 1.0))
        return std::nullopt;
    const Value* vehicle = raw.at("vehicle");
    if (!vehicle || vehicle->type != Value::Type::String)
        return std::nullopt;
    // The 2026 Prototype's old id
    const std::string id = sameText(vehicle->text, "vf26") ? "lc26" : std::string();
    std::string model = id;
    if (model.empty()) {
        if (std::ranges::any_of(vehicle->text, [](char16_t c) { return c > 0x7F; }))
            return std::nullopt;
        model.assign(vehicle->text.begin(), vehicle->text.end());
    }
    const ShareCar* car = shareCar(model);
    if (!car)
        return std::nullopt;
    SharedSetup out;
    out.vehicle = model;

    if (const Value* name = raw.at("name"); name && name->type == Value::Type::String) {
        // Direction marks and line breaks become a space; then trimmed and cut, as UTF-16
        std::u16string clean;
        bool inRun = false;
        for (const char16_t c : name->text) {
            const bool mark = (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || c == 0x200E ||
                              c == 0x200F || c == u'\r' || c == u'\n' || c == u'\t';
            if (mark && !inRun)
                clean += u' ';
            else if (!mark)
                clean += c;
            inRun = mark;
        }
        clean = trimmed(clean).substr(0, 40);
        if (!clean.empty())
            out.name = clean;
    }

    if (const Value* chassis = raw.at("chassis")) {
        if (!chassis->isRecord())
            return std::nullopt;
        ChassisSetup given{};
        for (std::size_t i = 0; i < kChassisFields; i++) {
            const Value* value = chassis->at(kChassisFieldNames[i]);
            if (!value)
                continue;
            if (!value->isFinite())
                return std::nullopt;
            given.values[i] =
                (i == kArbFront || i == kArbRear) && value->number <= kArbDetached ? kArbDetached : value->number;
        }
        out.chassis = chassisChanges(*car, given);
    }

    if (const Value* tyre = raw.at("tyre")) {
        if (!tyre->isRecord())
            return std::nullopt;
        // `wheelPressuresOf`: each wheel's, or each axle's as saved before
        const Value* psi = tyre->at("coldPressurePsi");
        std::optional<std::array<double, 4>> pressures;
        if (psi && psi->type != Value::Type::Null && (psi->type == Value::Type::Object || psi->type == Value::Type::Array)) {
            const auto finite = [psi](std::string_view k) {
                const Value* v = psi->isRecord() ? psi->at(k) : nullptr;
                return v && v->isFinite() ? std::optional<double>(v->number) : std::nullopt;
            };
            const auto fl = finite("fl");
            const auto fr = finite("fr");
            const auto rl = finite("rl");
            const auto rr = finite("rr");
            const auto front = finite("front");
            const auto rear = finite("rear");
            if (fl && fr && rl && rr)
                pressures = std::array{*fl, *fr, *rl, *rr};
            else if (front && rear)
                pressures = std::array{*front, *front, *rear, *rear};
        }
        const Value* camber = tyre->at("camberDeg");
        const Value* front = camber && camber->isRecord() ? camber->at("front") : nullptr;
        const Value* rear = camber && camber->isRecord() ? camber->at("rear") : nullptr;
        if (!pressures || !front || !front->isFinite() || !rear || !rear->isFinite())
            return std::nullopt;
        TyreSetup tyres;
        for (std::size_t i = 0; i < 4; i++)
            tyres.pressures[i] = clampStep((*pressures)[i], 10, 50, 0.1);
        tyres.frontCamber = clampStep(front->number, -8, 2, 0.1);
        tyres.rearCamber = clampStep(rear->number, -8, 2, 0.1);
        out.tyres = tyres;
    }

    const auto oneOf = [](const Value* value, const auto& words) -> std::optional<std::optional<std::string>> {
        if (!value)
            return std::optional<std::string>();
        if (value->type != Value::Type::String)
            return std::nullopt;
        for (const std::string_view w : words)
            if (sameText(value->text, w))
                return std::optional<std::string>(std::string(w));
        return std::nullopt;
    };
    const auto compound = oneOf(raw.at("compound"), kCompounds);
    if (!compound)
        return std::nullopt;
    out.compound = *compound;
    const auto aero = oneOf(raw.at("aero"), kAeroPresets);
    if (!aero)
        return std::nullopt;
    out.aero = *aero;

    if (const Value* tuner = raw.at("tuner")) {
        if (!tuner->isRecord())
            return std::nullopt;
        GarageTuner given{};
        for (std::size_t i = 0; i < kTunerDials; i++) {
            const Value* value = tuner->at(kTunerDialNames[i]);
            if (!value)
                continue;
            if (!value->isFinite())
                return std::nullopt;
            given[i] = clampStep(value->number, kTunerBounds[i].min, kTunerBounds[i].max, kTunerBounds[i].step);
        }
        auto& tc = given[static_cast<std::size_t>(TunerDial::TractionLevel)];
        if (tc)
            tc = onScale(*tc, raw.at("tcScale"), car->garage.oldTractionLevels);
        auto& abs = given[static_cast<std::size_t>(TunerDial::AbsLevel)];
        if (abs)
            abs = onScale(*abs, raw.at("absScale"), car->garage.oldAbsLevels);
        out.tuner = tunerOnSheet(car->garage.sheet, car->f1, given);
        const auto has = [&out](TunerDial dial) {
            return std::ranges::find(out.tuner, static_cast<std::size_t>(dial),
                                     &std::pair<std::size_t, double>::first) != out.tuner.end();
        };
        out.tcScale = has(TunerDial::TractionLevel);
        out.absScale = has(TunerDial::AbsLevel);
    }

    // So that a shared setup never swells a lap's upload or the storage
    if (setupJson(out, 0).size() > kSharedSetupMost)
        return std::nullopt;
    return out;
}

/// `{ v: 1, vehicle }`, what the web shares when the setup isn't one
SharedSetup onlyVehicle(std::string_view vehicle) {
    SharedSetup out;
    out.vehicle = std::string(vehicle);
    return out;
}

std::optional<SharedSetup> parsedText(std::u16string_view json) {
    const std::optional<Value> raw = Reader(json).whole();
    return raw ? parsed(*raw) : std::nullopt;
}

// ---- base64url ----

constexpr std::string_view kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::u16string toBase64Url(std::string_view bytes) {
    std::u16string out;
    std::size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const auto n = static_cast<unsigned>(static_cast<unsigned char>(bytes[i]) << 16 |
                                             static_cast<unsigned char>(bytes[i + 1]) << 8 |
                                             static_cast<unsigned char>(bytes[i + 2]));
        for (int s = 18; s >= 0; s -= 6)
            out += static_cast<char16_t>(kBase64[(n >> s) & 63]);
    }
    if (const std::size_t left = bytes.size() - i; left > 0) {
        unsigned n = static_cast<unsigned>(static_cast<unsigned char>(bytes[i]) << 16);
        if (left == 2)
            n |= static_cast<unsigned>(static_cast<unsigned char>(bytes[i + 1]) << 8);
        for (std::size_t k = 0; k <= left; k++)
            out += static_cast<char16_t>(kBase64[(n >> (18 - 6 * k)) & 63]);
    }
    for (char16_t& c : out)
        c = c == u'+' ? u'-' : c == u'/' ? u'_' : c;
    return out;
}

/// `fromBase64Url`: padded, then read as `atob` reads (forgiving-base64)
std::optional<std::string> fromBase64Url(std::u16string_view code) {
    std::u16string data(code);
    for (char16_t& c : data)
        c = c == u'-' ? u'+' : c == u'_' ? u'/' : c;
    data += std::u16string_view(u"===").substr((code.size() + 3) % 4);
    if (data.size() % 4 == 0) {
        for (int k = 0; k < 2 && !data.empty() && data.back() == u'='; k++)
            data.pop_back();
    }
    if (data.size() % 4 == 1)
        return std::nullopt;
    std::string out;
    unsigned buffer = 0;
    int bits = 0;
    for (const char16_t c : data) {
        const std::size_t at = c < 0x80 ? kBase64.find(static_cast<char>(c)) : std::string_view::npos;
        if (at == std::string_view::npos)
            return std::nullopt;
        buffer = buffer << 6 | static_cast<unsigned>(at);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((buffer >> bits) & 0xFF);
        }
    }
    return out;
}

} // namespace

const ShareCar* shareCar(std::string_view vehicle) {
    // With the fuller garage a code carries its rows too; another player's game keeps what its own sheet has
    static const auto full = [] {
        auto all = shareCars();
        for (auto& [id, car] : all)
            car.garage.sheet = fullSheet(id, std::move(car.garage.sheet));
        return all;
    }();
    const auto& cars = fullGarageOffered() ? full : shareCars();
    const auto found = cars.find(vehicle);
    return found == cars.end() ? nullptr : &found->second;
}

std::optional<SharedSetup> parseSharedSetup(std::u16string_view json) {
    return parsedText(json);
}

std::optional<SharedSetup> decodeSetupShareCode(std::u16string_view input) {
    const std::u16string text = trimmed(input);
    if (text.empty() || text.size() > kSharedSetupMost * 2)
        return std::nullopt;
    // JSON pasted or read from a file
    if (text.front() == u'{')
        return parsedText(text);
    // A code, with the spaces and line breaks a chat program may put in it
    std::u16string compact;
    for (const char16_t c : text)
        if (!isJsSpace(c))
            compact += c;
    if (!compact.starts_with(kShareCodePrefix))
        return std::nullopt;
    const std::u16string_view payload = std::u16string_view(compact).substr(kShareCodePrefix.size());
    if (payload.empty() || !std::ranges::all_of(payload, [](char16_t c) {
            return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') || c == u'_' ||
                   c == u'-';
        }))
        return std::nullopt;
    const std::optional<std::string> bytes = fromBase64Url(payload);
    if (!bytes)
        return std::nullopt;
    const std::u16string decoded = fromUtf8(*bytes);
    if (decoded.size() > kSharedSetupMost)
        return std::nullopt;
    return parsedText(decoded);
}

std::string sharedSetupJson(const SharedSetup& setup, int indent) {
    return toUtf8(setupJson(setup, indent));
}

std::u16string encodeSetupShareCode(const SharedSetup& setup) {
    const std::optional<SharedSetup> clean = parsedText(setupJson(setup, 0));
    if (!clean)
        return {};
    return std::u16string(kShareCodePrefix) + toBase64Url(toUtf8(setupJson(*clean, 0)));
}

SharedSetup buildSharedSetup(std::string_view vehicle, std::u16string_view name, const ChassisSetup& chassis,
                             const std::optional<TyreSetup>& tyres, std::optional<std::string> compound,
                             std::optional<std::string> aero, const GarageTuner& tuner) {
    const ShareCar* car = shareCar(vehicle);
    if (!car)
        return onlyVehicle(vehicle);
    // What the web hands its parse: an object of the player's setup, with today's scales
    Value raw = object();
    raw.set(u"v", number(1));
    raw.set(u"vehicle", string(ascii(vehicle)));
    if (const std::u16string clean = trimmed(name).substr(0, 40); !clean.empty())
        raw.set(u"name", string(clean));
    if (const auto changes = chassisChanges(*car, chassis); !changes.empty()) {
        Value given = object();
        for (const auto& [field, value] : changes)
            given.set(ascii(kChassisFieldNames[field]), number(value));
        raw.set(u"chassis", std::move(given));
    }
    if (tyres) {
        Value psi = object();
        static constexpr std::array<std::u16string_view, 4> kWheels{u"fl", u"fr", u"rl", u"rr"};
        for (std::size_t i = 0; i < 4; i++)
            psi.set(std::u16string(kWheels[i]), number(tyres->pressures[i]));
        Value camber = object();
        camber.set(u"front", number(tyres->frontCamber));
        camber.set(u"rear", number(tyres->rearCamber));
        Value tyre = object();
        tyre.set(u"coldPressurePsi", std::move(psi));
        tyre.set(u"camberDeg", std::move(camber));
        raw.set(u"tyre", std::move(tyre));
    }
    if (compound)
        raw.set(u"compound", string(ascii(*compound)));
    if (aero)
        raw.set(u"aero", string(ascii(*aero)));
    if (const auto dials = tunerOnSheet(car->garage.sheet, car->f1, tuner); !dials.empty()) {
        Value given = object();
        for (const auto& [dial, value] : dials)
            given.set(ascii(kTunerDialNames[dial]), number(value));
        raw.set(u"tuner", std::move(given));
    }
    raw.set(u"tcScale", number(kSetupScale));
    raw.set(u"absScale", number(kSetupScale));
    return parsed(raw).value_or(onlyVehicle(vehicle));
}

ResolvedSetup resolveSetupForCar(const SharedSetup& shared, std::string_view vehicle,
                                 const GarageData& garage, bool f1, const TyreSetup& tyres,
                                 const TyreSetupLimits& limits, const GarageTuner& tuner,
                                 std::optional<double> fuelOffset, std::string_view preset) {
    ResolvedSetup out;
    ChassisSetup chassis{};
    for (const auto& [field, value] : shared.chassis)
        chassis.values[field] = value;
    if (fuelOffset)
        chassis.values[chassisField("fuelDeltaKg")] = *fuelOffset;
    out.chassis = clampedToSheet(garage.sheet, SetupState{.chassis = chassis, .tyres = {}, .tuner = {}}).chassis;
    const TyreSetup given = shared.tyres.value_or(tyres);
    const auto within = [](double x, const std::array<double, 2>& range) {
        return js::min(range[1], js::max(range[0], x));
    };
    for (std::size_t i = 0; i < 4; i++)
        out.tyres.pressures[i] = within(given.pressures[i], limits.pressure);
    out.tyres.frontCamber = within(given.frontCamber, limits.frontCamber);
    out.tyres.rearCamber = within(given.rearCamber, limits.rearCamber);
    // The player's dials, those the setup has over them
    GarageTuner merged = tuner;
    const ShareCar* from = shareCar(shared.vehicle);
    for (const auto& [dial, value] : shared.tuner) {
        double level = value;
        if (from && dial == static_cast<std::size_t>(TunerDial::TractionLevel) && !shared.tcScale)
            level = onScale(level, nullptr, from->garage.oldTractionLevels);
        if (from && dial == static_cast<std::size_t>(TunerDial::AbsLevel) && !shared.absScale)
            level = onScale(level, nullptr, from->garage.oldAbsLevels);
        merged[dial] = level;
    }
    out.tuner = aidsOnPreset(asTuner(tunerOnSheet(garage.sheet, f1, merged)), garage, preset);
    out.differentCar = shared.vehicle != vehicle;
    return out;
}

SharedSetupSummary summaryOf(const SharedSetup& setup) {
    SharedSetupSummary out;
    out.aero = setup.aero;
    out.compound = setup.compound;
    out.chassisChanges = setup.chassis.size();
    for (const auto& [dial, value] : setup.tuner)
        if (dial == static_cast<std::size_t>(TunerDial::BrakeBiasPct))
            out.brakeBias = js::toFixed(value, 1);
    return out;
}

std::string setupFileName(const SharedSetup& setup, std::string_view fallback) {
    const auto safe = [fallback](std::u16string_view text) {
        std::string out;
        bool run = false;
        for (const char16_t c : text) {
            const bool keep = (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') ||
                              c == u'_' || c == u'-';
            if (keep)
                out += static_cast<char>(c);
            else if (!run)
                out += '-';
            run = !keep;
        }
        const std::size_t from = out.find_first_not_of('-');
        if (from == std::string::npos)
            return std::string(fallback);
        return out.substr(from, out.find_last_not_of('-') - from + 1);
    };
    return "setup-" + safe(ascii(setup.vehicle)) + "-" + safe(setup.name ? *setup.name : fromUtf8(fallback)) + ".json";
}

std::u16string fromUtf8(std::string_view bytes) {
    // The WHATWG decoder: each byte that can't go on a sequence is one U+FFFD, and the sequence is tried again from it
    std::u16string out;
    std::size_t i = 0;
    const auto put = [&out](char32_t code) {
        if (code >= 0x10000) {
            code -= 0x10000;
            out += static_cast<char16_t>(0xD800 + (code >> 10));
            out += static_cast<char16_t>(0xDC00 + (code & 0x3FF));
        } else {
            out += static_cast<char16_t>(code);
        }
    };
    while (i < bytes.size()) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        if (b < 0x80) {
            put(b);
            i++;
            continue;
        }
        std::size_t need = 0;
        char32_t code = 0;
        unsigned char lower = 0x80;
        unsigned char upper = 0xBF;
        if (b >= 0xC2 && b <= 0xDF) {
            need = 1;
            code = b & 0x1F;
        } else if (b >= 0xE0 && b <= 0xEF) {
            lower = b == 0xE0 ? 0xA0 : 0x80;
            upper = b == 0xED ? 0x9F : 0xBF;
            need = 2;
            code = b & 0xF;
        } else if (b >= 0xF0 && b <= 0xF4) {
            lower = b == 0xF0 ? 0x90 : 0x80;
            upper = b == 0xF4 ? 0x8F : 0xBF;
            need = 3;
            code = b & 0x7;
        } else {
            put(0xFFFD);
            i++;
            continue;
        }
        std::size_t k = 1;
        bool good = true;
        for (; k <= need; k++) {
            if (i + k >= bytes.size()) {
                good = false;
                break;
            }
            const auto c = static_cast<unsigned char>(bytes[i + k]);
            if (c < lower || c > upper) {
                good = false;
                break;
            }
            lower = 0x80;
            upper = 0xBF;
            code = code << 6 | (c & 0x3F);
        }
        if (good) {
            put(code);
            i += need + 1;
        } else {
            put(0xFFFD);
            i += k;
        }
    }
    if (!out.empty() && out.front() == 0xFEFF)
        out.erase(0, 1);
    return out;
}

std::string toUtf8(std::u16string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); i++) {
        char32_t code = text[i];
        if (code >= 0xD800 && code <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
            code = 0x10000 + ((code - 0xD800) << 10) + (text[++i] - 0xDC00);
        else if (isSurrogate(static_cast<char16_t>(code)))
            code = 0xFFFD;
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }
    return out;
}

} // namespace lcd
