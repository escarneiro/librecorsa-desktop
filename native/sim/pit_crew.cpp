#include "sim/pit_crew.hpp"

#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// A car that is out stays where it is for this long before its new run (s)
constexpr double kWreckSeconds = 1.5;

} // namespace

PitCrew::PitCrew(DrivenCar& car, std::function<double()> chance)
    : car_(car), chance_(std::move(chance)), stops_(car.pitLane(), car.compound(), [this] { return chance_(); }),
      damage_([this] { return chance_(); }), hits_(car.wallImpacts()) {}

void PitCrew::newRun() {
    runs_++;
    stops_.reset(car_.compound());
    reading_ = {};
    immobile_.reset();
    found_.reset();
    tow_.cancel();
    hold_ = 0.0;
    towAsked_ = toBox_ = toGrid_ = false;
    wallBroke_.reset();
    speeding_ = placed_ = false;
    car_.limiter.reset();
    repair();
}

void PitCrew::goBack(const CarDamage::Parts& then) {
    stops_.goBack();
    immobile_.reset();
    found_.reset();
    tow_.cancel();
    hold_ = 0.0;
    towAsked_ = toBox_ = toGrid_ = false;
    damage_.putBack(then);
    car_.vehicle().damage = damage_.effects();
    damaged_ = damage_.reading();
    hits_ = car_.wallImpacts();
    out_ = 0.0;
}

void PitCrew::repair() {
    damage_.repair();
    damaged_.reset();
    car_.vehicle().damage = {};
    hits_ = car_.wallImpacts();
    out_ = 0.0;
}

bool PitCrew::wrecked() const {
    return out_ >= kWreckSeconds;
}

void PitCrew::takeHits(double seconds) {
    wallBroke_.reset();
    // Switched off, and hits from now on aren't counted when it is on again
    if (damage_.level == DamageLevel::Off) {
        repair();
        return;
    }
    if (car_.wallImpacts() != std::exchange(hits_, car_.wallImpacts()) && car_.lastImpact()) {
        const WallImpact& hit = *car_.lastImpact();
        if (const auto broke = damage_.hit({.left = hit.place.x, .forward = hit.place.z, .speed = hit.speed}))
            wallBroke_ = broke->severity;
    }
    car_.vehicle().damage = damage_.effects();
    damaged_ = damage_.reading();
    out_ = damaged_ && damaged_->out ? out_ + seconds : 0.0;
}

void PitCrew::drive(double seconds, const PlayerInput& input, bool towHeld) {
    placed_ = toBox_ || toGrid_;
    if (std::exchange(toBox_, false))
        car_.toPitBox(stops_.box()->index);
    if (std::exchange(toGrid_, false))
        car_.toBackOfGrid();
    const double speed = std::abs(car_.place().forwards);
    const PitStops::Step step =
        // (only a race's crew is told of punctures: alone, they count as damage)
        stops_.update({.seconds = seconds,
                       .spot = car_.place().pit,
                       .s = car_.place().s,
                       .speed = speed,
                       .damage = damaged_ ? damaged_->overall : 0.0});
    reading_ = step.reading;
    speeding_ = step.speeding;
    // New tyres, on the same compound too
    if (step.served)
        car_.fitCompound(step.served->compound);
    if (step.served && step.served->repair)
        repair();
    PlayerInput held = input;
    stops_.hold(held, speed);
    car_.limiter = stops_.limiter();
    car_.drive(seconds, held);
    watch(seconds, input, towHeld);
    takeHits(seconds);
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
                               .ranDry = car_.ranDry(),
                               .offTrack = place.offTrack});
    takes_ = towSeconds(repairSeconds(damaged_ ? damaged_->overall : 0.0, 0));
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
        repair();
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
