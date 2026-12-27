#include "content/other_car.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
/// Of a wheel whose tyre isn't known (m)
constexpr double kUsualRadius = 0.348;
/// More of the pedal than this is braking
constexpr double kBraking = 0.2;
// How far its body leans (rad): on its nose as it brakes, back with the throttle, and out of a turn for each
// radian of the wheels; and how fast it gets there (s)
constexpr double kDives = 0.012;
constexpr double kSquats = 0.008;
constexpr double kRolls = 0.04;
constexpr double kLeansIn = 0.12;

// Of the discs: at rest (°C), what each metre braked adds, the rear ones' share, and how soon they cool (s)
constexpr double kColdDisc = 300.0;
constexpr double kHottest = 1200.0;
constexpr double kHeats = 7.0;
constexpr double kRearHeat = 0.75;
constexpr double kCools = 9.0;
constexpr double kCoolsBySpeed = 0.03;

// Where the water leaves the road, of any car (m)
constexpr double kHalfTrack = 0.8;
constexpr double kFrontAxle = 1.6;
constexpr double kRearAxle = 1.45;
/// All of it is drawn as near as this to the player's car, and less farther off
constexpr double kSpraysWhole = 45.0;
constexpr double kSprayWetness = 0.12;
constexpr double kSpraySpeed = 30.0 / 3.6;

/// About the car's left, and then about its way ahead
Matrix leaning(double nose, double side) {
    const double cx = std::cos(nose);
    const double sx = std::sin(nose);
    const double cz = std::cos(side);
    const double sz = std::sin(side);
    return {cz, cx * sz, sx * sz, 0.0, -sz, cx * cz, sx * cz, 0.0, 0.0, -sx, cx, 0.0, 0.0, 0.0, 0.0, 1.0};
}

} // namespace

void BrakeHeat::advance(double brake, double speed, double seconds) {
    if (!(seconds > 0.0))
        return;
    const double b = std::isfinite(brake) ? clamp(brake, 0.0, 1.0) : 0.0;
    const double v = std::isfinite(speed) ? js::max(0.0, speed) : 0.0;
    const double heat = kHeats * b * v * seconds;
    const double cool = 1.0 - js::exp(-seconds * (1.0 + v * kCoolsBySpeed) / kCools);
    for (std::size_t i = 0; i < kWheels; i++) {
        const double hot = temps_[i] + heat * (i < 2 ? 1.0 : kRearHeat);
        temps_[i] = js::min(kHottest, hot + (kColdDisc - hot) * cool);
    }
}

int guessedGear(double kmh) {
    return static_cast<int>(clamp(std::ceil(kmh / 42.0), 1.0, 8.0));
}

double guessedRpm(double kmh) {
    return 8500.0 + std::fmod(kmh, 45.0) * 95.0;
}

OtherCar::OtherCar(const OtherCarModel& model)
    : model_(&model), wheels_(*model.wheels), seating_(model.rig->seatedWheels(model.wheels->tyres())) {}

void OtherCar::advance(const OtherCarNow& now, double seconds) {
    const double turns = now.wheelSpeed.value_or(now.speed / kUsualRadius);
    spin_ = std::fmod(spin_ + turns * seconds, 2.0 * std::numbers::pi);
    const std::array<double, 2> wanted{now.brake > kBraking ? kDives : -now.throttle * kSquats,
                                       now.steer * kRolls};
    if (!lean_)
        lean_ = wanted;
    const double share = 1.0 - js::exp(-seconds / kLeansIn);
    for (std::size_t i = 0; i < wanted.size(); i++)
        (*lean_)[i] += (wanted[i] - (*lean_)[i]) * share;
    brakes_.advance(now.brake, now.speed, seconds);
}

bool OtherCar::plainer(double toPlayer, bool low) {
    const double beyond = low ? 12.0 : 48.0;
    const double within = low ? 8.0 : 42.0;
    plainer_ = plainer_ ? toPlayer > within : toPlayer >= beyond;
    return plainer_;
}

CarReadings OtherCar::readings(const OtherCarNow& now) const {
    CarReadings out;
    const double kmh = now.speed * 3.6;
    out.throttle = now.throttle;
    out.brake = now.brake;
    out.steering = now.pose.steering;
    out.gear = now.gear.value_or(guessedGear(kmh));
    out.rpm = now.rpm.value_or(guessedRpm(kmh));
    out.speedKmh = kmh;
    out.brakeTemps = brakes_.temps();
    return out;
}

OtherCar::Drawn OtherCar::draw(const OtherCarNow& now, const Around& around, double seconds) {
    const CarRig& rig = *model_->rig;
    Drawn out;
    out.readings = readings(now);
    CarPose car = now.pose;
    std::array<double, kWheels> rims{};
    for (std::size_t i = 0; i < kWheels; i++) {
        const std::optional<TyreSection>& tyre = wheels_.tyres()[i];
        const double radius = tyre ? tyre->radius : kUsualRadius;
        rims[i] = now.wheelSpeed ? *now.wheelSpeed * radius : now.speed;
        car.wheels[i].spin = drawnSpin_.next(i, spin_, rims[i], radius, seconds);
    }
    out.shares = wheels_.shares(rims);

    // Farther off, a tyre pressed flat isn't seen, and finding out what is under it costs time
    laid_ = around.ground != nullptr && around.toPlayer <= (laid_ ? kLaidBeyond : kLaidWithin);
    if (laid_) {
        TyreSeating::Seated seated = seating_.seat(car, now.shape.middle, *around.ground, seconds);
        car = seated.car;
        for (std::size_t i = 0; i < kWheels; i++) {
            if (const std::optional<TyreSection>& tyre = wheels_.tyres()[i]; tyre && seated.shapes[i])
                out.tyres.push_back({tyre->at, *seated.shapes[i], {}, tyre->radius, tyre->halfWidth});
            if (seated.patches[i])
                out.patches.push_back(*seated.patches[i]);
        }
    }

    std::vector<CarDriver::Posed> figure;
    const auto joins = [&](const std::vector<CarDriver::Posed>& more) {
        figure.insert(figure.end(), more.begin(), more.end());
    };
    if (rig.driver()) {
        const CarDriver::Frame frame{
            .rimDeg = rig.rimDegrees(car),
            .movement = CarDriver::Movement{out.readings.gear, car.lateralG, car.longitudinalG},
            .seconds = seconds};
        joins(rig.driver()->pose(driver_, frame));
    } else if (model_->standIn != nullptr) {
        joins(model_->standIn->pose(standIn_, rig.rimDegrees(car) * kPerDegree, seconds));
    }
    if (model_->extras != nullptr)
        joins(model_->extras->pose(extras_, out.readings, around.lamps, seconds));

    out.glow = rig.lamps().glow(lamps_, out.readings, around.lamps, seconds);
    out.glow.insert(out.glow.end(), model_->dash.begin(), model_->dash.end());
    if (model_->headlamps != nullptr) {
        const std::vector<PartGlow> glass = model_->headlamps->glass(beam(now, around), false);
        out.glow.insert(out.glow.end(), glass.begin(), glass.end());
    }
    const auto [nose, side] = lean();
    const Matrix leans = leaning(nose, side);
    out.nodes = rig.pose(car, now.shape, figure, &leans);
    out.road = rig.onRoad(car, now.shape);

    GrimeSource met;
    met.tyres = now.tyreDirt;
    met.speed = now.speed;
    met.mud = around.wetness;
    met.rain = around.rain;
    grime_ = grimeAfter(grime_, met, seconds);
    out.grime = grime_;
    return out;
}

Headlamps::Beam OtherCar::beam(const OtherCarNow& now, const Around& around) const {
    return model_->headlamps->beam(around.lamps.headlights, now.flashes);
}

std::vector<LampFlare> OtherCar::flares(const OtherCarNow& now, const Around& around, const Vector3& eye,
                                        double seconds) {
    const bool on = around.lamps.headlights;
    std::vector<LampFlare> out = model_->rig->lamps().flares(lamps_, readings(now), around.lamps,
                                                             model_->rig->body(now.pose, now.shape), seconds);
    if (model_->headlamps != nullptr) {
        const std::vector<LampFlare> heads = model_->headlamps->flares(
            beam(now, around), on, now.brake > kBraking, CarRig::axes(now.pose, now.shape), eye, false);
        out.insert(out.end(), heads.begin(), heads.end());
    }
    return out;
}

std::vector<RoadLamp> OtherCar::roadLamps(const OtherCarNow& now, const Around& around) const {
    if (model_->headlamps == nullptr)
        return {};
    return model_->headlamps->roadLamps(around.lamps.headlights, now.brake > kBraking,
                                        CarRig::axes(now.pose, now.shape));
}

std::optional<RoadBeam> OtherCar::roadBeam(const OtherCarNow& now, const Around& around) const {
    if (model_->headlamps == nullptr)
        return std::nullopt;
    return model_->headlamps->roadBeam(beam(now, around), CarRig::axes(now.pose, now.shape));
}

std::optional<TyreSpray::Car> OtherCar::sprays(const OtherCarNow& now, const Around& around,
                                               double reach) const {
    if (!(around.wetness > kSprayWetness) || !(now.speed > kSpraySpeed) || !(around.toPlayer < reach))
        return std::nullopt;
    TyreSpray::Car out;
    out.ahead = rotated({0.0, 0.0, 1.0}, now.pose.orientation);
    const Vector3 right = normalized(cross(out.ahead, {0.0, 1.0, 0.0}));
    const Vector3& at = now.pose.position;
    for (std::size_t i = 0; i < out.tyres.size(); i++) {
        const double along = i < 2 ? kFrontAxle : -kRearAxle;
        const double across = i % 2 == 0 ? kHalfTrack : -kHalfTrack;
        out.tyres[i] = {at.x + out.ahead.x * along + right.x * across, at.y,
                        at.z + out.ahead.z * along + right.z * across};
    }
    out.speed = now.speed;
    out.wetness = around.wetness;
    out.lamps = (around.lamps.headlights ? 1.0 : 0.3) + (now.brake > kBraking ? 0.7 : 0.0);
    // Fewer of them stands for fewer puffs
    out.onRoad = 1.0 - 0.7 * smoothStep(around.toPlayer, kSpraysWhole, reach);
    return out;
}

} // namespace lcd
