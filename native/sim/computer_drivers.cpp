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
#include <numbers>
#include <utility>

namespace lcd {

namespace {

const std::array kDrivers{
    DriverProfile{"KIG", 0xff8000, 0.975, 0.2, 0.05},  DriverProfile{"MUS", 0xee1a10, 0.968, 0.5, -0.05},
    DriverProfile{"NYA", 0x27f4d2, 0.961, -0.3, 0.08}, DriverProfile{"RUB", 0x636af4, 0.954, 0.3, -0.03},
    DriverProfile{"HUY", 0xb6babd, 0.947, -0.5, 0.0},  DriverProfile{"GIS", 0x109e75, 0.951, 0.6, -0.06},
    DriverProfile{"KAR", 0xff87bc, 0.944, 0.1, 0.04},  DriverProfile{"NYU", 0x38a6ff, 0.958, -0.1, 0.02},
    DriverProfile{"BUT", 0xe2bc42, 0.94, 0.4, -0.02},  DriverProfile{"RUH", 0xeef2f6, 0.936, -0.4, 0.06},
    DriverProfile{"KIB", 0xdc4468, 0.947, 0.8, -0.08},
};

/// The spread that `SkillLevel::mistakes` is for
constexpr double kUsualSpread = 0.15;
/// Nobody goes faster than this share of the car's limits
constexpr double kMostPace = 1.035;
/// Between places in the table of corners (m)
constexpr double kCornerGrid = 5.0;

/// From its line, at the start (m)
constexpr double kMostAside = 6.0;
/// As near to the road's edge as an error under pressure takes it (m)
constexpr double kSlipEdge = 0.55;
/// Between two errors (s)
constexpr double kCalm = 14.0;

// What another car's touch has to do to startle a driver: turn the car (rad/s), push it sideways, or hit it
// so hard (m/s). Twice that is a strong one
constexpr double kKnockTurn = 0.18;
constexpr double kKnockSideways = 0.9;
constexpr double kKnock = 3.0;
constexpr double kStrongKnock = 4.0;
// How much an accident adds to everybody's care: a car lost, one in a wall, and two that touch, harder than
// some speeds (m/s)
constexpr double kHotLoss = 1.0;
constexpr double kHotWall = 0.6;
constexpr double kHotTouch = 0.3;
constexpr double kHotCrash = 0.75;
constexpr double kTouches = 1.5;
constexpr double kCrashes = 3.5;
/// Slower ones break nothing (m/s)
constexpr double kBreaks = 1.0;
/// The same of the player's car in a room, as between two players
constexpr double kBreaksInRoom = 2.0;
/// Brakes that others count on in a car that nobody has measured (m/s²)
constexpr double kUsualBraking = 12.0;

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

struct HeadedCar {
    /// In the world, and against the road (rad)
    double heading = 0.0;
    double askew = 0.0;
};
HeadedCar headedOf(const DrivenCar& car, const Track& track) {
    const Vector3 road = track.sampleAt(car.place().s).tangent;
    const Quaternion& q = car.vehicle().state().orientation;
    const double heading = js::atan2(2.0 * (q.x * q.z + q.w * q.y), 1.0 - 2.0 * (q.x * q.x + q.y * q.y));
    const double off = heading - js::atan2(road.x, road.z);
    return {.heading = heading, .askew = js::atan2(js::sin(off), js::cos(off))};
}

/// From one place to another, no farther than so much
double nearer(double from, double to, double most) {
    return from + js::max(-most, js::min(most, to - from));
}

RoadCar seenOf(const DrivenCar& car, const Track& track) {
    const CarPlace& at = car.place();
    const VehicleState& state = car.vehicle().state();
    const Vector3 right = track.sampleAt(at.s).binormal;
    const HeadedCar headed = headedOf(car, track);
    return {.there = true,
            .s = at.s,
            .lateral = at.lateral,
            .speed = at.forwards,
            .across = (state.velocity.x * right.x + state.velocity.z * right.z) /
                      orElse(js::hypot(right.x, right.z), 1.0),
            // As the web's cars state it, in g
            .gaining = car.gaining() / kGravity * kGravity,
            .heading = headed.heading,
            .askew = headed.askew,
            .throttle = car.vehicle().lastInput().throttle,
            .brake = car.vehicle().lastInput().brake,
            .inPits = at.pit.has_value(),
            .line = drivenLine(car.vehicle().car())};
}

double brakesOf(const DrivenCar& car, const RaceClass& race) {
    const std::optional<MeasuredLimits>& limits = car.vehicle().car().autopilot.paceLimits;
    if (race.sameForAll)
        return race.braking;
    return limits ? hardestBraking(*limits, js::max(15.0, car.place().forwards)) : kUsualBraking;
}

} // namespace

std::span<const DriverProfile> driverProfiles() {
    return kDrivers;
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
    // Until it first drives
    car_.autopilot().pace = profile_.pace;
    setSkill(skill);
}

double paceAtSkill(const DriverProfile& profile, double skill) {
    const SkillLevel level = skillLevel(clamp(skill, 0.0, 100.0));
    return js::min(kMostPace, (1.0 - (1.0 - profile.pace) * level.field) * level.pace);
}

void ComputerDriver::setSkill(double skill) {
    skill_ = clamp(skill, 0.0, 100.0);
    level_ = skillLevel(skill_);
    car_.autopilot().skill = skill_;
    basePace_ = paceAtSkill(profile_, skill_);
    pace_ = basePace_;
    retune();
}

void ComputerDriver::setClass(const RaceClass& to) {
    if (class_ == &to)
        return;
    class_ = &to;
    retune();
}

double ComputerDriver::lineHere() const {
    return lineOffset(circuit_.track.sampleAt(car_.place().s), drivenLine(car_.vehicle().car()));
}

void ComputerDriver::ready(std::uint32_t seed, int race, bool standing, DamageLevel damage, RaceStops* stops,
                           std::size_t box) {
    Autopilot& driver = car_.autopilot();
    driver.cap = std::numeric_limits<double>::infinity();
    car_.batteryUse.reset();
    const std::uint32_t own = seedOf(profile_.code);
    dice_ = Dice(seed ^ own);
    late_.assign(circuit_.corners.size(), 0.0F);
    mistakeAt_.reset();
    mistake_ = Mistake::MissedApex;
    tally_ = {};
    careful = 0.0;
    learning_ = SectionLearning(circuit_.corners, circuit_.track.length());
    damageDice_ = Dice((seed + static_cast<std::uint32_t>(race) * 0x9e37u) ^ own ^ 0x5bd1e995u);
    damage_.level = damage;
    // Its tyres remember their heat
    car_.vehicle().racing = true;
    damage_.repair();
    car_.vehicle().damage = {};
    retiredAt_.reset();
    removed_ = false;
    race_ = stops;
    stops_ = {};
    stops_.box = box;
    stops_.used.start(car_.compound());
    if (race_ != nullptr && !race_->plannedLast)
        planStops();
    wallHits_ = car_.wallImpacts();
    hands_.become(skill_, dice_());
    hands_.reset();
    const double chance = dice_();
    const double reacts = launchReaction(skill_, chance, dice_());
    reacts_ = standing ? reacts : 0.0;
    rolling_.reset();
    slip_.reset();
    calmUntil_ = 0.0;
    touched_ = false;
    // From where it stands, rather than across the others to the line
    aside_ = clamp(car_.place().lateral - lineHere(), -kMostAside, kMostAside);
    driver.offset = aside_;
    stuck_ = 0.0;
    clock_.start(car_.place().s);
}

void ComputerDriver::planStops() {
    stops_.planned = plannedStops(race_->expected, race_->required, dice_);
}

void ComputerDriver::newLap() {
    const double spread = 1.0 - clamp(class_->steadiness + profile_.steadiness, 0.0, 1.0);
    pace_ = basePace_ * (1.0 + clamp(dice_.around() * level_.lapSpread * spread, -0.03, 0.03));
    for (float& late : late_)
        late = static_cast<float>(js::max(0.0, dice_.around() * level_.brakeSpread * spread));
    // None once its race is over
    const bool mistake = !clock_.finishedAt() && dice_() < level_.mistakes * (spread / kUsualSpread);
    mistakeAt_.reset();
    if (mistake && !circuit_.corners.empty()) {
        mistakeAt_ =
            static_cast<std::size_t>(std::floor(dice_() * static_cast<double>(circuit_.corners.size())));
        const double kind = dice_();
        mistake_ = kind < 0.35 ? Mistake::Lockup : kind < 0.75 ? Mistake::MissedApex : Mistake::ExitSnap;
        tally_.mistakes++;
    }
    retune();
    planStop();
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
    car_.autopilot().speeds = targetSpeeds(own.speeds(), circuit_.track, change, braking_, class_->crests);
}

void ComputerDriver::feel(Weather& weather, std::optional<CompoundSlot> called, double seconds) {
    const double speed = std::abs(car_.place().forwards);
    if (speed > kRolling)
        weather.sweep(car_.place().s, car_.place().lateral - lineHere(), speed, seconds);
    car_.layRubber(weather, seconds);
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
    // It stops for them
    if (!atOnce && race_ != nullptr && !clock_.finishedAt()) {
        call.wanted = now;
        call.waited = 0.0;
        return;
    }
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

double paceIn(const Weather& weather, const DrivenCar& car, const Track& track) {
    const CompoundSlot compound = car.compound();
    if (!(weather.water() > 0.0) && !forRain(compound))
        return 1.0;
    const CarPlace& at = car.place();
    const double water = weather.waterAt(at.s, at.lateral, lineOffset(track.sampleAt(at.s), RacingLine::F1));
    const WetTraits tyre = usualTraits(compound);
    const double severity = car.vehicle().realism.wet;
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
    const double laps = clock_.laps() - stops_.since + clamp(car_.place().s / length, 0.0, 1.0);
    const double grip = tyreGrip();
    if (laps >= kWarmLaps || grip >= kWarmGrip)
        return 1.0;
    const double left = js::max(0.0, js::min(1.0, 1.0 - js::max(0.0, laps) / kWarmLaps));
    const double less = js::min(js::max(0.0, js::min(0.5, 1.0 - grip)), 0.14 * left);
    return std::sqrt(js::round(js::max(0.5, 1.0 - less) * 100.0) / 100.0);
}

/// The share of its grip that damage has left a car
static double gripLeft(const CarDamage& damage) {
    if (damage.pristine())
        return 1.0;
    const std::array<double, 4> grip = damage.effects().grip;
    // The outer wheel of the weaker axle holds the car
    const auto axle = [&grip](std::size_t left) {
        return 0.7 * js::min(grip[left], grip[left + 1]) + 0.3 * js::max(grip[left], grip[left + 1]);
    };
    return js::min(js::min(1.0 - 0.35 * damage.overall(), axle(0)), axle(2));
}

RoadCar ComputerDriver::seen() const {
    RoadCar out = seenOf(car_, circuit_.track);
    out.distance = clock_.distance();
    out.driven = clock_.distance() - clock_.startedAt();
    out.laps = clock_.laps();
    out.pace = pace_;
    out.retired = retired();
    out.finished = clock_.finishedAt().has_value();
    out.lost = hands_.lost();
    out.grip = gripLeft(damage_);
    if (const std::optional<HybridData>& hybrid = car_.vehicle().car().hybrid)
        out.charge = car_.vehicle().state().drive.battery / hybrid->capacity;
    out.racing = hands_.racing();
    out.aside = aside_;
    out.goal = goal_;
    out.rate = rate_;
    return out;
}

RoadDriver ComputerDriver::mind(const Weather* weather) const {
    return {.skill = skill_,
            .aggression = clamp(profile_.aggression + boldness, -1.0, 1.0),
            .caution = level_.caution,
            .careful = careful,
            .covering = level_.covering,
            .manner = car_.vehicle().car().manner,
            .inWeather = weather != nullptr ? paceIn(*weather, car_, circuit_.track) : 1.0,
            .braking = brakesOf(car_, *class_),
            .lostToTow = car_.vehicle().brakingLostToTow()};
}

void ComputerDriver::follow(const Course& course, double inWeather, double seconds, double now) {
    if (course.mayErr && !slip_ && now >= calmUntil_ && course.nerves.pressure > 0.15) {
        UnderPressure nerves = course.nerves;
        nerves.steadiness = clamp(class_->steadiness + profile_.steadiness, 0.0, 1.0);
        if (class_ == &kFormulaClass || drivenLine(car_.vehicle().car()) == RacingLine::F1)
            nerves.costs = 0.65;
        slip_ = slipUnder(nerves, seconds, now, dice_);
        if (slip_) {
            calmUntil_ = now + kCalm;
            tally_.mistakes++;
        }
    }
    goal_ = course.goal;
    double slipping = 1.0;
    if (slip_) {
        if (const std::optional<Slip::Now> how = slip_->at(now)) {
            slipping = how->pace;
            if (course.alone && how->right != 0.0)
                goal_ = clamp(course.line + course.goal + how->right, -(course.half - kSlipEdge),
                              course.half - kSlipEdge) -
                        course.line;
        } else {
            slip_.reset();
        }
    }
    rate_ = course.rate;
    aside_ = nearer(aside_, goal_, rate_ * seconds);
    // Where the line comes to the road's edge, not over it
    if (hands_.racing())
        aside_ =
            clamp(aside_, js::min(0.0, -course.half - course.line), js::max(0.0, course.half - course.line));
    aside_ = asideForPits(seconds, now).value_or(aside_);

    // Off its line and behind others a corner is tighter
    const double inWake = 1.0 - 0.05 * js::max(0.0, 1.0 - wakeShare_);
    const double cold = inWeather >= 0.999 ? coldPace() : 1.0;
    const double planned = pace_ * inWeather * cold * std::sqrt(gripLeft(damage_));
    const double far = js::max(0.0, std::abs(aside_) - course.reach);
    Autopilot& driver = car_.autopilot();
    driver.offset = aside_;
    car_.batteryUse = course.battery;
    driver.pace = js::min(kMostPace, planned * course.push * course.cutBack) *
                  ((1.0 - 0.012 * std::abs(aside_)) * (1.0 - 0.015 * far)) * inWake * course.lift *
                  course.yields * slipping;
    driver.cap = course.cap;
    driver.steeringGain = 1.0;
    // The car has learnt how fast a corner is
    if (ownVersion_ != driver.line().version())
        retune();
}

void ComputerDriver::formUp(const Course& course, double inWeather, double seconds) {
    goal_ = course.goal;
    rate_ = course.rate;
    aside_ = nearer(aside_, goal_, rate_ * seconds);
    Autopilot& driver = car_.autopilot();
    driver.offset = aside_;
    driver.pace = js::min(0.999, pace_ * inWeather);
    driver.cap = course.cap;
    driver.steeringGain = 1.0;
    if (ownVersion_ != driver.line().version())
        retune();
}

void ComputerDriver::green(double now, double pace, std::size_t grid) {
    // One row after another, and the better the driver the sooner (s)
    constexpr double kRow = 0.045;
    constexpr double kLastRow = 8.0;
    constexpr double kLeast = 0.04;
    constexpr double kUnskilled = 0.14;
    const double row = kRow * js::min(static_cast<double>(grid), kLastRow);
    rolling_ = {.pace = pace,
                .until = now + (row + (kLeast + kUnskilled * (1.0 - skill_ / 100.0)) * dice_())};
}

HandledCar ComputerDriver::handled() const {
    const CarPlace& at = car_.place();
    return {.forwards = at.forwards,
            .sideways = at.sideways,
            .turning = at.turning,
            .roadTurning = at.forwards * circuit_.track.sampleAt(at.s).curvature,
            .heading = headedOf(car_, circuit_.track).askew,
            .lateral = at.lateral,
            .steer = car_.steering(),
            .throttle = car_.vehicle().lastInput().throttle,
            .brake = car_.vehicle().lastInput().brake};
}

void ComputerDriver::noteWake() {
    const Surroundings& around = car_.vehicle().surroundings;
    const VehicleDamage& broken = car_.vehicle().damage;
    // With what damage took off the car's own wings, as in the web version
    const bool whole = broken.frontDownforce == 1.0 && broken.rearDownforce == 1.0 && broken.drag == 1.0;
    const double left = whole ? 0.46 * around.wakeFrontDownforce + 0.54 * around.wakeRearDownforce
                              : 0.5 * (around.wakeFrontDownforce * broken.frontDownforce +
                                       around.wakeRearDownforce * broken.rearDownforce);
    wakeShare_ = js::round(left * 1000.0) / 1000.0;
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
    noteWake();
    car_.autopilotDrives = !how.byHand;
    PlayerInput input;
    if (how.byHand) {
        input.throttle = how.byHand->throttle;
        input.brake = how.byHand->brake;
        input.steer = how.byHand->steer;
    } else {
        driver.cap = now < reacts_ ? 0.0 : js::min(driver.cap, how.cap);
        if (rolling_ && now < rolling_->until)
            driver.cap = js::min(driver.cap, rolling_->pace);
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

std::optional<double> ComputerDriver::touched(const CarTouch::Side& how, double speed,
                                              const ComputerDriver& held) {
    touched_ = true;
    touches_++;
    const auto more = [&how, speed](double times, double hit) {
        return std::abs(how.turned) > times * kKnockTurn || how.sideways > times * kKnockSideways ||
               speed > hit;
    };
    if (more(1.0, kKnock))
        hands_.knock(held.handled(), more(2.0, kStrongKnock));
    if (speed > kBreaks)
        if (const auto broke =
                damage_.hit({.left = how.left, .forward = how.forward, .speed = speed, .wall = false}))
            return broke->severity;
    return std::nullopt;
}

void ComputerDriver::bumped(const CarDamage::Hit& hit) {
    touched_ = true;
    touches_++;
    damage_.hit(hit);
}

void ComputerDriver::goBack(const Fate& was, const std::optional<DrivenCar::Before>& to,
                            std::optional<double> distance, double now) {
    damage_.putBack(was.damage);
    car_.vehicle().damage = damage_.effects();
    retiredAt_ = was.retiredAt;
    removed_ = was.removed;
    if (stops_.run) {
        // On its way out it has stopped; before that it still wants to
        if (stops_.run->phase() != PitRun::Phase::Out)
            stops_.wanted = stops_.run->order;
        stops_.run.reset();
    }
    if (!removed_ && to) {
        car_.goBackTo(*to);
        noteWake();
        hands_.reset();
        stuck_ = 0.0;
        touched_ = false;
        wallHits_ = car_.wallImpacts();
    }
    if (retired())
        hands_.retire();
    clock_.goBack(car_.place().s, now, distance);
    rolling_.reset();
}

void ComputerDriver::moved(double lateral) {
    const double line = lineHere();
    // On the tyres it had
    car_.toPlace(car_.place().s, 0.0, lateral, true);
    // Settling moved it a little
    if (const double off = lateral - car_.place().lateral; off != 0.0) {
        const Vector3 right = circuit_.track.sampleAt(car_.place().s).binormal;
        const double size = js::hypot(right.x, right.z);
        car_.shove({.move = {.x = right.x / size * off, .z = right.z / size * off}, .velocity = {}});
    }
    aside_ = lateral - line;
    tally_.recoveries++;
    tally_.marshals++;
    learning_.interrupt();
    hands_.moved();
}

ComputerDriver::Broken ComputerDriver::judge(double seconds, double now, const LapClock::Finish& finish,
                                             IncidentHeat& heat) {
    Broken out;
    const CarPlace& at = car_.place();
    // (one that is taken away counts to where it stood)
    const auto count = [&] {
        if (clock_.update(at.s, now, finish))
            newLap();
    };
    if (removed_)
        return out;
    if (inPits()) {
        count();
        car_.vehicle().racing = !clock_.finishedAt();
        return out;
    }
    if (car_.wallImpacts() != std::exchange(wallHits_, car_.wallImpacts()) && car_.lastImpact()) {
        const WallImpact& hit = *car_.lastImpact();
        if (hit.speed >= DriverHands::kWallKnock)
            hands_.knock(handled());
        if (const auto broke =
                damage_.hit({.left = hit.place.x, .forward = hit.place.z, .speed = hit.speed})) {
            heat.note(kHotWall);
            out.wall = broke->severity;
        }
    }
    if (!damage_.pristine()) {
        car_.vehicle().damage = damage_.effects();
        if ((damage_.out() || damage_.overall() >= kWrecked) && !retired()) {
            retiredAt_ = now;
            hands_.retire();
            heat.note(kHotLoss);
            out.out = true;
        }
        if (retired() && now - *retiredAt_ > kTakenAway && std::abs(at.forwards) < 1.0) {
            removed_ = true;
            count();
            return out;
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
                     .aside = aside_,
                     .touched = std::exchange(touched_, false)});
    count();
    car_.vehicle().racing = !clock_.finishedAt();
    return out;
}

DriverField::DriverField(const Track& track)
    : circuit_(track), together_(track), plan_(track), playerClock_(track.length()) {}

ComputerDriver& DriverField::add(DrivenCar& car, const DriverProfile& profile, double skill) {
    return *drivers_.emplace_back(std::make_unique<ComputerDriver>(car, circuit_, profile, skill));
}

void DriverField::clear() {
    drivers_.clear();
    cars_.clear();
    guests_.clear();
    player_ = nullptr;
}

void DriverField::setGuest(std::size_t place, const std::optional<Guest>& guest) {
    Placed& it = guests_.at(place);
    if (guest && !it.guest) {
        // (Back) on the road
        it.clock.goBack(guest->seen.s, now_, guest->seen.distance);
        it.pace = guest->car != nullptr ? &paceOf(*guest->car) : &paceOfUnknown();
        plan_.forget(playerPlace() + 1 + place);
    }
    it.guest = guest;
}

const OwnPace& DriverField::paceOfUnknown() {
    const std::string nobodys;
    const auto known = pacesByModel_.find(nobodys);
    if (known != pacesByModel_.end())
        return known->second;
    return pacesByModel_.try_emplace(nobodys, circuit_.track, RacingLine::F1, std::nullopt).first->second;
}

const OwnPace& DriverField::paceOf(const CarData& car) {
    const auto known = pacesByModel_.find(car.model);
    if (known != pacesByModel_.end())
        return known->second;
    return pacesByModel_.try_emplace(car.model, circuit_.track, drivenLine(car), car.autopilot.paceLimits)
        .first->second;
}

void DriverField::start(std::uint32_t seed, bool standing, DamageLevel damage, Weather* weather,
                        DrivenCar* player) {
    now_ = 0.0;
    races_++;
    rolling_.reset();
    grid_.clear();
    heat_ = {};
    player_ = player;
    playerAside_.reset();
    playerHits_.clear();
    incidents_.clear();
    playerWall.reset();
    watch.reset();
    safetyCar_ = {};
    passes_ = {};
    blue_ = {};
    calls_.clear();
    paces_.clear();
    if (stops) {
        stops->calls.reset(seed + static_cast<std::uint32_t>(races_) * 0x9e37u);
        stops->nextLook = 0.0;
    }
    if (player != nullptr || !drivers_.empty())
        class_ = &raceClassOf((player != nullptr ? *player : drivers_.front()->car()).vehicle().car());
    plan_.setClass(*class_);
    for (const auto& driver : drivers_) {
        driver->setClass(*class_);
        driver->ready(seed, races_, standing, damage, stops ? &*stops : nullptr,
                      stops ? boxOf(*stops->lane, paces_.size() + 1, drivers_.size() + (player != nullptr ? 1 : 0))
                            : 0);
        paces_.push_back(&paceOf(driver->car().vehicle().car()));
    }
    if (player != nullptr) {
        paces_.push_back(&paceOf(player->vehicle().car()));
        playerClock_.start(player->place().s);
    }
    guests_.clear();
    if (shared)
        guests_.assign(shared->guests, Placed{.guest = {}, .clock = LapClock(circuit_.track.length())});
    paces_.resize(paces_.size() + guests_.size());
    plan_.start(paces_.size(), !standing);
    fates_.clear();
    // Off the start in its own lane
    for (std::size_t i = 0; i < drivers_.size(); i++)
        plan_.holdLane(i, drivers_[i]->car().place().lateral);
    if (player != nullptr && standing)
        plan_.holdLane(drivers_.size(), player->place().lateral);
    playerRaces = true;
    playerRetired_ = false;
    if (weather != nullptr)
        for (const CompoundSlot called = calledFor(weather->lineWater()); const auto& driver : drivers_)
            driver->feel(*weather, called, 0.0);
    // On the tyres for it
    for (const auto& driver : drivers_)
        driver->newLap();
    if (stops && stops->plannedLast)
        for (const auto& driver : drivers_)
            driver->planStops();
    stirAir();
    remember();
    splits_.start(paces_.size());
    wetFlaps_ = {};
    raceOn_ = true;
    const auto judges = [this](DrivenCar& car, std::size_t number) {
        car.vehicle().flapRules.barred = false;
        if (!car.vehicle().car().aero.flaps)
            return;
        car.vehicle().flapRules.earned = [this, number](const DrsZone&) { return mayOpenFlaps(number); };
        car.raceAids.earns = [this, number] { return mayOpenFlaps(number); };
    };
    for (std::size_t i = 0; i < drivers_.size(); i++)
        judges(drivers_[i]->car(), i);
    // In a room its own race judges it
    if (player != nullptr && !shared)
        judges(*player, drivers_.size());
}

const LapClock& DriverField::clockOf(std::size_t car) const {
    if (car < drivers_.size())
        return drivers_[car]->clock();
    return car == playerPlace() ? playerClock_ : guests_[car - playerPlace() - 1].clock;
}

bool DriverField::racesOn(std::size_t car) const {
    return !clockOf(car).finishedAt() && !(car == playerPlace() && playerRetired_);
}

int DriverField::leaderLaps() const {
    double lead = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < paces_.size(); i++)
        if (isInRace(i))
            lead = js::max(lead, clockOf(i).distance());
    return std::isfinite(lead) ? std::max(0, static_cast<int>(std::floor(lead / circuit_.track.length())))
                               : 0;
}

bool DriverField::isInRace(std::size_t car) const {
    if (car < playerPlace())
        return true;
    return car == playerPlace() ? playerThere() : guests_[car - playerPlace() - 1].guest.has_value();
}

bool DriverField::mayOpenFlaps(std::size_t car) const {
    // Slower than this a gap is counted as if at this speed (m/s)
    constexpr double kSlowest = 5.0;
    if (!racesOn(car))
        return true;
    const DrivenCar& me = car < drivers_.size() ? drivers_[car]->car() : *player_;
    const std::optional<FlapData>& flaps = me.vehicle().car().aero.flaps;
    const bool of2026 = flaps && flaps->onStraights;
    if (!of2026 && wetFlaps_.isShut())
        return false;
    std::vector<CarOnRoad> others;
    for (std::size_t i = 0; i < paces_.size(); i++)
        if (i != car && isInRace(i) && !clockOf(i).finishedAt())
            others.push_back({.car = i, .distance = clockOf(i).distance()});
    const double distance = clockOf(car).distance();
    const std::optional<CarAhead> ahead = carAheadOnRoad(distance, others, circuit_.track.length());
    std::optional<double> gap;
    if (ahead)
        gap = splits_.gap(now_, ahead->car, ahead->passedHere)
                  .value_or(ahead->apart / js::max(kSlowest, me.place().forwards));
    return of2026 ? isNearEnough(gap) : earnsFlaps(gap, leaderLaps());
}

void DriverField::barFlaps(DrivenCar& car, std::size_t number) const {
    if (!car.vehicle().car().aero.flaps)
        return;
    const bool wet = !car.vehicle().car().aero.flaps->onStraights && wetFlaps_.isShut();
    car.raceAids.racing = racesOn(number);
    car.raceAids.shut =
        rolling_ ||
        (raceOn_ && (wet || safetyCar_.isOut() || plan_.yellows().at(car.place().s, number) != Yellow::None));
    car.vehicle().flapRules.barred = car.raceAids.racing && car.raceAids.shut;
}

void DriverField::barFlaps(const Weather* weather) {
    using Call = WetLockout::Call;
    // Only said where it concerns the player
    if (raceOn_ && !rolling_ && !shared && player_ != nullptr && player_->vehicle().car().aero.flaps &&
        !player_->vehicle().car().aero.flaps->onStraights) {
        const std::optional<Call> call =
            wetFlaps_.update(dryForFlaps(weather != nullptr ? wetness(weather->water()) : 0.0), leaderLaps());
        if (call)
            calls_.push_back({.kind = *call == Call::Free ? RaceCall::Kind::Green : RaceCall::Kind::Note,
                              .car = playerPlace(),
                              .limit = WetLockout::kLaps,
                              .note = *call == Call::Shut   ? RaceCall::Note::FlapsShut
                                      : *call == Call::Soon ? RaceCall::Note::FlapsSoon
                                                            : RaceCall::Note::FlapsFree});
    }
    for (std::size_t i = 0; i < drivers_.size(); i++)
        barFlaps(drivers_[i]->car(), i);
}

void DriverField::roll(double pace, std::vector<std::size_t> grid) {
    rolling_ = pace;
    grid_ = std::move(grid);
    plan_.roll(rolling_);
}

void DriverField::stopRolling() {
    rolling_.reset();
    plan_.roll({});
}

void DriverField::green(double now, bool atOnce) {
    if (!rolling_)
        return;
    plan_.roll({});
    plan_.green(now);
    for (std::size_t i = 0; i < drivers_.size(); i++) {
        if (atOnce) {
            plan_.freeLane(i);
            continue;
        }
        plan_.holdLane(i, drivers_[i]->car().place().lateral);
        drivers_[i]->green(now, *rolling_, grid_[i]);
    }
    rolling_.reset();
}

void DriverField::remember() {
    // As long as a replay is (s)
    constexpr double kLongest = 1260.0;
    Fates now{.at = now_,
              .drivers = {},
              .player = playerDamage != nullptr ? playerDamage->parts() : CarDamage::Parts{}};
    for (const auto& driver : drivers_)
        now.drivers.push_back(driver->fate());
    if (!fates_.empty() && fates_.back().drivers == now.drivers && fates_.back().player == now.player)
        return;
    fates_.push_back(std::move(now));
    while (fates_.size() > 2 && fates_[1].at < now_ - kLongest)
        fates_.pop_front();
}

void DriverField::goBack(double seconds, std::span<const std::optional<Before>> cars) {
    now_ = js::max(0.0, now_ - js::max(0.0, seconds));
    passes_.goBack(js::max(0.0, seconds));
    if (stops) {
        stops->calls.goBack(now_);
        stops->nextLook = now_;
    }
    blue_.clear();
    safetyCar_ = {};
    splits_.start(paces_.size());
    while (fates_.size() > 1 && fates_.back().at > now_)
        fates_.pop_back();
    const auto before = [&](std::size_t i) { return i < cars.size() ? cars[i] : std::nullopt; };
    for (std::size_t i = 0; i < drivers_.size(); i++) {
        const std::optional<Before> to = before(i);
        drivers_[i]->goBack(fates_.empty() ? drivers_[i]->fate() : fates_.back().drivers[i],
                            to ? std::optional(to->place) : std::nullopt, to ? to->distance : std::nullopt,
                            now_);
        if (to)
            plan_.forget(i);
    }
    plan_.forgetSlow();
    playerHits_.clear();
    incidents_.clear();
    playerWall.reset();
    if (player_ == nullptr)
        return;
    if (playerDamage != nullptr && !fates_.empty())
        playerDamage->putBack(fates_.back().player);
    const std::optional<Before> me = before(drivers_.size());
    playerClock_.spoil();
    playerClock_.goBack(player_->place().s, now_, me ? me->distance : std::nullopt);
}

void DriverField::stirAir() {
    cars_.clear();
    for (const auto& driver : drivers_)
        cars_.push_back(driver->removed() ? nullptr : &driver->car());
    if (player_ != nullptr)
        cars_.push_back(playerThere() ? player_ : nullptr);
    std::vector<WakeCar> more;
    for (const Placed& guest : guests_)
        if (guest.guest)
            more.push_back(guest.guest->air);
    together_.stirAir(cars_, more);
}

std::vector<std::optional<DriverField::Seen>> DriverField::everybody() const {
    std::vector<std::optional<Seen>> out;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        std::optional<Seen>& seen = out.emplace_back();
        if (cars_[i] == nullptr || !onRoad(i))
            continue;
        const CarPlace& at = cars_[i]->place();
        seen = {.s = at.s, .lateral = at.lateral, .forwards = at.forwards};
    }
    for (const Placed& guest : guests_)
        out.push_back(guest.guest ? std::optional(Seen{.s = guest.guest->seen.s,
                                                       .lateral = guest.guest->seen.lateral,
                                                       .forwards = guest.guest->seen.speed})
                                  : std::nullopt);
    return out;
}

bool DriverField::clearBehind(const DrivenCar& car) const {
    const CarPlace& me = car.place();
    const std::vector<std::optional<Seen>> all = everybody();
    for (std::size_t i = 0; i < all.size(); i++) {
        if (!all[i] || (i < cars_.size() && cars_[i] == &car))
            continue;
        const Seen& it = *all[i];
        const double ahead = wrapHalf(it.s - me.s, circuit_.track.length());
        // Not one that stands close by, or two that wait for each other never go
        if (std::abs(ahead) < kRacerLength && std::abs(it.lateral - me.lateral) < 3.0 &&
            std::abs(it.forwards) > 3.0)
            return false;
        if (ahead < 0.0 && it.forwards > 3.0 && -ahead < js::max(40.0, it.forwards * 3.5))
            return false;
    }
    return true;
}

bool DriverField::onRoad(std::size_t car) const {
    return car >= drivers_.size() || (!drivers_[car]->removed() && !drivers_[car]->inPits());
}

bool DriverField::pitExitClear(const DrivenCar& car) const {
    // Up to so far behind, faster than this (m, m/s)
    constexpr double kBehind = 140.0;
    constexpr double kMoves = 8.0;
    const std::vector<std::optional<Seen>> all = everybody();
    for (std::size_t i = 0; i < all.size(); i++) {
        if (!all[i] || (i < cars_.size() && cars_[i] == &car) ||
            (i < drivers_.size() ? drivers_[i]->retired() : i == playerPlace() && playerRetired_))
            continue;
        const Seen& it = *all[i];
        if (wrap(stops->lane->rejoinTrackS - it.s, circuit_.track.length()) < kBehind && it.forwards > kMoves)
            return false;
    }
    return true;
}

void DriverField::lookAtWeather(const Weather* weather) {
    constexpr double kEvery = 0.25;
    if (!stops || now_ < stops->nextLook)
        return;
    stops->nextLook = now_ + kEvery;
    for (std::size_t rank = 0; rank < order.size(); rank++)
        if (order[rank] < drivers_.size())
            drivers_[order[rank]]->hearWeather(weather != nullptr ? weather->lineWater() : 0.0, rank, now_);
}

double DriverField::lapSeconds() {
    constexpr double kEvery = 10.0;
    constexpr double kSlowest = 5.0;
    // Nobody drives like that
    constexpr double kAllowance = 1.04;
    const double length = circuit_.track.length();
    const OwnPace& pace = paceOf(drivers_.front()->car().vehicle().car());
    double seconds = 0.0;
    for (double s = 0.0; s < length; s += kEvery)
        seconds += js::min(kEvery, length - s) / js::max(kSlowest, pace.at(s));
    return seconds * kAllowance;
}

void DriverField::lookAtRoad() {
    std::vector<RoadCar>& road = plan_.cars();
    for (std::size_t i = 0; i < drivers_.size(); i++) {
        road[i] = onRoad(i) ? drivers_[i]->seen() : RoadCar{};
        road[i].own = paces_[i];
        road[i].grid = i < grid_.size() ? grid_[i] : 0;
        road[i].owed = passes_.owes(i);
    }
    for (std::size_t i = 0; i < guests_.size(); i++) {
        const std::size_t place = playerPlace() + 1 + i;
        const Placed& guest = guests_[i];
        road[place] = guest.guest ? guest.guest->seen : RoadCar{};
        road[place].player = true;
        road[place].own = guest.pace;
        road[place].distance = guest.clock.distance();
        road[place].driven = guest.clock.distance() - guest.clock.startedAt();
        road[place].laps = guest.clock.laps();
        road[place].finished = guest.clock.finishedAt().has_value();
    }
    if (player_ == nullptr)
        return;
    const std::size_t me = playerPlace();
    RoadCar& player = road[me] = playerThere() ? seenOf(*player_, circuit_.track) : RoadCar{};
    player.player = true;
    player.grid = grid_.empty() ? 0 : grid_[me];
    player.own = paces_[me];
    player.distance = playerClock_.distance();
    player.driven = playerClock_.distance() - playerClock_.startedAt();
    player.laps = playerClock_.laps();
    player.retired = playerRetired_;
    player.finished = playerClock_.finishedAt().has_value();
    player.aside = playerAside_.value_or(0.0);
    player.grip = playerDamage != nullptr ? gripLeft(*playerDamage) : 1.0;
}

void DriverField::raiseFlags(double seconds, const Watch& with) {
    constexpr double kPenalty = 5.0;
    plan_.raiseYellows(seconds, now_);
    SafetyCar::Moment moment{
        .seconds = seconds, .now = now_, .racing = with.racing && !rolling_, .closing = with.closing};
    for (const YellowZones::Zone& zone : plan_.yellows().zones()) {
        moment.wreck = moment.wreck || plan_.cars()[zone.car].retired;
        moment.doubleYellow = moment.doubleYellow || zone.isDouble;
    }
    if (player_ != nullptr) {
        moment.speed = player_->place().forwards;
        moment.own = paces_[playerPlace()]->at(player_->place().s) * 3.6;
        moment.judged = !playerRetired_ && !playerClock_.finishedAt() && !player_->autopilotDrives;
    }
    using Kind = RaceCall::Kind;
    using Flag = RaceCall::Flag;
    for (const SafetyCar::Call call : safetyCar_.update(moment, with.dice)) {
        RaceCall& out = calls_.emplace_back(RaceCall{.car = drivers_.size(), .flag = Flag::SafetyCar});
        switch (call) {
        case SafetyCar::Call::Out:
            out.kind = Kind::Flag;
            break;
        case SafetyCar::Call::Ending:
            out.kind = Kind::Flag;
            out.flag = Flag::SafetyCarEnding;
            break;
        case SafetyCar::Call::In:
            out.kind = Kind::Green;
            break;
        case SafetyCar::Call::TooFast:
        case SafetyCar::Call::TooFastAtEnd:
            out.kind = Kind::Penalty;
            out.why = call == SafetyCar::Call::TooFast ? RaceFault::TooFast : RaceFault::TooFastAtEnd;
            out.seconds = kPenalty;
            break;
        }
    }
    // Not so far behind it that something may be wrong (s)
    constexpr double kObeys = 2.0;
    const std::optional<SafetyCar::Shown> shown = safetyCar_.shown();
    const bool directors = shared && shared->safetyCar;
    plan_.hold(shown || directors, (shown ? shown->spare < kObeys : directors) && player_ != nullptr &&
                                       !player_->autopilotDrives && !passes_.owesAny());
    plan_.findSlow(seconds, now_);
}

Yellow DriverField::playerYellow() const {
    return player_ != nullptr ? plan_.yellows().at(player_->place().s, drivers_.size()) : Yellow::None;
}

std::optional<BlueFlags::Shown> DriverField::playerBlue() const {
    if (player_ == nullptr || blue_.shown())
        return blue_.shown();
    // Not judged now, but the flag is out all the same
    const double length = circuit_.track.length();
    for (std::size_t i = 0; i < drivers_.size(); i++) {
        const ComputerDriver& driver = *drivers_[i];
        const CarPlace& at = driver.car().place();
        if (!driver.retired() && !driver.clock().finishedAt() &&
            driver.clock().distance() - playerClock_.distance() >= 0.5 * length &&
            BlueFlags::shows(wrap(player_->place().s - at.s, length), at.forwards))
            return BlueFlags::Shown{.car = i};
    }
    return std::nullopt;
}

std::vector<RaceCall> DriverField::judgePlayer(double seconds, bool racing) {
    using Kind = RaceCall::Kind;
    std::vector<RaceCall> calls;
    if (rolling_)
        blue_.clear();
    if (rolling_ || player_ == nullptr)
        return calls;
    const std::size_t me = drivers_.size();
    const double length = circuit_.track.length();
    const double mine = playerClock_.distance();
    const bool judged = racing && !player_->autopilotDrives;
    const bool held = safetyCar_.isOut();
    const Yellow flag = held ? Yellow::Double : racing ? playerYellow() : Yellow::None;
    lookAtRoad();
    const std::vector<RoadCar>& road = plan_.cars();
    const auto gone = [&](std::size_t i) { return !road[i].there || road[i].retired || road[i].finished; };

    // Who may be passed only matters under a flag
    const bool quiet = flag == Yellow::None && !passes_.owesAny();
    std::vector<YellowPasses::Rival> rivals;
    for (std::size_t i = 0; i < me; i++) {
        YellowPasses::Rival& rival =
            rivals.emplace_back(YellowPasses::Rival{.car = i, .distance = drivers_[i]->clock().distance()});
        if (quiet)
            continue;
        rival.gone = gone(i);
        rival.free = rival.gone || plan_.isOff(road[i]) || std::abs(road[i].askew) > std::numbers::pi / 2.0 ||
                     plan_.standsInWay(i, now_) || plan_.isSlow(i) || road[me].inPits || road[i].inPits;
    }
    for (const YellowPasses::Call& call : passes_.update(seconds, mine, rivals, flag, judged)) {
        using Is = YellowPasses::Call::Kind;
        calls.push_back({.kind = call.kind == Is::GiveBack   ? Kind::Investigation
                                 : call.kind == Is::Returned ? Kind::NoAction
                                                             : Kind::Penalty,
                         .car = me,
                         .other = call.car,
                         .why = RaceFault::Passed,
                         .flag = call.kind == Is::Returned ? RaceCall::Flag::None
                                 : held          ? RaceCall::Flag::SafetyCar
                                 : call.isDouble ? RaceCall::Flag::DoubleYellow
                                                 : RaceCall::Flag::Yellow,
                         .seconds = call.seconds});
    }

    if (!judged || held) {
        blue_.clear();
        return calls;
    }
    std::vector<BlueFlags::Lapper> lappers;
    for (std::size_t i = 0; i < me; i++)
        if (drivers_[i]->clock().distance() - mine >= 0.5 * length && !gone(i) && !plan_.isOff(road[i]) &&
            !plan_.standsInWay(i, now_))
            lappers.push_back({.car = i,
                               .behind = wrap(road[me].s - road[i].s, length),
                               .speed = js::max(0.0, road[i].speed)});
    for (const BlueFlags::Call& call : blue_.update(seconds, lappers))
        calls.push_back({.kind = call.seconds > 0.0 ? Kind::Penalty : Kind::Warning,
                         .car = me,
                         .other = call.car,
                         .why = RaceFault::BlueFlag,
                         .seconds = call.seconds});
    return calls;
}

void DriverField::guidePlayer(const Weather* weather, double seconds) {
    const double inWeather = weather != nullptr ? paceIn(*weather, *player_, circuit_.track) : 1.0;
    const RoadDriver mind{.aggression = playerBoldness,
                          .caution = drivers_.empty() ? 0.0 : drivers_.front()->skillCaution(),
                          .manner = player_->vehicle().car().manner,
                          .inWeather = inWeather,
                          .braking = brakesOf(*player_, *class_),
                          .lostToTow = player_->vehicle().brakingLostToTow(),
                          .forPlayer = true};
    const std::size_t place = drivers_.size();
    const Course course = plan_.plan(place, mind, heat_.caution());
    const double aside =
        clamp(nearer(*playerAside_, course.goal, course.rate * seconds),
              js::min(0.0, -course.half - course.line), js::max(0.0, course.half - course.line));
    playerAside_ = aside;
    plan_.moves(place, aside, course.goal, course.rate);
    Autopilot& driver = player_->autopilot();
    driver.offset = aside;
    driver.cap = course.cap;
    // Its pace is the player's own choice
    if (const double lift = course.lift * course.yields; lift < 1.0)
        driver.cap = js::min(driver.cap, circuit_.track.sampleAt(player_->place().s).plannedSpeed / 3.6 *
                                             clamp(driver.pace, 0.3, 1.1) * lift);
}

void DriverField::keepPlayerOff(double seconds) {
    // Back to its line, slower the nearer it is (s, m)
    constexpr double kEases = 0.25;
    constexpr double kThere = 0.05;
    // Cars so far ahead and to the side are in its way (m)
    constexpr double kLooks = 80.0;
    constexpr double kWay = kRacerWidth + 0.55;
    double& aside = *playerAside_;
    aside = std::abs(aside) < kThere ? 0.0 : aside * js::exp(-seconds / kEases);
    Autopilot& driver = player_->autopilot();
    driver.offset = aside;
    driver.cap = rolling_.value_or(std::numeric_limits<double>::infinity());
    const RoadCar& me = plan_.cars()[playerPlace()];
    const double goal = lineOffset(circuit_.track.sampleAt(me.s), me.line) + aside;
    for (const RoadCar& other : plan_.cars()) {
        const double ahead = wrapHalf(other.s - me.s, circuit_.track.length());
        if (&other == &me || !other.there || ahead <= 0.0 || ahead >= kLooks)
            continue;
        const double now = other.lateral - me.lateral;
        const double then = other.lateral - goal;
        const bool crossed = now * then <= 0.0 && std::abs(goal - me.lateral) > 0.25;
        if (std::abs(now) >= kWay && std::abs(then) >= kWay && !crossed)
            continue;
        const double gap = ahead - kRacerLength;
        driver.cap = js::min(driver.cap, gap <= 2.0 ? js::max(0.0, other.speed - 1.0)
                                                    : followingSpeed(other.speed, other.gaining, gap, {}));
    }
}

bool DriverField::flagIsOut() const {
    return (shared ? shared->flag : playerClock_.finishedAt().has_value()) ||
           std::ranges::any_of(drivers_,
                               [](const auto& driver) { return driver->clock().finishedAt().has_value(); });
}

void DriverField::retirePlayer(bool crashed) {
    playerRetired_ = true;
    if (crashed)
        heat_.note(kHotLoss);
}

void DriverField::hold() {
    if (player_ == nullptr || !player_->autopilotDrives) {
        playerAside_.reset();
        return;
    }
    const CarPlace& at = player_->place();
    // Of its place on the grid, not of the car, which moves a little as it settles
    const double lane = plan_.lane(drivers_.size()).value_or(at.lateral);
    playerAside_ =
        clamp(lane - lineOffset(circuit_.track.sampleAt(at.s), drivenLine(player_->vehicle().car())),
              -kMostAside, kMostAside);
    player_->autopilot().offset = *playerAside_;
    player_->autopilot().cap = 0.0;
}

void DriverField::touch(const CarTouch& touch) {
    for (std::size_t side = 0; side < 2; side++) {
        const CarTouch::Side& how = touch.sides[side];
        // As in the web, where one place keeps what both hold: the second's
        const std::size_t second = touch.cars[1];
        std::optional<double> broke;
        const std::size_t car = touch.cars[side];
        if (car < drivers_.size()) {
            broke =
                drivers_[car]->touched(how, touch.speed, *drivers_[second < drivers_.size() ? second : car]);
        } else if (touch.speed > (shared ? kBreaksInRoom : kBreaks)) {
            const CarDamage::Hit& hit = playerHits_.emplace_back(CarDamage::Hit{
                .left = how.left, .forward = how.forward, .speed = touch.speed, .wall = false});
            if (playerDamage != nullptr)
                if (const auto report = playerDamage->hit(hit))
                    broke = report->severity;
        }
        if (broke)
            incidents_.push_back({.kind = Incident::Kind::Damage, .car = car, .severity = *broke});
    }
    incidents_.push_back(contactIncident(touch));
    if (touch.speed >= kTouches)
        heat_.note(touch.speed >= kCrashes ? kHotCrash : kHotTouch);
}

void DriverField::drive(double seconds, Weather* weather, double laps) {
    now_ = shared ? js::max(now_, shared->now) : now_ + seconds;
    playerHits_.clear();
    incidents_.clear();
    calls_.clear();
    if (weather != nullptr)
        for (const Placed& guest : guests_)
            if (guest.guest && guest.guest->air.speed > kRolling) {
                const WakeCar& at = guest.guest->air;
                weather->sweep(at.s, at.lateral - lineOffset(circuit_.track.sampleAt(at.s), RacingLine::F1),
                               at.speed, seconds);
            }
    if (weather != nullptr)
        // Also one that was taken away: it may come back (`goBack`), but not in a room
        for (const CompoundSlot called = calledFor(weather->lineWater()); const auto& driver : drivers_)
            if (!shared || !driver->removed())
                driver->feel(*weather, called, seconds);
    if (weather != nullptr && playerThere() && !player_->weather())
        player_->dry(*weather, seconds);
    stirAir();
    lookAtWeather(weather);

    heat_.cool(seconds);
    lookAtRoad();
    if (!shared && player_ != nullptr && player_->autopilotDrives != playerAside_.has_value()) {
        // Taken over by the autopilot, or handed back
        plan_.forget(drivers_.size());
        playerAside_ = player_->autopilotDrives ? std::optional(0.0) : std::nullopt;
        player_->autopilot().offset = 0.0;
        player_->autopilot().cap = std::numeric_limits<double>::infinity();
    }
    raceOn_ = !watch || watch->racing;
    if (watch)
        raiseFlags(seconds, *watch);
    watch.reset();
    if (shared) {
        plan_.raiseYellows(seconds, now_);
        plan_.hold(false);
        plan_.findSlow(seconds, now_);
    }
    barFlaps(weather);
    plan_.look(now_);
    if (player_ != nullptr && playerRaces)
        plan_.leaveLane(drivers_.size(), now_);
    if (playerAside_ && (!playerRaces || rolling_))
        keepPlayerOff(seconds);
    for (const std::size_t i : plan_.order()) {
        if (i == drivers_.size()) {
            if (playerAside_ && playerRaces && !rolling_)
                guidePlayer(weather, seconds);
            continue;
        }
        if (i > drivers_.size() || !onRoad(i))
            continue;
        ComputerDriver& driver = *drivers_[i];
        const RoadDriver mind = driver.mind(weather);
        if (rolling_)
            driver.formUp(plan_.formUp(i, mind), mind.inWeather, seconds);
        else
            driver.follow(plan_.plan(i, mind, heat_.caution()), mind.inWeather, seconds, now_);
        plan_.moves(i, driver.aside(), driver.goal(), driver.rate());
    }

    for (std::size_t i = 0; i < drivers_.size(); i++) {
        ComputerDriver& driver = *drivers_[i];
        if (driver.removed())
            continue;
        if (driver.inPits() || driver.turnsIn(now_)) {
            driver.drivePits(seconds, now_, pitExitClear(driver.car()));
            continue;
        }
        const int spins = driver.tally().spins;
        driver.drive(seconds, now_, clearBehind(driver.car()));
        if (driver.tally().spins > spins) {
            heat_.note(kHotLoss);
            incidents_.push_back({.kind = Incident::Kind::Spin, .car = i});
        }
    }
    // Nobody touches one in the pits
    std::vector<DrivenCar*> solid = cars_;
    for (std::size_t i = 0; i < drivers_.size(); i++)
        if (!onRoad(i))
            solid[i] = nullptr;
    for (const CarTouch& cars : together_.part(solid, now_, shared ? shared->touch : nullptr))
        touch(cars);
    for (std::size_t i = 0; i < drivers_.size(); i++) {
        ComputerDriver& driver = *drivers_[i];
        if (!onRoad(i) || !driver.stuck(seconds) || !clearBehind(driver.car()))
            continue;
        lookAtRoad();
        driver.moved(plan_.setDown(i, now_));
    }
    if (stops)
        stops->laps = raceLaps;
    for (std::size_t i = 0; i < drivers_.size(); i++) {
        const ComputerDriver::Broken did =
            drivers_[i]->judge(seconds, now_, {.laps = laps, .flag = flagIsOut()}, heat_);
        if (did.wall)
            incidents_.push_back({.kind = Incident::Kind::Damage, .car = i, .severity = *did.wall});
        if (did.out)
            incidents_.push_back({.kind = Incident::Kind::Out, .car = i});
    }
    if (const std::optional<double> wall = std::exchange(playerWall, std::nullopt);
        wall && player_ != nullptr) {
        heat_.note(kHotWall);
        incidents_.push_back({.kind = Incident::Kind::Damage, .car = drivers_.size(), .severity = *wall});
    }
    if (player_ != nullptr)
        playerClock_.update(player_->place().s, now_, {.laps = laps, .flag = flagIsOut()});
    for (Placed& guest : guests_)
        if (guest.guest)
            guest.clock.update(guest.guest->seen.s, now_, {.laps = laps, .flag = flagIsOut()});
    for (std::size_t i = 0; i < paces_.size(); i++)
        if (isInRace(i))
            splits_.pass(i, now_, clockOf(i).distance());
    // For its next step
    if (player_ != nullptr && !shared)
        barFlaps(*player_, playerPlace());
    remember();
}

} // namespace lcd
