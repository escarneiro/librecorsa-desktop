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

/// From charging to attacking
constexpr std::array kEnergyWords{"CHARGE", "LOW SPEED", "BALANCED", "RACE", "ATTACK"};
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
    Dial{CarDial::Energy, "ers", TunerDial::EnergyMode, false, 0.0, 4.0, 1.0, -1.0, 5},
    Dial{CarDial::MotorDrive, "deploy", TunerDial::MotorDeployKw, false, -1.0, 0.0, 0.0, 0.0, 0},
    Dial{CarDial::EngineMap, "map", TunerDial::EngineMap, false, 1.0, 5.0, 1.0, 0.0, 5},
    Dial{CarDial::TractionCut, "tcCut", TunerDial::TractionCutLevel, true, 1.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::TractionSlip, "tcSlip", TunerDial::TractionSlipAngleLevel, true, 0.0, 12.0, 1.0, 0.0, 12},
    Dial{CarDial::MotorCharge, "regen", TunerDial::RegenKw, true, -1.0, 0.0, 0.0, 0.0, 0},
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

/// The steps of a motor's dial; none for the others, which have a range
const std::vector<double>* stepsOf(CarDial dial, const MotorSteps& motor) {
    return dial == CarDial::MotorDrive    ? &motor.drive
           : dial == CarDial::MotorCharge ? &motor.charge
                                          : nullptr;
}

std::size_t nearestIn(const std::vector<double>& steps, double value) {
    std::size_t at = 0;
    for (std::size_t i = 1; i < steps.size(); i++)
        if (std::abs(steps[i] - value) < std::abs(steps[at] - value))
            at = i;
    return at;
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

MotorSteps motorStepsOf(const CarData& car) {
    return car.hybrid && !car.hybrid->formula
               ? MotorSteps{car.hybrid->driveDial.steps, car.hybrid->chargeDial.steps}
               : MotorSteps{};
}

std::vector<CarDial> carDials(const GarageTuner& tuner, bool presets, const MotorSteps& motor) {
    std::vector<CarDial> out;
    for (const Dial& dial : kDials) {
        const std::vector<double>* steps = stepsOf(dial.dial, motor);
        if (valueOf(tuner, dial) && (steps == nullptr || steps->size() > 1))
            out.push_back(dial.dial);
    }
    if (presets)
        out.push_back(CarDial::Preset);
    return out;
}

std::optional<GarageTuner> dialStep(const GarageTuner& tuner, CarDial dial, int way,
                                    const MotorSteps& motor) {
    const Dial* found = find(dial);
    if (found == nullptr || !valueOf(tuner, *found))
        return std::nullopt;
    const double now = *valueOf(tuner, *found);
    const std::vector<double>* steps = stepsOf(dial, motor);
    if (steps != nullptr && steps->empty())
        return std::nullopt;
    const std::size_t at = steps == nullptr ? 0 : nearestIn(*steps, now);
    const double next = steps == nullptr
                            ? js::fixed(clamp(now + way * found->step, found->least, found->most), 1)
                        : way < 0 ? (*steps)[at == 0 ? 0 : at - 1]
                                  : (*steps)[std::min(at + 1, steps->size() - 1)];
    if (next == (steps == nullptr ? now : (*steps)[at]))
        return std::nullopt;
    GarageTuner out;
    out[static_cast<std::size_t>(found->field)] = next;
    return out;
}

DialFill dialFill(const GarageTuner& tuner, CarDial dial, const MotorSteps& motor) {
    const Dial* found = find(dial);
    if (found == nullptr)
        return {};
    if (const std::vector<double>* steps = stepsOf(dial, motor)) {
        const std::optional<double> value = valueOf(tuner, *found);
        if (steps->size() < 2 || !value)
            return {0.0, 1};
        return {static_cast<double>(nearestIn(*steps, *value) + 1) / static_cast<double>(steps->size()),
                static_cast<int>(steps->size())};
    }
    return {
        clamp((valueOf(tuner, *found).value_or(found->empty) - found->empty) / (found->most - found->empty),
              0.0, 1.0),
        found->pieces};
}

bool isOff(const GarageTuner& tuner, CarDial dial) {
    const Dial* found = find(dial);
    return found != nullptr && dial != CarDial::Energy && found->least == 0.0 &&
           valueOf(tuner, *found).value_or(0.0) <= 0.0;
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
    if (dial == CarDial::Energy)
        return kEnergyWords[static_cast<std::size_t>(clamp(value, 0.0, kEnergyWords.size() - 1.0))];
    if (dial == CarDial::EngineMap) {
        const double at = value - 1.0;
        const bool named = at >= 0.0 && at < static_cast<double>(kMaps.size());
        return "M" + js::text(value) + " \u00b7 " + (named ? kMaps[static_cast<std::size_t>(at)] : "");
    }
    if (dial == CarDial::MotorDrive || dial == CarDial::MotorCharge)
        return js::text(js::round(value)) + " kW";
    return js::text(value);
}

const DialWords& wordsOf(CarDial dial) {
    // In the dials' order
    static constexpr std::array<DialWords, 13> kWords{
        {{"Brake bias", "BB", "Rearward", "Forward"},
         {"Traction control", "TC", "More slip", "Safer"},
         {"ABS", "ABS", "Later", "Earlier"},
         {"ERS deploy", "ERS", "Harvest", "Attack"},
         {"Motor deploy", "DEPLOY", "Save", "Push"},
         {"Engine map", "MAP", "Sharper", "Smoother"},
         {"TC cut", "TC CUT", "Smoother cut", "Harder cut"},
         {"TC slip angle", "TC SLIP", "More sideways", "Less sideways"},
         {"Brake regen", "REGEN", "Less", "More"},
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

MfdMove mfdPress(MfdNav nav, MfdPress press, int rows, bool pit, std::array<int, 2> scrolls,
                 std::span<const MfdSheet> sheets) {
    const auto within = [&scrolls](int scroll) { return std::clamp(scroll, scrolls[0], scrolls[1]); };
    nav.scroll = within(nav.scroll);
    if (nav.tab == MfdTab::Pit && !pit)
        nav.tab = MfdTab::Info;
    nav.row = std::clamp(nav.row, 0, std::max(0, rows - 1));
    const auto sheet = std::ranges::find(sheets, nav.sheet);
    if (sheet == sheets.end() && !sheets.empty())
        nav.sheet = sheets.front();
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
        if (!upright) {
            const std::size_t many = std::max<std::size_t>(1, sheets.size());
            const std::size_t at =
                sheet == sheets.end() ? 0 : static_cast<std::size_t>(sheet - sheets.begin());
            if (!sheets.empty())
                nav.sheet = sheets[(at + (way > 0 ? 1 : many - 1)) % many];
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
