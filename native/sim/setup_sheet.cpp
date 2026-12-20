#include "sim/setup_sheet.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/car_setup.hpp"

#include <cmath>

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
    // The differential's dials are the garage's mechanical setting on every car with a sheet here (the web's GT3
    // sheet): none is ever set by a row of it, so none is kept
    return out;
}

ChassisSetup clampedToSheet(const std::vector<SetupGroup>& sheet, const ChassisSetup& chassis) {
    return clampedToSheet(sheet, SetupState{.chassis = chassis, .tyres = {}, .tuner = {}}).chassis;
}

} // namespace lcd
