#include "input/mfd.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace lcd {

namespace {

// Front share of the brakes (%)
constexpr double kLeastBias = 47.0;
constexpr double kMostBias = 75.0;
constexpr double kBiasStep = 0.5;

constexpr double kRepeatDelayMs = 320.0;
constexpr double kRepeatMs = 95.0;
constexpr double kHoldMs = 450.0;

constexpr std::array kMaps{"QUALI", "RACE", "SMOOTH", "LEAN", "WET"};

struct Dial {
    CarDial dial;
    const char* id;
    TunerDial field;
    bool rare;
    double least;
    double most;
    double step;
    /// Where its bar begins, and its pieces
    double empty;
    int pieces;
};
constexpr std::array kDials{
    Dial{CarDial::BrakeBias, "bias", TunerDial::BrakeBiasPct, false, kLeastBias, kMostBias, kBiasStep,
         kLeastBias, 14},
    Dial{CarDial::Traction, "tc", TunerDial::TractionLevel, false, 0.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::Abs, "abs", TunerDial::AbsLevel, false, 0.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::EngineMap, "map", TunerDial::EngineMap, false, 1.0, 5.0, 1.0, 0.0, 5},
    Dial{CarDial::TractionCut, "tcCut", TunerDial::TractionCutLevel, true, 1.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::TractionSlip, "tcSlip", TunerDial::TractionSlipAngleLevel, true, 0.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::DiffEntry, "diffEntry", TunerDial::DiffEntry, true, 1.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::DiffMid, "diffMid", TunerDial::DiffMid, true, 1.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::DiffExit, "diffExit", TunerDial::DiffExit, true, 1.0, 12.0, 1.0, 0.0, 12}};

const Dial* find(CarDial dial) {
    const auto found = std::ranges::find(kDials, dial, &Dial::dial);
    return found == kDials.end() ? nullptr : &*found;
}

std::optional<double> valueOf(const GarageTuner& tuner, const Dial& dial) {
    return tuner[static_cast<std::size_t>(dial.field)];
}

struct Way {
    PadAction button;
    KeyAction key;
    MfdPress press;
    /// The characters of its original key, shifted or not
    std::array<const char*, 2> typed;
};
constexpr std::array kWays{Way{PadAction::MfdUp, KeyAction::MfdUp, MfdPress::Up, {"=", "+"}},
                           Way{PadAction::MfdDown, KeyAction::MfdDown, MfdPress::Down, {"-", "_"}},
                           Way{PadAction::MfdPrev, KeyAction::MfdPrev, MfdPress::Left, {",", "<"}},
                           Way{PadAction::MfdNext, KeyAction::MfdNext, MfdPress::Right, {".", ">"}}};

} // namespace

bool isRare(CarDial dial) {
    const Dial* found = find(dial);
    return found == nullptr || found->rare;
}

const char* idOf(CarDial dial) {
    const Dial* found = find(dial);
    return found == nullptr ? "mps" : found->id;
}

std::vector<CarDial> carDials(const GarageTuner& tuner, bool presets) {
    std::vector<CarDial> out;
    for (const Dial& dial : kDials)
        if (valueOf(tuner, dial))
            out.push_back(dial.dial);
    if (presets)
        out.push_back(CarDial::Preset);
    return out;
}

std::optional<GarageTuner> dialStep(const GarageTuner& tuner, CarDial dial, int way) {
    const Dial* found = find(dial);
    if (found == nullptr || !valueOf(tuner, *found))
        return std::nullopt;
    const double now = *valueOf(tuner, *found);
    const double next = js::fixed(clamp(now + way * found->step, found->least, found->most), 1);
    if (next == now)
        return std::nullopt;
    GarageTuner out;
    out[static_cast<std::size_t>(found->field)] = next;
    return out;
}

DialFill dialFill(const GarageTuner& tuner, CarDial dial) {
    const Dial* found = find(dial);
    if (found == nullptr)
        return {};
    return {
        clamp((valueOf(tuner, *found).value_or(found->empty) - found->empty) / (found->most - found->empty),
              0.0, 1.0),
        found->pieces};
}

bool isOff(const GarageTuner& tuner, CarDial dial) {
    const Dial* found = find(dial);
    return found != nullptr && found->least == 0.0 && valueOf(tuner, *found).value_or(0.0) <= 0.0;
}

std::string dialText(const GarageTuner& tuner, CarDial dial) {
    const Dial* found = find(dial);
    if (found == nullptr)
        return {};
    const double value = valueOf(tuner, *found).value_or(0.0);
    if (dial == CarDial::BrakeBias)
        return js::toFixed(value, 1);
    if (isOff(tuner, dial))
        return "OFF";
    if (dial == CarDial::EngineMap) {
        const double at = value - 1.0;
        const bool named = at >= 0.0 && at < static_cast<double>(kMaps.size());
        return "M" + js::text(value) + " \u00b7 " + (named ? kMaps[static_cast<std::size_t>(at)] : "");
    }
    return js::text(value);
}

const DialWords& wordsOf(CarDial dial) {
    // In the dials' order
    static constexpr std::array<DialWords, 10> kWords{
        {{"Brake bias", "BB", "Rearward", "Forward"},
         {"Traction control", "TC", "More slip", "Safer"},
         {"ABS", "ABS", "Later", "Earlier"},
         {"Engine map", "MAP", "Sharper", "Smoother"},
         {"TC cut", "TC CUT", "Smoother cut", "Harder cut"},
         {"TC slip angle", "TC SLIP", "More sideways", "Less sideways"},
         {"Diff entry", "ENTRY", "Agile", "Stable"},
         {"Diff mid", "MID", "Rotates", "Locked"},
         {"Diff exit", "EXIT", "Less snap", "More drive"},
         {"Preset (MPS)", "MPS", "Previous", "Next"}}};
    return kWords[static_cast<std::size_t>(dial)];
}

std::vector<std::string> dialsSummary(const GarageTuner& tuner) {
    std::vector<std::string> out;
    const auto has = [&](CarDial dial) { return valueOf(tuner, *find(dial)).has_value(); };
    if (has(CarDial::Traction)) {
        std::string traction = "TC Off";
        if (!isOff(tuner, CarDial::Traction)) {
            traction = "TC1 " + dialText(tuner, CarDial::Traction);
            if (has(CarDial::TractionCut))
                traction += " \u00b7 TC2 " + dialText(tuner, CarDial::TractionCut);
        }
        out.push_back(std::move(traction));
    }
    if (has(CarDial::Abs))
        out.push_back(isOff(tuner, CarDial::Abs) ? "ABS Off" : "ABS " + dialText(tuner, CarDial::Abs));
    if (has(CarDial::BrakeBias))
        out.push_back("BB " + dialText(tuner, CarDial::BrakeBias));
    return out;
}

MfdMove mfdPress(MfdNav nav, MfdPress press, int rows, bool pit, std::array<int, 2> scrolls) {
    const auto within = [&scrolls](int scroll) { return std::clamp(scroll, scrolls[0], scrolls[1]); };
    nav.scroll = within(nav.scroll);
    if (nav.tab == MfdTab::Pit && !pit)
        nav.tab = MfdTab::Info;
    nav.row = std::clamp(nav.row, 0, std::max(0, rows - 1));
    if (press == MfdPress::Toggle) {
        nav.folded = !nav.folded;
        return {nav};
    }
    if (nav.folded) {
        nav.folded = false;
        return {nav};
    }
    if (press == MfdPress::NextTab) {
        nav.tab = nav.tab == MfdTab::Info ? MfdTab::Car
                  : nav.tab == MfdTab::Car && pit ? MfdTab::Pit
                                                  : MfdTab::Info;
        return {nav};
    }
    const bool upright = press == MfdPress::Up || press == MfdPress::Down;
    const int way = press == MfdPress::Down || press == MfdPress::Right ? 1 : -1;
    if (nav.tab == MfdTab::Info) {
        constexpr int kSheets = 3;
        if (!upright) {
            nav.sheet = static_cast<MfdSheet>((static_cast<int>(nav.sheet) + way + kSheets) % kSheets);
            nav.scroll = 0;
        } else if (nav.sheet == MfdSheet::Standings) {
            nav.scroll = within(nav.scroll + way);
        }
        return {nav};
    }
    if (nav.tab == MfdTab::Pit) {
        if (!upright)
            return {nav, way};
        nav.pitRow = std::clamp(nav.pitRow + way, 0, kPitRows - 1);
        return {nav};
    }
    if (upright) {
        nav.row = std::clamp(nav.row + way, 0, std::max(0, rows - 1));
        return {nav};
    }
    return {nav, rows > 0 ? way : 0};
}

std::vector<MfdPress> MfdRepeat::update(const ButtonActions::Frame& buttons, double nowMs, bool active) {
    std::vector<MfdPress> out;
    if (!active) {
        next_ = {};
        return out;
    }
    for (std::size_t i = 0; i < kWays.size(); i++) {
        const bool held = has(buttons.held, kWays[i].button);
        if (has(buttons.pressed, kWays[i].button)) {
            out.push_back(kWays[i].press);
            next_[i] = held ? std::optional(nowMs + kRepeatDelayMs) : std::nullopt;
        } else if (!held) {
            next_[i].reset();
        } else if (next_[i] && nowMs >= *next_[i]) {
            out.push_back(kWays[i].press);
            next_[i] = nowMs + kRepeatMs;
        }
    }
    return out;
}

std::optional<MfdPress> MfdButton::update(const ButtonActions::Frame& buttons, double nowMs, bool active) {
    if (!active) {
        since_.reset();
        return std::nullopt;
    }
    if (has(buttons.pressed, PadAction::MfdPage)) {
        since_ = nowMs;
        return std::nullopt;
    }
    if (!since_)
        return std::nullopt;
    if (!has(buttons.held, PadAction::MfdPage)) {
        since_.reset();
        return MfdPress::NextTab;
    }
    if (nowMs - *since_ >= kHoldMs) {
        since_.reset();
        return MfdPress::Toggle;
    }
    return std::nullopt;
}

std::optional<MfdPress> pressTyped(const KeyBindings& keys, const std::string& character,
                                   const std::string& code) {
    const auto on = [&keys](const Way& way, std::string_view key) {
        return std::ranges::find(keysOf(keys, way.key), key) != keysOf(keys, way.key).end();
    };
    for (const Way& way : kWays)
        if (code != originalDialKey(way.key) && on(way, code))
            return std::nullopt;
    for (const Way& way : kWays)
        if ((character == way.typed[0] || character == way.typed[1]) && on(way, originalDialKey(way.key)))
            return way.press;
    return std::nullopt;
}

std::string originalDialLabel(KeyAction action, const std::string& code) {
    for (const Way& way : kWays)
        if (way.key == action && code == originalDialKey(action))
            return way.typed[0];
    return {};
}

} // namespace lcd
