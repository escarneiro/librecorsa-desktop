#include "hud/flap_words.hpp"

namespace lcd::hud {

FlapReadout flapReadout(const DriveState::FlapReading& flaps) {
    FlapReadout out{.label = {},
                    .open = flaps.open,
                    .armed = !flaps.open && flaps.available,
                    .queued = !flaps.open && flaps.queued,
                    .onStraights = flaps.onStraights};
    const bool x = flaps.onStraights;
    out.label = out.open     ? (x ? "X-MODE" : "DRS OPEN")
                : out.queued ? (x ? "X QUEUED" : "DRS QUEUED")
                : out.armed  ? (x ? "X ARMED" : "DRS ARMED")
                             : (x ? "Z-MODE" : "DRS");
    return out;
}

FlapNotice flapNotice(const DrivenCar::FlapWord& word) {
    using Kind = DrivenCar::FlapWord::Kind;
    using Look = FlapNotice::Look;
    using Icon = FlapNotice::Icon;
    const Look look = word.earned ? Look::Solid : Look::Soft;
    switch (word.kind) {
    case Kind::Straight:
        return {"X-MODE", "Straight Mode", Look::Solid, Icon::Open};
    case Kind::Overtake:
        return {"OVERTAKE", word.earned ? "Enabled" : "Locked", look, Icon::Overtake};
    case Kind::Zone:
        break;
    }
    return {word.zone, word.earned ? "DRS enabled" : "DRS not enabled", look,
            word.earned ? Icon::Open : Icon::Shut};
}

FlapNotice queuedNotice(bool onStraights) {
    return {onStraights ? "X-MODE" : "DRS", "Queued", FlapNotice::Look::Outline, FlapNotice::Icon::Shut};
}

std::optional<FlapNotice> FlapNotices::update(const std::optional<DriveState::FlapReading>& flaps,
                                              double milliseconds) {
    constexpr double kShownMs = 2500.0;
    if (!flaps)
        return std::nullopt;
    if (flaps->word && flaps->word->count != told_) {
        told_ = flaps->word->count;
        ends_ = milliseconds + kShownMs;
    }
    if (flaps->queued && !flaps->open)
        return queuedNotice(flaps->onStraights);
    return flaps->word && milliseconds < ends_ ? std::optional(flapNotice(*flaps->word)) : std::nullopt;
}

std::string energyModeName(EnergyMode mode) {
    switch (mode) {
    case EnergyMode::Charge:
        return "Charge";
    case EnergyMode::LiftAndCoast:
        return "Low speed";
    case EnergyMode::Balanced:
        return "Balanced";
    case EnergyMode::Race:
        return "Race";
    case EnergyMode::Push:
        break;
    }
    return "Attack";
}

} // namespace lcd::hud
