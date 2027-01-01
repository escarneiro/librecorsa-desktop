#include "sim/setup_sheet.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include "sim/car_setup.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <regex>
#include <string>
#include <utility>

namespace lcd {

namespace {

using Kind = SetupRow::Kind;

double tyreValue(const TyreSetup& tyres, std::size_t field) {
    return field < 4 ? tyres.pressures[field] : field == 4 ? tyres.frontCamber : tyres.rearCamber;
}

double& tyreValue(TyreSetup& tyres, std::size_t field) {
    return field < 4 ? tyres.pressures[field] : field == 4 ? tyres.frontCamber : tyres.rearCamber;
}

/// The setup sheet's own clamp: into the range, without the steps
double into(double value, const SetupLimit& limit) {
    return js::max(limit.min, js::min(limit.max, value));
}

ChassisField chassisField(const SetupRow& row) {
    return static_cast<ChassisField>(row.field);
}

} // namespace

std::vector<SetupGroup> sheetFor(const std::vector<SetupGroup>& sheet, const TyreSetup& own) {
    std::vector<SetupGroup> out = sheet;
    for (SetupGroup& group : out)
        for (SetupRow& row : group.rows)
            if (row.kind == Kind::Tyre)
                row.base = tyreValue(own, row.field);
    return out;
}

std::vector<SetupGroup> sheetOnPreset(std::vector<SetupGroup> sheet, const GarageData& garage,
                                      std::string_view preset) {
    if (preset != kOwnAidsPreset)
        return sheet;
    for (SetupGroup& group : sheet)
        std::erase_if(group.rows, [&](const SetupRow& row) {
            if (row.kind != Kind::Tuner)
                return false;
            switch (static_cast<TunerDial>(row.field)) {
            case TunerDial::TractionLevel:
            case TunerDial::TractionCutLevel:
            case TunerDial::TractionSlipAngleLevel:
                return !garage.racedTraction;
            case TunerDial::AbsLevel:
                return !garage.racedAbs;
            default:
                return false;
            }
        });
    std::erase_if(sheet,
                  [](const SetupGroup& group) { return group.id == "electronics" && group.rows.empty(); });
    return sheet;
}

GarageTuner aidsOnPreset(GarageTuner levels, const GarageData& garage, std::string_view preset) {
    const auto allow = [&](TunerDial dial, bool raced) {
        std::optional<double>& level = levels[static_cast<std::size_t>(dial)];
        if (!level)
            return;
        if (preset == kOwnAidsPreset && !raced)
            level = 0.0;
        else if (std::isfinite(*level))
            level = js::max(0.0, js::min(12.0, js::round(*level)));
    };
    allow(TunerDial::TractionLevel, garage.racedTraction);
    allow(TunerDial::AbsLevel, garage.racedAbs);
    return levels;
}

TyreSetupLimits sheetTyreRanges(const std::vector<SetupGroup>& sheet) {
    TyreSetupLimits out;
    for (const SetupGroup& group : sheet)
        for (const SetupRow& row : group.rows)
            if (row.kind == Kind::Tyre)
                (row.field < 4 ? out.pressure : row.field == 4 ? out.frontCamber : out.rearCamber) = {row.min, row.max};
    return out;
}

double rowValue(const SetupRow& row, const SetupState& state) {
    switch (row.kind) {
    case Kind::Chassis:
        return js::fixed(row.base + state.chassis[chassisField(row)] * row.perUnit, 4);
    case Kind::AntiRollBar: {
        const double offset = state.chassis[chassisField(row)];
        return offset <= kBarDetached + 1e-6 ? 0.0 : js::max(1.0, 11.0 + offset / 5.0);
    }
    case Kind::Blankets: {
        const double set = state.chassis[chassisField(row)];
        return set == 0.0 ? row.base : set > 0.0 ? 1.0 : 0.0;
    }
    case Kind::Tyre:
        return tyreValue(state.tyres, row.field);
    case Kind::Tuner:
        return state.tuner[row.field].value_or(row.base);
    }
    return row.base;
}

namespace {

/// How a row writes its numbers when it writes them all alike (`60.0%`, `24.5 psi`, `3`): their decimals and what
/// follows them. Missing for words, or a different ending each (`OFF`, `1 · Max`)
std::optional<std::pair<int, std::string>> plainNumbers(const std::vector<std::string>& texts) {
    static const std::regex number(R"(^-?\d+(?:\.(\d+))?(.*)$)");
    std::optional<std::pair<int, std::string>> out;
    for (const std::string& text : texts) {
        std::smatch parts;
        if (!std::regex_match(text, parts, number))
            return std::nullopt;
        const std::pair<int, std::string> way{static_cast<int>(parts[1].length()), parts[2].str()};
        if (out && *out != way)
            return std::nullopt;
        out = way;
    }
    return out;
}

} // namespace

std::string rowText(const SetupRow& row, double value) {
    if (row.texts.empty() || !std::isfinite(value))
        return js::text(value);
    const double place = (value - row.min) / row.step;
    const double nearest = std::round(place);
    const double last = static_cast<double>(row.texts.size() - 1);
    if (nearest >= 0.0 && nearest <= last && std::abs(place - nearest) < 1e-6)
        return row.texts[static_cast<std::size_t>(nearest)];
    // Between two steps: a dial kept to 3 places, or a tyre setup the car came with. A row of plain numbers
    // writes it as it writes them; a dial's words (OFF, an engine map's names) stand for whole values only,
    // and between them the web writes the whole number, but for the differential's percentages. A chassis row
    // of a setup in the sheet is always on a step
    const auto dial = static_cast<TunerDial>(row.field);
    if (row.kind == SetupRow::Kind::Tuner &&
        (dial == TunerDial::DiffEntry || dial == TunerDial::DiffMid || dial == TunerDial::DiffExit))
        return js::text(js::round(10.0 + (value - 1.0) * 90.0 / 11.0)) + "%";
    if (row.kind == SetupRow::Kind::Chassis)
        return row.texts[static_cast<std::size_t>(clamp(js::round(place), 0.0, last))];
    if (const auto way = plainNumbers(row.texts))
        return js::toFixed(value, way->first) + way->second;
    return js::text(js::round(value));
}

SetupState withRowValue(const SetupRow& row, SetupState state, double value) {
    switch (row.kind) {
    case Kind::Chassis:
        state.chassis[chassisField(row)] =
            into(js::fixed((value - row.base) / row.perUnit, 4), limitOf(chassisField(row)));
        break;
    case Kind::AntiRollBar: {
        // A bar that can come off has 0 on its scale
        const bool detachable = row.min <= 0.0;
        const double click = js::round(value);
        state.chassis[chassisField(row)] =
            click <= 0.0 && detachable ? kBarDetached
                                       : into((js::max(1.0, click) - 11.0) * 5.0, limitOf(chassisField(row)));
        break;
    }
    case Kind::Blankets: {
        const double on = js::round(value);
        state.chassis[chassisField(row)] = on == row.base ? 0.0 : on >= 1.0 ? 1.0 : -1.0;
        break;
    }
    case Kind::Tyre:
        tyreValue(state.tyres, row.field) = value;
        break;
    case Kind::Tuner:
        state.tuner[row.field] = value;
        break;
    }
    return state;
}

SetupState clampedToSheet(const std::vector<SetupGroup>& sheet, const SetupState& state) {
    SetupState out{.chassis = {}, .tyres = state.tyres, .tuner = {}};
    for (const SetupGroup& group : sheet)
        for (const SetupRow& row : group.rows) {
            if (row.kind == Kind::Tuner) {
                const std::optional<double>& given = state.tuner[row.field];
                if (!given)
                    continue;
                const double safe = std::isfinite(*given) ? js::min(row.max, js::max(row.min, *given)) : row.base;
                out = withRowValue(row, out, js::fixed(safe, 3));
                continue;
            }
            const double value = rowValue(row, state);
            const double clamped = std::isfinite(value) ? js::min(row.max, js::max(row.min, value)) : row.base;
            // Onto the sliders' own steps, so that a value between them (2.37 clicks) can't pass
            const double safe =
                row.kind != Kind::Tyre && row.step > 0.0
                    ? js::min(row.max,
                              js::max(row.min, js::fixed(row.min + js::round((clamped - row.min) / row.step) * row.step,
                                                         4)))
                    : clamped;
            out = withRowValue(row, out, safe);
        }
    // The differential's dials go together: where the sheet has one, the car has those without a row in its
    // cockpit. On any other car they are the garage's mechanical setting, and none is kept
    const auto has = [&sheet](TunerDial dial) {
        return std::ranges::any_of(sheet, [dial](const SetupGroup& group) {
            return std::ranges::any_of(group.rows, [dial](const SetupRow& row) {
                return row.kind == Kind::Tuner && row.field == static_cast<std::size_t>(dial);
            });
        });
    };
    if (has(TunerDial::DiffEntry))
        for (const TunerDial dial : {TunerDial::DiffEntry, TunerDial::DiffMid, TunerDial::DiffExit}) {
            const auto i = static_cast<std::size_t>(dial);
            if (!out.tuner[i] && state.tuner[i] && std::isfinite(*state.tuner[i]))
                out.tuner[i] = js::min(12.0, js::max(1.0, js::round(*state.tuner[i])));
        }
    return out;
}

ChassisSetup clampedToSheet(const std::vector<SetupGroup>& sheet, const ChassisSetup& chassis) {
    return clampedToSheet(sheet, SetupState{.chassis = chassis, .tyres = {}, .tuner = {}}).chassis;
}

SetupState withPreset(const std::vector<SetupGroup>& sheet, const SetupState& current, const ChassisSetup& chassis,
                      const std::optional<TyreSetup>& tyres, const GarageTuner& tuner) {
    SetupState state{.chassis = chassis, .tyres = tyres.value_or(current.tyres), .tuner = current.tuner};
    for (std::size_t i = 0; i < kTunerDials; i++)
        if (tuner[i])
            state.tuner[i] = tuner[i];
    return clampedToSheet(sheet, state);
}

} // namespace lcd
