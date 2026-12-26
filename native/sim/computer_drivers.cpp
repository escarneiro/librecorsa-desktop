#include "sim/computer_drivers.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"
#include "sim/speed_plan.hpp"
#include "sim/vehicle_parts.hpp"
#include "sim/wet_tyre.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

constexpr std::array kDrivers{
    DriverProfile{"KIG", 0xff8000, 0.975, 0.2, 0.05},  DriverProfile{"MUS", 0xee1a10, 0.968, 0.5, -0.05},
    DriverProfile{"NYA", 0x27f4d2, 0.961, -0.3, 0.08}, DriverProfile{"RUB", 0x636af4, 0.954, 0.3, -0.03},
    DriverProfile{"HUY", 0xb6babd, 0.947, -0.5, 0.0},  DriverProfile{"GIS", 0x109e75, 0.951, 0.6, -0.06},
    DriverProfile{"KAR", 0xff87bc, 0.944, 0.1, 0.04},  DriverProfile{"NYU", 0x38a6ff, 0.958, -0.1, 0.02},
    DriverProfile{"BUT", 0xe2bc42, 0.94, 0.4, -0.02},  DriverProfile{"RUH", 0xeef2f6, 0.936, -0.4, 0.06},
    DriverProfile{"KIB", 0xdc4468, 0.947, 0.8, -0.08},
};

/// How alike a usual driver's laps are, from 0 to 1, in the class of closed cars
constexpr double kSteadiness = 0.88;
/// The spread that `SkillLevel::mistakes` is for
constexpr double kUsualSpread = 0.15;
/// Nobody goes faster than this share of the car's limits
constexpr double kMostPace = 1.035;
/// Between places in the table of corners (m)
constexpr double kCornerGrid = 5.0;

// Across the road (m), and how fast it goes there (m/s)
constexpr double kRoadEdge = 1.2;
constexpr double kMostAside = 6.0;
constexpr double kSideways = 2.2;
/// A bend and a tight one (1/m)
constexpr double kBend = 0.006;
constexpr double kTightBend = 0.012;
/// Everyone leaves the start's lanes after this (m)
constexpr double kStartLanes = 900.0;

/// Once the weather has called for other tyres so long (s), they go on
constexpr double kTyreChange = 25.0;
// Water on the line (mm) above which rain tyres are called for
constexpr double kForIntermediates = 0.2;
constexpr double kForWets = 1.15;
/// Slower than this a car doesn't sweep the road (m/s)
constexpr double kRolling = 1.0;
/// Until tyres have done so many laps, a driver is careful while they grip less than this
constexpr double kWarmLaps = 1.8;
constexpr double kWarmGrip = 0.96;

// Out of the race from this much damage, and taken away after some seconds
constexpr double kWrecked = 0.85;
constexpr double kTakenAway = 20.0;
constexpr double kCarLength = 5.0;

/// The tyres' grip in the wet as the drivers judge it, not each car's own
WetTraits usualTraits(CompoundSlot compound) {
    if (compound == CompoundSlot::Intermediate)
        return {.dryGrip = 0.9, .wetGrip = 0.78, .clears = 1.25, .treadDepth = 2.5};
    if (compound == CompoundSlot::Wet)
        return {.dryGrip = 0.82, .wetGrip = 0.79, .clears = 2.65, .treadDepth = 5.5};
    return {};
}

bool forRain(CompoundSlot compound) {
    return compound == CompoundSlot::Intermediate || compound == CompoundSlot::Wet;
}

CompoundSlot calledFor(double lineWater) {
    if (lineWater > kForWets)
        return CompoundSlot::Wet;
    return lineWater > kForIntermediates ? CompoundSlot::Intermediate : CompoundSlot::Medium;
}

/// From lights out until the driver lets the brakes go (s). Some make a mess of it, more so at a low skill
double launchReaction(double skill, double chance, double mess) {
    const double k = clamp(skill / 100.0, 0.0, 1.0);
    const double reacts = 0.3 - 0.13 * k + (chance - 0.5) * 0.1;
    const double messes = 0.17 - 0.13 * k;
    return reacts + (mess < messes ? 0.2 + 0.3 * (mess / messes) : 0.0);
}

} // namespace

std::span<const DriverProfile> driverProfiles() {
    return kDrivers;
}

void LapClock::start(double s) {
    *this = LapClock(length_);
    s_ = s;
    distance_ = startedAt_ = s > length_ / 2.0 ? s - length_ : s;
}

bool LapClock::update(double s, double now) {
    distance_ += wrapHalf(s - s_, length_);
    s_ = s;
    const int laps = static_cast<int>(std::floor(distance_ / length_));
    if (laps <= laps_)
        return false;
    laps_ = laps;
    const double lap = now - lapFrom_;
    lapFrom_ = now;
    if (lap > 1.0) {
        last_ = lap;
        best_ = best_ ? js::min(*best_, lap) : lap;
    }
    return true;
}

ComputerDriver::Circuit::Circuit(const Track& on) : track(on), corners(lapSections(on)) {
    const double n = js::max(8.0, std::ceil(on.length() / kCornerGrid));
    for (double i = 0.0; i < n; i++) {
        std::optional<std::size_t>& here = at_.emplace_back();
        for (std::size_t k = 0; k < corners.size() && !here; k++)
            if (corners[k].has((i * on.length()) / n, on.length()))
                here = k;
    }
}

std::optional<std::size_t> ComputerDriver::Circuit::cornerAt(double s) const {
    const auto n = static_cast<double>(at_.size());
    const double i = std::floor((wrap(s, track.length()) / track.length()) * n);
    return at_[static_cast<std::size_t>(i) % at_.size()];
}

ComputerDriver::ComputerDriver(DrivenCar& car, const Circuit& circuit, const DriverProfile& profile,
                               double skill)
    : car_(car), circuit_(circuit), profile_(profile), learning_(circuit.corners, circuit.track.length()),
      damage_([this] { return damageDice_(); }, car.contactBox().halfLength, car.contactBox().halfWidth,
              car.contactBox().ahead),
      clock_(circuit.track.length()) {
    car_.autopilotDrives = true;
    car_.autopilotRecovers = false;
    car_.autopilotKicksDown = car_.vehicle().car().autopilot.kicksDown;
    car_.vehicle().light = true;
    car_.automaticGearbox = true;
    // Where the driver takes over from the autopilot, it has none
    car_.onPro = true;
    car_.aids.traction = 0;
    car_.aids.abs = 0;
    setSkill(skill);
}

void ComputerDriver::setSkill(double skill) {
    skill_ = clamp(skill, 0.0, 100.0);
    level_ = skillLevel(skill_);
    car_.autopilot().skill = skill_;
    basePace_ = js::min(kMostPace, (1.0 - (1.0 - profile_.pace) * level_.field) * level_.pace);
    pace_ = basePace_;
    retune();
}

double ComputerDriver::lineHere() const {
    return lineOffset(circuit_.track.sampleAt(car_.place().s), drivenLine(car_.vehicle().car()));
}

void ComputerDriver::ready(std::uint32_t seed, int race, bool standing, DamageLevel damage) {
    Autopilot& driver = car_.autopilot();
    driver.cap = std::numeric_limits<double>::infinity();
    const std::uint32_t own = seedOf(profile_.code);
    dice_ = Dice(seed ^ own);
    late_.assign(circuit_.corners.size(), 0.0F);
    mistakeAt_.reset();
    mistake_ = Mistake::MissedApex;
    tally_ = {};
    learning_ = SectionLearning(circuit_.corners, circuit_.track.length());
    damageDice_ = Dice((seed + static_cast<std::uint32_t>(race) * 0x9e37u) ^ own ^ 0x5bd1e995u);
    damage_.level = damage;
    // Its tyres remember their heat
    car_.vehicle().racing = true;
    damage_.repair();
    car_.vehicle().damage = {};
    retiredAt_.reset();
    removed_ = false;
    wallHits_ = car_.wallImpacts();
    hands_.become(skill_, dice_());
    hands_.reset();
    const double chance = dice_();
    const double reacts = launchReaction(skill_, chance, dice_());
    reacts_ = standing ? reacts : 0.0;
    // Off the grid in its own lane, rather than across the others to the line
    startLane_ = car_.place().lateral;
    aside_ = clamp(car_.place().lateral - lineHere(), -kMostAside, kMostAside);
    driver.offset = aside_;
    stuck_ = 0.0;
    clock_.start(car_.place().s);
}

void ComputerDriver::newLap() {
    const double spread = 1.0 - clamp(kSteadiness + profile_.steadiness, 0.0, 1.0);
    pace_ = basePace_ * (1.0 + clamp(dice_.around() * level_.lapSpread * spread, -0.03, 0.03));
    for (float& late : late_)
        late = static_cast<float>(js::max(0.0, dice_.around() * level_.brakeSpread * spread));
    const bool mistake = dice_() < level_.mistakes * (spread / kUsualSpread);
    mistakeAt_.reset();
    if (mistake && !circuit_.corners.empty()) {
        mistakeAt_ =
            static_cast<std::size_t>(std::floor(dice_() * static_cast<double>(circuit_.corners.size())));
        const double kind = dice_();
        mistake_ = kind < 0.35 ? Mistake::Lockup : kind < 0.75 ? Mistake::MissedApex : Mistake::ExitSnap;
        tally_.mistakes++;
    }
    retune();
}

void ComputerDriver::retune() {
    const OwnLine& own = car_.autopilot().line();
    const double length = circuit_.track.length();
    if (ownVersion_ != own.version()) {
        ownVersion_ = own.version();
        braking_ = brakingOf(own.speeds(), length);
    }
    const auto change = [this](double s) {
        const auto corner = circuit_.cornerAt(s);
        const SpeedChange learnt = learning_.at(s);
        // Not before the first `ready`
        const double late = corner && *corner < late_.size() ? static_cast<double>(late_[*corner]) : 0.0;
        double hot = 1.0;
        double locking = 0.0;
        if (corner && corner == mistakeAt_) {
            hot = mistake_ == Mistake::ExitSnap ? 0.96 : mistake_ == Mistake::Lockup ? 1.04 : 1.06;
            locking = mistake_ == Mistake::Lockup ? -0.04 : 0.0;
        }
        return SpeedChange{.brakeReserve =
                               js::max(0.0, level_.brakeReserve + learnt.brakeReserve + late + locking),
                           .corners = level_.corners * learnt.corners * hot};
    };
    car_.autopilot().speeds = targetSpeeds(own.speeds(), circuit_.track, change, braking_);
}

void ComputerDriver::feel(Weather& weather, std::optional<CompoundSlot> called, double seconds) {
    const double speed = std::abs(car_.place().forwards);
    if (speed > kRolling)
        weather.sweep(car_.place().s, car_.place().lateral - lineHere(), speed, seconds);
    car_.feel(weather);
    if (called && car_.autopilotDrives)
        chooseTyres(*called, seconds);
}

void ComputerDriver::chooseTyres(CompoundSlot called, double seconds) {
    const CompoundSlot now = car_.compound();
    const bool atOnce = seconds == 0.0 || !tyres_;
    if (!tyres_)
        tyres_ = {.wanted = now, .waited = 0.0, .slick = forRain(now) ? CompoundSlot::Medium : now};
    TyreCall& call = *tyres_;
    if (!forRain(now))
        call.slick = now;
    const CompoundSlot wanted = forRain(called) ? called : call.slick;
    // Another call waits a time of its own
    if (wanted == now || wanted != call.wanted)
        call.waited = 0.0;
    call.wanted = wanted;
    if (wanted == now)
        return;
    call.waited += seconds;
    if (atOnce || call.waited >= kTyreChange) {
        call.waited = 0.0;
        car_.fitCompound(wanted);
    }
}

double ComputerDriver::paceIn(const Weather& weather) const {
    const CompoundSlot compound = car_.compound();
    if (!(weather.water() > 0.0) && !forRain(compound))
        return 1.0;
    const CarPlace& at = car_.place();
    const double water =
        weather.waterAt(at.s, at.lateral, lineOffset(circuit_.track.sampleAt(at.s), RacingLine::F1));
    const WetTraits tyre = usualTraits(compound);
    const double severity = car_.vehicle().realism.wet;
    const auto gripAt = [&](double speed) {
        return tyre.dryGrip * wetGrip(tyre, water, speed, severity, 0.0);
    };
    const double inCorners = gripAt(40.0);
    // Where water stands the tyres swim into the big braking zones
    const double fast = water > 1.0 ? gripAt(65.0) : inCorners;
    const double grip = js::min(inCorners, 0.5 * (inCorners + fast));
    const double standing = water > 1.2 ? 0.05 * js::min(1.0, (water - 1.2) / 1.4) : 0.0;
    return js::min(1.0, js::pow(js::max(0.1, grip), 0.65) * (1.0 - 0.03 * wetness(water) - standing));
}

double ComputerDriver::tyreGrip() const {
    // At the limit in a corner (m/s)
    constexpr double kSliding = 2.0;
    const Vehicle& vehicle = car_.vehicle();
    const Surroundings& around = vehicle.surroundings;
    const WetTraits traits = vehicle.tyre(true).data.wet.value_or(WetTraits{});
    std::array<double, 2> axles{};
    for (std::size_t i = 0; i < 4; i++) {
        const VehicleWheel& wheel = vehicle.state().wheels[i];
        const double water = around.waterUnder[i] > 0.0 ? around.waterUnder[i] : around.water;
        axles[i / 2] += wheel.heatGrip *
                        wetRubberGrip(traits, wheel.heat.meanSurface, kSliding, wheel.load,
                                      water > 0.0 ? wetness(water) : around.wetness) /
                        2.0;
    }
    const double grip = js::min(axles[0], axles[1]);
    return std::isfinite(grip) ? js::min(1.0, js::max(0.0, grip)) : 1.0;
}

/// Times its pace, on tyres that aren't warm yet
double ComputerDriver::coldPace() const {
    const double length = js::max(1.0, circuit_.track.length());
    const double laps = clock_.laps() + clamp(car_.place().s / length, 0.0, 1.0);
    const double grip = tyreGrip();
    if (laps >= kWarmLaps || grip >= kWarmGrip)
        return 1.0;
    const double left = js::max(0.0, js::min(1.0, 1.0 - js::max(0.0, laps) / kWarmLaps));
    const double less = js::min(js::max(0.0, js::min(0.5, 1.0 - grip)), 0.14 * left);
    return std::sqrt(js::round(js::max(0.5, 1.0 - less) * 100.0) / 100.0);
}

double ComputerDriver::damagedGrip() const {
    if (damage_.pristine())
        return 1.0;
    const std::array<double, 4> grip = damage_.effects().grip;
    // The outer wheel of the weaker axle holds the car
    const auto axle = [&grip](std::size_t left) {
        return 0.7 * js::min(grip[left], grip[left + 1]) + 0.3 * js::max(grip[left], grip[left + 1]);
    };
    return js::min(js::min(1.0 - 0.35 * damage_.overall(), axle(0)), axle(2));
}

void ComputerDriver::plan(const Weather* weather, double seconds) {
    const CarPlace& at = car_.place();
    const Track& track = circuit_.track;
    const double inWeather = weather != nullptr ? paceIn(*weather) : 1.0;
    const double wet = clamp((1.0 - inWeather) / 0.25, 0.0, 1.0);
    const TrackSample here = track.sampleAt(at.s);
    const double line = lineOffset(here, drivenLine(car_.vehicle().car()));
    const double half = here.width / 2.0 - kRoadEdge;

    // As far as it needs to brake: no corner is met far from the line
    double bend = std::abs(here.curvature);
    const double looks = 30.0 + (at.forwards * at.forwards) / 60.0;
    for (double d = 10.0; d <= looks; d += 10.0)
        bend = js::max(bend, std::abs(track.curvatureAt(std::fmod(at.s + d, track.length()))));
    const double most = bend > kTightBend ? 1.2 : bend > kBend ? 2.5 : kMostAside;
    if (startLane_ && (bend > kBend || clock_.distance() - clock_.startedAt() > kStartLanes))
        startLane_.reset();
    const double wanted = startLane_ ? clamp(clamp(*startLane_, -half, half) - line, -most, most) : 0.0;
    const double step = kSideways * (1.0 - 0.45 * wet) * seconds;
    aside_ += js::max(-step, js::min(step, wanted - aside_));
    // Where the line comes to the road's edge, not over it
    if (hands_.racing())
        aside_ = clamp(aside_, js::min(0.0, -half - line), js::max(0.0, half - line));

    // Off its line and behind others a corner is tighter
    const double inWake = 1.0 - 0.05 * js::max(0.0, 1.0 - wakeShare_);
    const double cold = inWeather >= 0.999 ? coldPace() : 1.0;
    const double planned = pace_ * inWeather * cold * std::sqrt(damagedGrip());
    const double far = js::max(0.0, std::abs(aside_) - most);
    Autopilot& driver = car_.autopilot();
    driver.offset = aside_;
    driver.pace =
        js::min(kMostPace, planned) * ((1.0 - 0.012 * std::abs(aside_)) * (1.0 - 0.015 * far)) * inWake;
    driver.cap = std::numeric_limits<double>::infinity();
    driver.steeringGain = 1.0;
    // The car has learnt how fast a corner is
    if (ownVersion_ != driver.line().version())
        retune();
}

HandledCar ComputerDriver::handled() const {
    const CarPlace& at = car_.place();
    const TrackSample here = circuit_.track.sampleAt(at.s);
    const Quaternion& q = car_.vehicle().state().orientation;
    const double heading = js::atan2(2.0 * (q.x * q.z + q.w * q.y), 1.0 - 2.0 * (q.x * q.x + q.y * q.y)) -
                           js::atan2(here.tangent.x, here.tangent.z);
    return {.forwards = at.forwards,
            .sideways = at.sideways,
            .turning = at.turning,
            .roadTurning = at.forwards * here.curvature,
            .heading = js::atan2(js::sin(heading), js::cos(heading)),
            .lateral = at.lateral,
            .steer = car_.steering(),
            .throttle = car_.vehicle().lastInput().throttle,
            .brake = car_.vehicle().lastInput().brake};
}

void ComputerDriver::drive(double seconds, double now, bool clear) {
    using Mode = DriverHands::Mode;
    const auto drives = [](Mode mode) { return mode == Mode::Racing || mode == Mode::Rejoining; };
    Autopilot& driver = car_.autopilot();
    const Mode before = hands_.mode();
    const Handled how = hands_.drive(seconds, handled(), clear);
    if (!drives(before) && drives(hands_.mode())) {
        // From where the car is now, rather than snatched back to the line
        aside_ = clamp(car_.place().lateral - lineHere(), -8.0, 8.0);
        driver.offset = aside_;
    }
    if (before != Mode::Spinning && hands_.mode() == Mode::Spinning) {
        tally_.spins++;
        learning_.interrupt();
    }
    const Surroundings& around = car_.vehicle().surroundings;
    const VehicleDamage& broken = car_.vehicle().damage;
    // With what damage took off the car's own wings, as in the web version
    const bool whole = broken.frontDownforce == 1.0 && broken.rearDownforce == 1.0 && broken.drag == 1.0;
    const double left = whole ? 0.46 * around.wakeFrontDownforce + 0.54 * around.wakeRearDownforce
                              : 0.5 * (around.wakeFrontDownforce * broken.frontDownforce +
                                       around.wakeRearDownforce * broken.rearDownforce);
    wakeShare_ = js::round(left * 1000.0) / 1000.0;
    car_.autopilotDrives = !how.byHand;
    PlayerInput input;
    if (how.byHand) {
        input.throttle = how.byHand->throttle;
        input.brake = how.byHand->brake;
        input.steer = how.byHand->steer;
    } else {
        driver.cap = now < reacts_ ? 0.0 : js::min(driver.cap, how.cap);
    }
    car_.drive(seconds, input);
}

bool ComputerDriver::stuck(double seconds) {
    if (retired())
        return false;
    stuck_ = hands_.racing() && std::abs(car_.place().forwards) < 2.0 ? stuck_ + seconds : 0.0;
    if (stuck_ > 3.0) {
        stuck_ = 0.0;
        hands_.stall();
    }
    return hands_.needsMarshals();
}

void ComputerDriver::moved() {
    // On the tyres it had
    const double line = lineHere();
    car_.toPlace(car_.place().s, 0.0, line, true);
    // Settling moved it a little
    if (const double off = line - car_.place().lateral; off != 0.0) {
        const Vector3 right = circuit_.track.sampleAt(car_.place().s).binormal;
        const double size = js::hypot(right.x, right.z);
        car_.shove({.move = {.x = right.x / size * off, .z = right.z / size * off}, .velocity = {}});
    }
    aside_ = 0.0;
    tally_.recoveries++;
    tally_.marshals++;
    learning_.interrupt();
    hands_.moved();
}

void ComputerDriver::judge(double seconds, double now) {
    if (removed_)
        return;
    const CarPlace& at = car_.place();
    if (car_.wallImpacts() != wallHits_) {
        wallHits_ = car_.wallImpacts();
        const WallImpact& hit = car_.lastImpact();
        if (hit.speed >= DriverHands::kWallKnock)
            hands_.knock(handled());
        damage_.hit({.left = hit.place.x, .forward = hit.place.z, .speed = hit.speed});
    }
    if (!damage_.pristine()) {
        car_.vehicle().damage = damage_.effects();
        if ((damage_.out() || damage_.overall() >= kWrecked) && !retired()) {
            retiredAt_ = now;
            hands_.retire();
        }
        if (retired() && now - *retiredAt_ > kTakenAway && std::abs(at.forwards) < 1.0) {
            removed_ = true;
            return;
        }
    }

    // Put elsewhere: not driven there
    if (std::abs(wrapHalf(at.s - clock_.lastPlace(), circuit_.track.length())) >
        js::max(15.0, std::abs(at.forwards) * seconds * 3.0 + 5.0)) {
        tally_.recoveries++;
        learning_.interrupt();
    }
    double slip = 0.0;
    double locked = std::numeric_limits<double>::infinity();
    for (const VehicleWheel& wheel : car_.vehicle().state().wheels) {
        slip = js::max(slip, wheel.slip);
        locked = js::min(locked, wheel.slipRatio);
    }
    const double aim = car_.autopilot().target(car_.vehicle(), circuit_.track.sampleAt(at.s));
    learning_.watch({.s = at.s,
                     .offRoad = at.offTrack,
                     .away = std::abs(at.lateral - aim),
                     .slip = slip,
                     .locked = car_.vehicle().lastInput().brake > 0.2 && locked < -0.2,
                     .aside = aside_});
    if (clock_.update(at.s, now))
        newLap();
}

DriverField::DriverField(const Track& track) : circuit_(track), together_(track) {}

ComputerDriver& DriverField::add(DrivenCar& car, const DriverProfile& profile, double skill) {
    return *drivers_.emplace_back(std::make_unique<ComputerDriver>(car, circuit_, profile, skill));
}

void DriverField::start(std::uint32_t seed, bool standing, DamageLevel damage, Weather* weather) {
    now_ = 0.0;
    races_++;
    for (const auto& driver : drivers_)
        driver->ready(seed, races_, standing, damage);
    if (weather != nullptr)
        for (const CompoundSlot called = calledFor(weather->lineWater()); const auto& driver : drivers_)
            driver->feel(*weather, called, 0.0);
    // On the tyres for it
    for (const auto& driver : drivers_)
        driver->newLap();
}

bool DriverField::clearBehind(const DrivenCar& car) const {
    const CarPlace& me = car.place();
    for (const DrivenCar* other : cars_) {
        if (other == nullptr || other == &car)
            continue;
        const CarPlace& it = other->place();
        const double ahead = wrapHalf(it.s - me.s, circuit_.track.length());
        // Not one that stands close by, or two that wait for each other never go
        if (std::abs(ahead) < kCarLength && std::abs(it.lateral - me.lateral) < 3.0 &&
            std::abs(it.forwards) > 3.0)
            return false;
        if (ahead < 0.0 && it.forwards > 3.0 && -ahead < js::max(40.0, it.forwards * 3.5))
            return false;
    }
    return true;
}

void DriverField::drive(double seconds, Weather* weather, DrivenCar* player) {
    now_ += seconds;
    cars_.assign(1, player);
    for (const auto& driver : drivers_)
        cars_.push_back(driver->removed() ? nullptr : &driver->car());

    if (weather != nullptr)
        for (const CompoundSlot called = calledFor(weather->lineWater()); const auto& driver : drivers_)
            if (!driver->removed())
                driver->feel(*weather, called, seconds);
    together_.stirAir(cars_);
    for (const auto& driver : drivers_)
        if (!driver->removed())
            driver->plan(weather, seconds);
    for (const auto& driver : drivers_)
        if (!driver->removed())
            driver->drive(seconds, now_, clearBehind(driver->car()));
    together_.part(cars_, now_);
    for (const auto& driver : drivers_)
        if (!driver->removed() && driver->stuck(seconds) && clearBehind(driver->car()))
            driver->moved();
    for (const auto& driver : drivers_)
        driver->judge(seconds, now_);
}

} // namespace lcd
