#include "sim/pit_crew.hpp"

#include <cmath>
#include <utility>

namespace lcd {

PitCrew::PitCrew(DrivenCar& car, std::function<double()> chance)
    : car_(car), stops_(car.pitLane(), car.compound(), std::move(chance)) {}

void PitCrew::newRun() {
    stops_.reset(car_.compound());
    reading_ = {};
    immobile_.reset();
    found_.reset();
    tow_.cancel();
    hold_ = 0.0;
    towAsked_ = toBox_ = toGrid_ = false;
    car_.limiter.reset();
}

void PitCrew::drive(double seconds, const PlayerInput& input, bool towHeld) {
    if (std::exchange(toBox_, false))
        car_.toPitBox(stops_.box()->index);
    if (std::exchange(toGrid_, false))
        car_.toBackOfGrid();
    const double speed = std::abs(car_.place().forwards);
    const PitStops::Step step =
        stops_.update({.seconds = seconds, .spot = car_.place().pit, .s = car_.place().s, .speed = speed});
    reading_ = step.reading;
    // New tyres, on the same compound too
    if (step.served)
        car_.fitCompound(step.served->compound);
    PlayerInput held = input;
    stops_.hold(held, speed);
    car_.limiter = stops_.limiter();
    car_.drive(seconds, held);
    watch(seconds, input, towHeld);
}

void PitCrew::watch(double seconds, const PlayerInput& own, bool towHeld) {
    const CarPlace& place = car_.place();
    const Drivetrain& drive = car_.vehicle().state().drive;
    found_ = immobile_.update({.seconds = seconds,
                               .watched = !car_.autopilotDrives && !place.pit && !stops_.holdsCar(),
                               .kmh = place.forwards * 3.6,
                               .throttle = own.throttle,
                               .brake = own.brake,
                               .handbrake = own.handbrake,
                               .clutch = own.clutch,
                               .gear = drive.gear,
                               .stalled = drive.stall.stalled,
                               .offTrack = place.offTrack});
    // Damage comes with 8.5
    takes_ = towSeconds(0.0);
    const Tow::Step step = tow_.update({.seconds = seconds,
                                        .offered = found_ && found_->offered,
                                        .held = towHeld && !(own.brake > 0.5),
                                        .asked = std::exchange(towAsked_, false),
                                        .takes = takes_});
    hold_ = step.hold;
    if (step.started)
        toBox_ = stops_.box() != nullptr;
    if (tow_.under())
        stops_.towing(tow_.left(), tow_.total());
    if (step.done) {
        // Without a pit lane it waited where it was
        toGrid_ = stops_.box() == nullptr;
        stops_.endTow();
    }
}

std::optional<PitReading> PitCrew::pit() const {
    if (stops_.lane() == nullptr && !reading_.limiter)
        return std::nullopt;
    return reading_;
}

std::optional<RecoveryReading> PitCrew::recovery() const {
    if (!found_ && !tow_.under())
        return std::nullopt;
    RecoveryReading out;
    out.found = found_;
    out.hold = hold_;
    out.takes = takes_;
    if (tow_.under())
        out.left = tow_.left();
    out.toPits = stops_.box() != nullptr;
    return out;
}

} // namespace lcd
