#include "app/hud_model.hpp"

#include "core/jsmath.hpp"
#include "sim/drive_state.hpp"

namespace lcd {

namespace {

bool same(const hud::BladeReadings& a, const hud::BladeReadings& b) {
    return a.speed == b.speed && a.speedUnit == b.speedUnit && a.gear == b.gear && a.shift == b.shift &&
           a.ledOn == b.ledOn && a.ledTone == b.ledTone && a.delta == b.delta && a.deltaTone == b.deltaTone &&
           a.deltaBar == b.deltaBar && a.deltaGaining == b.deltaGaining && a.rpm == b.rpm && a.rpmBar == b.rpmBar &&
           a.rpmTone == b.rpmTone && a.lapClock == b.lapClock && a.lapInvalid == b.lapInvalid && a.tag == b.tag &&
           a.last == b.last && a.lastInvalid == b.lastInvalid && a.lastMark == b.lastMark && a.best == b.best && a.bestTone == b.bestTone &&
           a.optimal == b.optimal && a.optimalKnown == b.optimalKnown && a.predicted == b.predicted &&
           a.predictedTone == b.predictedTone && a.predictedTrend == b.predictedTrend;
}

} // namespace

HudModel::HudModel(double trackLengthM, std::array<double, 2> revRange, QObject* parent)
    : QObject(parent), revRange_(revRange), tracker_(trackLengthM) {}

void HudModel::update(const DriveState& car, std::uint64_t runId) {
    const LapTimes& times = car.times;
    // The delta as the web's HUD keeps it: no trace on the out-lap, where no lap is timed
    std::optional<double> deltaS;
    if (!times.outLap) {
        LapSample sample;
        sample.lapCount = times.lap;
        sample.lastLapTimeMs = times.last;
        sample.bestLapTimeMs = times.best;
        sample.trackDistanceM = car.place.s;
        sample.currentLapTimeMs = times.now;
        sample.runId = runId;
        tracker_.update(sample);
        deltaS = tracker_.delta(sample.trackDistanceM, sample.currentLapTimeMs);
    }

    hud::BladeInputs in;
    in.speedKmh = js::max(0.0, car.place.forwards * 3.6);
    in.gear = car.gear;
    in.rpm = js::round(car.engineRpm);
    in.revRange = revRange_;
    in.deltaS = deltaS;
    in.currentLapTimeMs = times.now;
    in.outLap = times.outLap;
    in.lastLapTimeMs = times.last;
    in.bestLapTimeMs = times.best;
    in.lastLapValid = times.lastCounts;
    in.lapInvalid = !times.counts;
    in.bestSectorTimesMs = times.bestSectors;
    in.unit = unit_;
    const hud::BladeReadings readings = hud::bladeReadings(in);
    if (shown_ && same(readings, r_))
        return;
    r_ = readings;
    shown_ = true;
    emit changed();
}

void HudModel::hide() {
    if (!shown_)
        return;
    shown_ = false;
    emit changed();
}

QColor HudModel::colour(hud::Tone tone) {
    switch (tone) {
    case hud::Tone::Chalk:
        return QColor(0xf5, 0xf7, 0xfa);
    case hud::Tone::Slate:
        return QColor(0x8e, 0x96, 0xaa);
    case hud::Tone::Gain:
    case hud::Tone::Green:
        return QColor(0x00, 0xe6, 0x76);
    case hud::Tone::Loss:
    case hud::Tone::Red:
        return QColor(0xff, 0x2a, 0x3c);
    case hud::Tone::Best:
        return QColor(0xb8, 0x45, 0xff);
    case hud::Tone::Caution:
    case hud::Tone::Yellow:
        return QColor(0xff, 0xb3, 0x00);
    case hud::Tone::Shift:
        break;
    }
    return QColor(0x00, 0xe5, 0xff);
}

QVariantList HudModel::leds() const {
    QVariantList list;
    for (std::size_t i = 0; i < r_.ledOn.size(); i++)
        list.append(r_.ledOn[i] ? colour(r_.ledTone[i]) : QColor(Qt::transparent));
    return list;
}

QString HudModel::tag() const {
    switch (r_.tag) {
    case hud::BladeReadings::Tag::Invalid:
        return "INVALID";
    case hud::BladeReadings::Tag::OutLap:
        return "OUT LAP";
    case hud::BladeReadings::Tag::OnPb:
        return "ON A PB";
    case hud::BladeReadings::Tag::None:
        break;
    }
    return {};
}

QColor HudModel::tagColor() const {
    switch (r_.tag) {
    case hud::BladeReadings::Tag::Invalid:
        return colour(hud::Tone::Loss);
    case hud::BladeReadings::Tag::OnPb:
        return colour(hud::Tone::Gain);
    case hud::BladeReadings::Tag::OutLap:
    case hud::BladeReadings::Tag::None:
        break;
    }
    return colour(hud::Tone::Slate);
}

} // namespace lcd
