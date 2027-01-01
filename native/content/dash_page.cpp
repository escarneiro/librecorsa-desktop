#include "content/dash_page.hpp"

#include "content/extfx_values.hpp"
#include "core/js_text.hpp"
#include "sim/race.hpp"
#include "sim/rev_range.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// A picture's pixels for each height of a text, and the margins around it in such heights
constexpr double kPixels = 64.0;
constexpr double kMarginX = 0.12;
constexpr double kMarginY = 0.15;
/// A bold sans's digits, in shares of its size
constexpr double kSansDigitHeight = 0.716;
constexpr double kSansDigitWidth = 0.556;
/// kg a litre
constexpr double kFuel = 0.745;
constexpr double kMilesPerKm = 0.621371;
constexpr ScreenColour kWhite{255, 255, 255};

/// Math.round: halves go up
double roundedUp(double v) {
    const double down = std::floor(v);
    return v - down >= 0.5 ? down + 1.0 : down;
}

std::string whole(double v) {
    return js::toFixed(roundedUp(v), 0);
}

/// Zeros put in front, up to `width` characters
std::string padded(std::string text, std::size_t width) {
    return text.size() < width ? std::string(width - text.size(), '0') + text : text;
}

/// 1:23.4
std::string shortLap(const std::optional<double>& ms) {
    if (!ms || !std::isfinite(*ms) || *ms <= 0.0)
        return "-:--.-";
    const double seconds = *ms / 1000.0;
    const double minutes = std::floor(seconds / 60.0);
    return whole(minutes) + ":" + padded(js::toFixed(seconds - minutes * 60.0, 1), 4);
}

/// 1:23.456
std::string longLap(double ms) {
    if (!std::isfinite(ms) || ms <= 0.0)
        return "--:--.---";
    const auto all = static_cast<long long>(std::floor(ms));
    return std::to_string(all / 60000) + ":" + padded(std::to_string(all / 1000 % 60), 2) + "." +
           padded(std::to_string(all % 1000), 3);
}

std::string gearOf(int gear) {
    return gear < 0 ? "R" : gear == 0 ? "N" : std::to_string(gear);
}

Stroke box(double x, double y, double width, double height, const ScreenColour& colour) {
    Stroke out;
    out.box = {x, y, width, height};
    out.colour = colour;
    return out;
}

Stroke words(std::string text, double x, double y, int size, Stroke::Align align, const ScreenColour& colour) {
    Stroke out;
    out.box = {x, y, 0.0, 0.0};
    out.words = std::move(text);
    out.size = size;
    out.align = align;
    out.colour = colour;
    return out;
}

/// The seven segments of a character: top, top right, bottom right, bottom, bottom left, top left, middle
const char* segmentsOf(char c) {
    static const std::map<char, const char*> kSegments{
        {'0', "abcdef"}, {'1', "bc"},     {'2', "abdeg"},   {'3', "abcdg"},  {'4', "bcfg"},   {'5', "acdfg"}, {'6', "acdefg"},
        {'7', "abc"},    {'8', "abcdefg"}, {'9', "abcdfg"}, {'-', "g"},      {'N', "abcef"},  {'R', "eg"},    {'E', "adefg"},
        {'F', "aefg"},   {'P', "abefg"},  {'L', "def"},     {'H', "bcefg"},  {'A', "abcefg"}};
    const auto found = kSegments.find(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
    return found == kSegments.end() ? nullptr : found->second;
}

void putSegments(Page& page, const char* segments, double x, double top, double w, double h) {
    const double thick = std::max(2.0, h * 0.13);
    const double gap = thick * 0.25;
    const double middle = top + h / 2.0;
    const double upright = h / 2.0 - thick - 2.0 * gap;
    for (const char* s = segments; *s != '\0'; s++) {
        switch (*s) {
        case 'a':
            page.push_back(box(x + thick, top, w - 2.0 * thick, thick, kWhite));
            break;
        case 'b':
            page.push_back(box(x + w - thick, top + thick + gap, thick, upright, kWhite));
            break;
        case 'c':
            page.push_back(box(x + w - thick, middle + gap, thick, upright, kWhite));
            break;
        case 'd':
            page.push_back(box(x + thick, top + h - thick, w - 2.0 * thick, thick, kWhite));
            break;
        case 'e':
            page.push_back(box(x, middle + gap, thick, upright, kWhite));
            break;
        case 'f':
            page.push_back(box(x, top + thick + gap, thick, upright, kWhite));
            break;
        default:
            page.push_back(box(x + thick, middle - thick / 2.0, w - 2.0 * thick, thick, kWhite));
        }
    }
}

/// JavaScript's `length`: of UTF-16
std::size_t lengthOf(const std::string& text) {
    std::size_t out = 0;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        out += (byte & 0xC0U) == 0x80U ? 0 : byte >= 0xF0U ? 2 : 1;
    }
    return out;
}

/// The widest text a type shows, in characters
std::size_t mostCharacters(const DashText& item) {
    const std::size_t fixed = lengthOf(item.prefix) + lengthOf(item.postfix);
    static const std::map<std::string, std::size_t> kWidest{{"GEAR", 1},     {"SPEED", 3},    {"RPM", 5},         {"LAPTIME", 8},
                                                            {"BEST_LAP", 8}, {"LAST_LAP", 8}, {"CURRENT_LAP", 3}, {"TC_LEVEL", 2},
                                                            {"PERF", 6},     {"WATER_TEMP", 3}};
    std::size_t body = 6;
    if (item.type == "PLACE_HOLDER")
        body = item.text ? lengthOf(*item.text) : 1;
    else if (item.type == "FUEL")
        body = 3 + (item.decimals != 0 ? static_cast<std::size_t>(item.decimals) + 1 : 0);
    else if (const auto known = kWidest.find(item.type); known != kWidest.end())
        body = known->second;
    return std::max<std::size_t>(1, fixed + body);
}

/// Between blue for cold, green and red for hot (the web's `tyreTempColour`)
ScreenColour tyreColour(double temp, const std::optional<std::array<double, 2>>& window) {
    constexpr std::array<double, 3> kCold{47.0, 140.0, 255.0};
    constexpr std::array<double, 3> kGood{46.0, 224.0, 107.0};
    constexpr std::array<double, 3> kHot{255.0, 49.0, 49.0};
    const bool known = window && std::isfinite((*window)[0]) && std::isfinite((*window)[1]) && (*window)[1] > (*window)[0];
    const double cold = known ? (*window)[0] - 15.0 : 75.0;
    const double good = known ? ((*window)[0] + (*window)[1]) * 0.5 : 95.0;
    const double hot = known ? (*window)[1] + 15.0 : 115.0;
    const auto mixed = [](const std::array<double, 3>& a, const std::array<double, 3>& b, double k) {
        ScreenColour out{};
        for (std::size_t i = 0; i < 3; i++)
            out[i] = static_cast<std::uint8_t>(roundedUp(a[i] + (b[i] - a[i]) * k));
        return out;
    };
    if (temp <= cold)
        return mixed(kCold, kCold, 0.0);
    if (temp >= hot)
        return mixed(kHot, kHot, 0.0);
    return temp <= good ? mixed(kCold, kGood, (temp - cold) / std::max(1e-3, good - cold))
                        : mixed(kGood, kHot, (temp - good) / std::max(1e-3, hot - good));
}

/// A colour of `extFx`, which may be brighter than white
std::optional<ScreenColour> colourIn(const Json& entry, const char* key) {
    const std::optional<std::array<double, 3>> said = threeIn(entry, key);
    if (!said)
        return std::nullopt;
    const double most = std::max({1.0, (*said)[0], (*said)[1], (*said)[2]});
    ScreenColour out{};
    for (std::size_t i = 0; i < 3; i++)
        out[i] = static_cast<std::uint8_t>(roundedUp(std::clamp((*said)[i] / most, 0.0, 1.0) * 255.0));
    return out;
}

} // namespace

std::optional<DashText> DashText::in(const Json& entry) {
    DashText out;
    const auto numbers = [&](const char* key, auto& to) {
        if (!entry.is_object() || !entry.contains(key) || !entry[key].is_array() || entry[key].size() != to.size())
            return false;
        for (std::size_t i = 0; i < to.size(); i++) {
            if (!entry[key][i].is_number())
                return false;
            to[i] = entry[key][i].template get<double>();
            if (!std::isfinite(to[i]))
                return false;
        }
        return true;
    };
    out.type = textIn(entry, "type");
    out.size = numberIn(entry, "size").value_or(0.0);
    if (!numbers("frame", out.frame) || !numbers("position", out.position) || !numbers("color", out.colour) || !(out.size > 0.0))
        return std::nullopt;
    // The web's else: anything but BODY is on the wheel
    out.onWheel = textIn(entry, "attach") != "BODY";
    out.intensity = numberIn(entry, "intensity").value_or(1.0);
    out.font = textIn(entry, "font");
    const std::string align = textIn(entry, "align");
    out.align = align == "LEFT" ? Stroke::Align::Left : align == "RIGHT" ? Stroke::Align::Right : Stroke::Align::Centre;
    if (entry.contains("text") && entry["text"].is_string())
        out.text = entry["text"].get<std::string>();
    out.prefix = textIn(entry, "prefix");
    out.postfix = textIn(entry, "postfix");
    const std::optional<double> decimals = numberIn(entry, "decimals");
    out.decimalsSaid = decimals.has_value();
    out.decimals = static_cast<int>(std::clamp(decimals.value_or(0.0), 0.0, 10.0));
    out.depth = numberIn(entry, "depth").value_or(0.0);
    // No screen in a car is larger, and a picture has to be made of it
    if (out.size > 2.0 || mostCharacters(out) > 60)
        return std::nullopt;
    return out;
}

DashText::Font DashText::metrics() const {
    const std::string name = lowerCase(font);
    if (name.starts_with("digital"))
        return {true, 0.54, 0.39, 0.55, 1.0, 0.0};
    const double narrow = name.starts_with("f2004") || name.starts_with("audi_vln") ? 0.78 : 1.0;
    return {false, 0.68, 0.22, kSansDigitWidth * narrow * 1.05, narrow, 0.12};
}

std::array<int, 2> DashText::pixels() const {
    return {static_cast<int>(
                std::ceil((static_cast<double>(mostCharacters(*this)) * metrics().advance + 2.0 * kMarginX) * kPixels)),
            static_cast<int>(std::ceil((1.0 + 2.0 * kMarginY) * kPixels))};
}

std::array<double, 2> DashText::metres() const {
    const std::array<int, 2> picture = pixels();
    return {picture[0] / kPixels * size, picture[1] / kPixels * size};
}

double DashText::middle() const {
    const double width = metres()[0];
    if (align == Stroke::Align::Left)
        return position[0] - width / 2.0 + kMarginX * size;
    if (align == Stroke::Align::Right)
        return position[0] + width / 2.0 - kMarginX * size + metrics().inset * size;
    return position[0];
}

std::string DashText::saying(const DashReadings& now) const {
    std::string body;
    if (type == "GEAR")
        body = gearOf(now.car.gear);
    else if (type == "SPEED")
        body = whole(std::max(0.0, now.car.speedKmh));
    else if (type == "RPM")
        body = whole(std::max(0.0, now.car.rpm));
    else if (type == "FUEL")
        body = js::toFixed(std::max(0.0, now.car.fuel) / kFuel, decimals);
    else if (type == "LAPTIME")
        body = shortLap(now.lapMs);
    else if (type == "BEST_LAP")
        body = shortLap(now.bestMs);
    else if (type == "LAST_LAP")
        body = shortLap(now.lastMs);
    else if (type == "CURRENT_LAP")
        body = std::to_string(std::max(1, now.lap));
    else if (type == "TC_LEVEL" && now.tractionControl)
        body = std::to_string(*now.tractionControl);
    else if (type == "PERF" && now.deltaMs && std::isfinite(*now.deltaMs))
        body = (*now.deltaMs < 0.0 ? "-" : "+") + js::toFixed(std::abs(*now.deltaMs) / 1000.0, decimalsSaid ? decimals : 2);
    else if (type == "PLACE_HOLDER")
        body = text.value_or("");
    else
        return {};
    return prefix + body + postfix;
}

Page DashText::page(const std::string& saying) const {
    Page out;
    if (saying.empty())
        return out;
    const double width = pixels()[0];
    const Font set = metrics();
    const double top = kMarginY * kPixels;
    if (set.segments) {
        const double each = set.advance * kPixels;
        const double all = static_cast<double>(lengthOf(saying)) * set.advance * kPixels;
        const double left = align == Stroke::Align::Left    ? kMarginX * kPixels
                            : align == Stroke::Align::Right ? width - kMarginX * kPixels - all
                                                            : (width - all) / 2.0;
        const double height = set.digitHeight * kPixels;
        const double digitTop = top + kPixels * (1.0 - set.lift) - height;
        std::size_t place = 0;
        for (std::size_t i = 0; i < saying.size(); place++) {
            const char c = saying[i];
            // A character of several bytes
            std::size_t bytes = 1;
            while (i + bytes < saying.size() && (static_cast<unsigned char>(saying[i + bytes]) & 0xC0U) == 0x80U)
                bytes++;
            const std::string whole = saying.substr(i, bytes);
            i += bytes;
            const double x = left + static_cast<double>(place) * each;
            if (c == '.' || c == ':') {
                const double dot = height * 0.14;
                if (c == ':')
                    out.push_back(box(x + each * 0.4, digitTop + height * 0.3, dot, dot, kWhite));
                out.push_back(box(x + each * 0.4, digitTop + height - dot, dot, dot, kWhite));
                continue;
            }
            if (c == ' ')
                continue;
            if (const char* segments = segmentsOf(c); segments != nullptr)
                putSegments(out, segments, x + each * 0.08, digitTop, each * 0.84, height);
            else
                out.push_back(words(whole, x, digitTop + height, static_cast<int>(roundedUp(height / kSansDigitHeight)),
                                    Stroke::Align::Left, kWhite));
        }
        return out;
    }
    const double x = align == Stroke::Align::Left    ? kMarginX * kPixels
                     : align == Stroke::Align::Right ? width - kMarginX * kPixels
                                                     : width / 2.0;
    Stroke line = words(saying, x, top + kPixels * (1.0 - set.lift),
                        static_cast<int>(roundedUp(set.digitHeight / kSansDigitHeight * kPixels)), align, kWhite);
    line.narrow = set.narrow;
    line.widest = width - 2.0 * kMarginX * kPixels;
    out.push_back(std::move(line));
    return out;
}

DashReadings dashReadingsOf(const DriveState& car, std::optional<double> deltaS) {
    DashReadings out;
    out.car = readingsOf(car);
    out.lap = car.times.lap;
    out.lapMs = car.times.now;
    out.bestMs = car.times.best;
    out.lastMs = car.times.last;
    if (deltaS)
        out.deltaMs = *deltaS * 1000.0;
    out.tractionControl = car.aids.traction;
    for (std::size_t i = 0; i < kWheels; i++) {
        out.tyres[i] = car.tyres[i].temp;
        out.tyreWear[i] = car.tyres[i].wearPct;
    }
    if (car.motor) {
        out.charge = car.motor->charge;
        out.motorPower = car.motor->power;
    }
    out.tyreWindow = car.tyreWindow;
    out.abs = car.aids.abs;
    out.engineMap = car.engineMap;
    out.brakeBias = car.brakeBias;
    out.dials = car.dials;
    if (car.energyMode)
        out.energyMode = std::string(kEnergyModeNames[static_cast<std::size_t>(*car.energyMode)]);
    if (car.flaps)
        out.flaps = FlapSign{.state = car.flaps->open        ? FlapSign::State::Open
                                      : car.flaps->available ? FlapSign::State::Armed
                                      : car.flaps->queued    ? FlapSign::State::Queued
                                                             : FlapSign::State::Idle,
                             .onStraights = car.flaps->onStraights};
    out.tractionWorks = car.traction < 0.98;
    out.absWorks = car.brakes < 0.98;
    if (car.race) {
        out.raceLap = car.race->lap;
        if (car.race->position > 0)
            out.position = car.race->position;
        out.yellow = car.race->yellow != Yellow::None;
    }
    out.damage = car.damage;
    out.call = car.limits.call;
    return out;
}

const WheelNotice* WheelNotices::look(const DashReadings& now, double milliseconds) {
    constexpr double kShown = 1400.0;
    constexpr ScreenColour kChalk{0xF4, 0xF6, 0xF8};
    constexpr ScreenColour kInfo{0x38, 0xA3, 0xFF};
    constexpr ScreenColour kWarn{0xF0, 0xCC, 0x1A};
    constexpr ScreenColour kOk{0x2E, 0xE0, 0x6B};
    const GarageTuner& dials = now.dials;
    const auto at = [](TunerDial dial) { return static_cast<std::size_t>(dial); };
    // What is set as a drive begins is no change
    if (now.lap < lap_ || (now.lap == lap_ && now.lapMs < lapMs_)) {
        dials_.reset();
        shown_.reset();
    }
    lap_ = now.lap;
    lapMs_ = now.lapMs;
    const auto show = [&](std::string title, std::string value, std::string detail,
                          const ScreenColour& accent) {
        shown_ =
            WheelNotice{std::move(title), std::move(value), std::move(detail), accent, milliseconds + kShown};
    };
    if (dials_) {
        // The first that changed, in the web's order
        struct Row {
            TunerDial dial;
            const char* title;
            const char* detail;
            ScreenColour accent;
            /// How its value is written
            enum class As { Percent, Number, Level, Power } as;
        };
        static constexpr std::array kBefore{
            Row{TunerDial::BrakeBiasPct, "BRAKE BIAS", "FRONT", kWarn, Row::As::Percent},
            Row{TunerDial::BrakeMigrationPct, "BMIG", "MIGRATION", kWarn, Row::As::Percent},
            Row{TunerDial::DiffEntry, "DIFF ENTRY", "COAST LOCK", kChalk, Row::As::Number},
            Row{TunerDial::DiffMid, "DIFF MID", "APEX LOCK", kChalk, Row::As::Number},
            Row{TunerDial::DiffExit, "DIFF EXIT", "POWER / HISPD", kChalk, Row::As::Number}};
        static constexpr std::array kAfter{
            Row{TunerDial::EngineMap, "ENGINE MAP", "", kOk, Row::As::Number},
            Row{TunerDial::TractionLevel, "TC1", "SLIP", kChalk, Row::As::Level},
            Row{TunerDial::TractionCutLevel, "TC2", "CUT", kChalk, Row::As::Number},
            Row{TunerDial::TractionSlipAngleLevel, "TC SLIP", "", kChalk, Row::As::Level},
            Row{TunerDial::AbsLevel, "ABS", "", kChalk, Row::As::Level},
            Row{TunerDial::MotorDeployKw, "DEPLOY", "", kInfo, Row::As::Power},
            Row{TunerDial::RegenKw, "REGEN", "", kOk, Row::As::Power}};
        const auto changed = [&](const Row& row) {
            const std::optional<double>& was = (*dials_)[at(row.dial)];
            const std::optional<double>& is = dials[at(row.dial)];
            if (!was || !is || (row.as == Row::As::Percent ? std::abs(*is - *was) < 0.05 : *is == *was))
                return false;
            std::string value = row.as == Row::As::Percent               ? js::toFixed(*is, 1) + "%"
                                : row.as == Row::As::Power               ? whole(*is) + " kW"
                                : row.as == Row::As::Level && *is == 0.0 ? std::string("OFF")
                                                                         : js::text(*is);
            std::string detail = row.detail;
            constexpr std::array kMaps{"QUALI", "RACE", "SMOOTH", "LEAN", "WET"};
            if (row.dial == TunerDial::EngineMap && *is >= 1.0 && *is <= 5.0)
                detail = kMaps[static_cast<std::size_t>(*is) - 1];
            show(row.title, std::move(value), std::move(detail), row.accent);
            return true;
        };
        if (!std::ranges::any_of(kBefore, changed)) {
            if (now.energyMode && mode_ && *now.energyMode != *mode_) {
                static const std::map<std::string, std::string> kModes{{"PSH", "ATTACK"},
                                                                       {"RAC", "RACE"},
                                                                       {"BAL", "BALANCED"},
                                                                       {"LIC", "LOW"},
                                                                       {"CHR", "CHARGE"}};
                const auto found = kModes.find(*now.energyMode);
                show("ERS MODE", *now.energyMode, found == kModes.end() ? std::string() : found->second,
                     kInfo);
            } else {
                static_cast<void>(std::ranges::any_of(kAfter, changed));
            }
        }
    }
    dials_ = dials;
    mode_ = now.energyMode;
    if (shown_ && milliseconds >= shown_->until)
        shown_.reset();
    return shown_ ? &*shown_ : nullptr;
}

Page wheelPage(const DashReadings& now, const std::array<double, 2>& revLights, double milliseconds,
               const WheelNotice* notice) {
    constexpr ScreenColour kText{0xF4, 0xF6, 0xF8};
    constexpr ScreenColour kDim{0x7D, 0x87, 0x94};
    constexpr ScreenColour kLabel{0x0B, 0x0D, 0x10};
    constexpr ScreenColour kOff{0x16, 0x19, 0x1E};
    constexpr ScreenColour kBlue{0x2F, 0x7B, 0xFF};
    constexpr int kLights = 15;
    constexpr double kGap = 4.0;
    using Align = Stroke::Align;
    Page out;
    out.push_back(box(0.0, 0.0, kWheelScreen[0], kWheelScreen[1], {}));

    const double each = (kWheelPageWidth - (kLights - 1) * kGap) / kLights;
    const RevLeds lights = revLeds(now.car.rpm, revLights, kLights);
    const bool flash = std::fmod(std::floor(milliseconds / 100.0), 2.0) == 0.0;
    for (int i = 0; i < kLights; i++) {
        ScreenColour colour = kOff;
        if (lights.atShift) {
            if (flash)
                colour = kBlue;
        } else if (i < lights.lit) {
            switch (revLedBand(i, kLights)) {
            case RevLedBand::Green:
                colour = {0x22, 0xFF, 0x55};
                break;
            case RevLedBand::Yellow:
                colour = {0xFF, 0xD2, 0x1F};
                break;
            case RevLedBand::Red:
                colour = {0xFF, 0x2B, 0x2B};
                break;
            case RevLedBand::Shift:
                colour = kBlue;
            }
        }
        out.push_back(box(kWheelPageLeft + i * (each + kGap), 6.0, each, 24.0, colour));
    }

    constexpr ScreenColour kOnColour{0x09, 0x0C, 0x10};
    constexpr double kMiddle = kWheelPageLeft + kWheelPageWidth / 2.0;
    const auto centred = [](const std::string& said, double x, double y, int size,
                            const ScreenColour& colour) {
        Stroke line = words(said, x, y, size, Align::Centre, colour);
        line.byMiddle = true;
        return line;
    };
    // Over everything but the lights
    if (notice != nullptr) {
        constexpr double kTop = 42.0;
        out.push_back(
            box(kWheelPageLeft, kTop, kWheelPageWidth, kWheelScreen[1] - kTop - 8.0, {0x10, 0x14, 0x1B}));
        out.push_back(box(kWheelPageLeft, kTop, kWheelPageWidth, 44.0, notice->accent));
        out.push_back(centred(notice->title, kMiddle, kTop + 23.0, 28, kOnColour));
        out.push_back(centred(notice->value, kMiddle, kTop + (notice->detail.empty() ? 132.0 : 116.0),
                              notice->value.size() > 6 ? 62 : 92, kText));
        if (!notice->detail.empty())
            out.push_back(centred(notice->detail, kMiddle, kTop + 178.0, 22, notice->accent));
        return out;
    }

    constexpr std::array<const char*, 4> kNames{"FL", "FR", "RL", "RR"};
    for (std::size_t i = 0; i < 4; i++) {
        const double x = kWheelPageLeft + static_cast<double>(i % 2) * 74.0;
        const double y = 44.0 + static_cast<double>(i / 2) * 104.0;
        const double temp = std::isfinite(now.tyres[i]) ? now.tyres[i] : 0.0;
        out.push_back(box(x, y, 68.0, 98.0, tyreColour(temp, now.tyreWindow)));
        out.push_back(words(kNames[i], x + 5.0, y + 16.0, 13, Align::Left, kLabel));
        out.push_back(words(whole(temp), x + 34.0, y + 66.0, 30, Align::Centre, kLabel));
    }
    out.push_back(words(gearOf(now.car.gear), 256.0, now.flaps ? 176.0 : 196.0, now.flaps ? 164 : 190,
                        Align::Centre, kText));
    if (now.flaps) {
        const FlapSign::State state = now.flaps->state;
        const ScreenColour behind = state == FlapSign::State::Open     ? ScreenColour{0x24, 0xE0, 0x5A}
                                    : state == FlapSign::State::Armed  ? ScreenColour{0xF0, 0xCC, 0x1A}
                                    : state == FlapSign::State::Queued ? ScreenColour{0x28, 0x92, 0xFF}
                                                                       : kOff;
        out.push_back(box(195.0, 204.0, 122.0, 38.0, behind));
        out.push_back(centred(!now.flaps->onStraights          ? "DRS"
                              : state == FlapSign::State::Open ? "X-MODE"
                                                               : "S-MODE",
                              256.0, 224.0, 24,
                              state == FlapSign::State::Idle ? ScreenColour{0x6C, 0x76, 0x84} : kOnColour));
    }
    out.push_back(words(whole(std::isfinite(now.car.speedKmh) ? now.car.speedKmh : 0.0), 406.0, 104.0, 78, Align::Centre, kText));
    Stroke unit = words("km/h", 406.0, 128.0, 18, Align::Centre, kDim);
    unit.light = true;
    out.push_back(std::move(unit));
    out.push_back(words(longLap(now.lapMs), 406.0, 172.0, 26, Align::Centre, kText));
    if (now.deltaMs && std::isfinite(*now.deltaMs)) {
        const bool slower = *now.deltaMs > 0.0;
        out.push_back(words((slower ? "+" : "-") + js::toFixed(std::abs(*now.deltaMs) / 1000.0, 3), 406.0, 222.0, 30, Align::Centre,
                            slower ? ScreenColour{0xFF, 0x3B, 0x3B} : ScreenColour{0x36, 0xFF, 0x7A}));
    } else {
        out.push_back(words("-.---", 406.0, 222.0, 30, Align::Centre, kDim));
    }
    return out;
}

std::optional<Odometer> Odometer::in(const Json& entry) {
    Odometer out;
    if (!entry.is_object() || !entry.contains("window") || !entry["window"].is_array() || entry["window"].size() != 4)
        return std::nullopt;
    for (std::size_t i = 0; i < 4; i++) {
        if (!entry["window"][i].is_number())
            return std::nullopt;
        out.window[i] = entry["window"][i].get<double>();
        if (!(out.window[i] >= 0.0 && out.window[i] <= 1.0))
            return std::nullopt;
    }
    if (!(out.window[2] > 0.0) || !(out.window[3] > 0.0))
        return std::nullopt;
    out.trip = textIn(entry, "kind") == "trip";
    out.miles = textIn(entry, "units") == "mi";
    out.digits = static_cast<int>(std::clamp(numberIn(entry, "digits").value_or(out.trip ? 4.0 : 6.0), 2.0, 8.0));
    out.colour = colourIn(entry, "color").value_or(out.colour);
    out.background = colourIn(entry, "background").value_or(out.background);
    out.lastColour = colourIn(entry, "lastColor");
    out.lastBackground = colourIn(entry, "lastBackground");
    return out;
}

std::string Odometer::saying(double kilometres) const {
    const double shown = std::max(0.0, kilometres) * (miles ? kMilesPerKm : 1.0) * (trip ? 10.0 : 1.0);
    // Round again after 99999
    const double turned = std::fmod(std::floor(std::isfinite(shown) ? shown : 0.0), std::pow(10.0, digits));
    return padded(js::toFixed(turned, 0), static_cast<std::size_t>(digits));
}

Page Odometer::page(const std::string& saying, int width, int height) const {
    const double left = window[0] * width;
    const double top = window[1] * height;
    const double each = window[2] * width / digits;
    const double high = window[3] * height;
    // Bold digits a little lower than their window
    const int size = std::max(1, static_cast<int>(roundedUp(std::min(high * 0.8 / kSansDigitHeight, each * 0.92 / kSansDigitWidth))));
    Page out{box(left, top, window[2] * width, high, background)};
    for (std::size_t i = 0; i < saying.size(); i++) {
        const double x = left + static_cast<double>(i) * each;
        const bool last = i + 1 == saying.size();
        if (last && lastBackground)
            out.push_back(box(x, top, each, high, *lastBackground));
        out.push_back(words(saying.substr(i, 1), x + each / 2.0, top + (high + size * kSansDigitHeight) / 2.0, size,
                            Stroke::Align::Centre, last && lastColour ? *lastColour : colour));
    }
    return out;
}

} // namespace lcd
