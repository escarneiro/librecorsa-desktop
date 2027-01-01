#include "content/car_file.hpp"
#include "content/car_patch.hpp"
#include "fingerprint.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

using Json = nlohmann::ordered_json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

std::string contentsOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    REQUIRE(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// What the web version makes of the same files
const Json& cases() {
    static const Json all = Json::parse(contentsOf(kRepository / "native/tests/car_reference.json"));
    return all;
}

Reference referenceOf(const Json& hash) {
    return {"", hash.at(0).get<std::uint32_t>(), hash.at(1).get<std::uint32_t>()};
}

lcd::BodyPlan planOf(const Json& one) {
    lcd::BodyPlan plan;
    if (one.contains("plan"))
        for (const Json& point : one["plan"])
            plan.push_back({point[0].get<double>(), point[1].get<double>()});
    return plan;
}

void addText(Fingerprint& hash, const std::string& text) {
    hash.add(static_cast<double>(text.size()));
    for (const char letter : text)
        hash.add(static_cast<unsigned char>(letter));
}

/// Everything in it, with the names and their order
void addJson(Fingerprint& hash, const Json& v) {
    if (v.is_number()) {
        hash.add(1);
        hash.add(v.get<double>());
    } else if (v.is_string()) {
        hash.add(2);
        addText(hash, v.get<std::string>());
    } else if (v.is_boolean()) {
        hash.add(3);
        hash.add(v.get<bool>() ? 1.0 : 0.0);
    } else {
        hash.add(v.is_array() ? 4 : 5);
        hash.add(static_cast<double>(v.size()));
        for (const auto& [name, inside] : v.items()) {
            if (v.is_object())
                addText(hash, name);
            addJson(hash, inside);
        }
    }
}

// ---- A car's values, in the order of `valuesOf` in tools/car-reference.ts. Missing ones are NaN.

struct Value {
    // NOLINTNEXTLINE(google-explicit-constructor): so that lists of them read well
    Value(double number) : is(number) {}
    Value(bool flag) : is(flag ? 1.0 : 0.0) {}
    Value(const std::optional<double>& number)
        : is(number.value_or(std::numeric_limits<double>::quiet_NaN())) {}
    double is;
};

class Values {
public:
    std::vector<std::pair<std::string, double>> all;

    void add(const std::string& name, std::initializer_list<Value> values) {
        std::size_t i = 0;
        for (const Value& v : values) {
            all.emplace_back(values.size() > 1 ? name + "." + std::to_string(i) : name, v.is);
            i++;
        }
    }
    void add(const std::string& name, const lcd::Vector3& v) { add(name, {v.x, v.y, v.z}); }
    void size(const std::string& name, std::size_t of) { add(name, {static_cast<double>(of)}); }
    void curve(const std::string& name, const lcd::CurvePoints& points) {
        size(name + ".size", points.size());
        for (std::size_t i = 0; i < points.size(); i++)
            add(name + "[" + std::to_string(i) + "]", {points[i].x, points[i].y});
    }
    void curve(const std::string& name, const std::optional<lcd::CurvePoints>& points) {
        if (points)
            curve(name, *points);
        else
            add(name + ".size", {-1.0});
    }
};

/// A field of something that may be missing
template <typename T, typename Field>
std::optional<double> of(const std::optional<T>& thing, Field T::* field) {
    return thing ? std::optional(static_cast<double>((*thing).*field)) : std::nullopt;
}

void addDamper(Values& out, const std::string& name, const lcd::Damper& d) {
    out.add(name, {d.slowBump, d.fastBump, d.slowRebound, d.fastRebound, d.bumpKnee, d.reboundKnee});
}

void addAxle(Values& out, const std::string& name, const lcd::AxleData& a) {
    out.add(name + ".track", {a.track});
    out.add(name + ".hub", {a.hubMass, a.wheelInertia, a.camber, a.camberGain});
    out.add(name + ".carTopFront", a.links.upperFront);
    out.add(name + ".carTopRear", a.links.upperRear);
    out.add(name + ".carBottomFront", a.links.lowerFront);
    out.add(name + ".carBottomRear", a.links.lowerRear);
    out.add(name + ".tyreTop", a.links.upperBall);
    out.add(name + ".tyreBottom", a.links.lowerBall);
    out.add(name + ".carSteer", a.links.rackEnd);
    out.add(name + ".tyreSteer", a.links.steeringArm);
    out.add(name + ".links", {a.links.strut, a.links.leverageGrowth});
    out.add(name + ".flex", {a.flex.camber, a.flex.toeSideways, a.flex.toeAlong});
    out.add(name + ".springs", {a.springRate, a.helperRate, a.helperTravel, a.droopTravel, a.rollBar});
    const lcd::BumpStop& b = a.bumpStop;
    out.add(name + ".bumpStop",
            {b.gap, b.rate, b.rateGrowth, b.packers, b.damping, b.dampingGrowth, b.forceBack, b.dampingBack,
             of(b.hard, &lcd::BumpStop::Hard::gap), of(b.hard, &lcd::BumpStop::Hard::rate)});
    addDamper(out, name + ".damper", a.damper);
    addDamper(out, name + ".rollDamper", a.rollDamper);
    addDamper(out, name + ".pitchDamper", a.pitchDamper);
    out.add(name + ".heaves", {a.heave.has_value()});
    if (!a.heave)
        return;
    const lcd::HeaveSpring& h = *a.heave;
    out.add(name + ".heave", {h.rate, h.rateGrowth, h.gap, h.packerGap, h.packerRate});
    addDamper(out, name + ".heaveDamper", h.damper);
}

void addTyre(Values& out, const std::string& name, const lcd::TyreData& t) {
    const auto& [size, force, heat, pressure, camber, wet, wear, flatSpotSoftness] = t;
    out.add(name + ".size", {size.width, size.radius, size.rimRadius, size.springScale, size.growthPerSpin});
    out.add(name + ".friction",
            {force.curve == lcd::TyreCurve::Brush, force.frictionY, force.frictionX, force.loadExponentY,
             force.loadExponentX, force.referenceLoad, force.brakingGain});
    out.curve(name + ".frictionCurveY", force.frictionCurveY);
    out.curve(name + ".frictionCurveX", force.frictionCurveX);
    out.add(name + ".peak", {force.peakSlipAngle, force.peakSlipRatio, force.stiffestLoad, force.slidingLevel,
                             force.decays, force.slidingDecay});
    out.add(name + ".crossed",
            {force.crossed, force.xShiftByY, force.xLossByY, force.yShiftByX, force.yLossByX});
    out.add(name + ".brush",
            {force.fullness, force.peakSlipLoadGain, force.peakSlipLoad, force.peakSlipPressureGain,
             force.combinedExponent, force.stiffnessRatio, force.slidingSpeedLoss});
    out.add(name + ".relaxation", {force.relaxationX, force.relaxationY});
    out.add(name + ".rolling", {force.rollingResistance, force.rollingSpeedGain, force.rollingSlipGain,
                                force.rollingMaxSlip, force.verticalDamping, force.trailShare});
    out.curve(name + ".heat.grip", heat.grip);
    out.add(name + ".heat",
            {heat.best[0], heat.best[1], heat.surfaceCapacity, heat.carcassCapacity, heat.surfaceToCarcass,
             heat.bulkCapacity, heat.surfaceToBulk, heat.bulkToCarcass});
    out.add(name + ".sliding", {heat.slidingHeat, heat.slidingHeatToBulk, heat.slidingHeatAtPeak,
                                heat.rollingHeat, heat.rollingHeatToBulk, heat.rollingHeatSurface});
    out.add(name + ".cooling", {heat.surfaceCooling[0], heat.surfaceCooling[1], heat.surfaceCooling[2],
                                heat.carcassCooling[0], heat.carcassCooling[1], heat.toRoad});
    const lcd::RimData& rim = heat.rim;
    out.add(name + ".rim", {rim.rimHeatCapacity, rim.gasHeatCapacity, rim.discArea, rim.discEmissivity,
                            rim.discToRim[0], rim.discToRim[1], rim.rimToAir[0], rim.rimToAir[1],
                            rim.rimToGas, rim.carcassToGas, rim.stretch});
    out.add(name + ".warm", {heat.springPerDegree, heat.springTemperature, heat.camberShift,
                             heat.pressureHeat, heat.pressureCrown, heat.overheating, heat.heatHistory});
    using Tread = lcd::TyreHeatData::Tread;
    out.add(name + ".tread", {of(heat.tread, &Tread::grainGain), of(heat.tread, &Tread::grainExponent),
                              of(heat.tread, &Tread::blisterGain), of(heat.tread, &Tread::blisterExponent),
                              of(heat.tread, &Tread::wearsOffSliding)});
    out.add(name + ".pressure",
            {pressure.best, pressure.set, pressure.coldTemperature, pressure.blanketTemperature,
             pressure.rollingGain, pressure.gripLoss, pressure.gripLossPerPsi});
    out.curve(name + ".springRate", pressure.springRate);
    out.add(name + ".camber", {camber.thrust, camber.thrustLinear, camber.thrustCubic, camber.gripYLinear,
                               camber.gripYSquare, camber.gripXLinear, camber.gripXSquare});
    out.curve(name + ".camberCurve", camber.gripYCurve);
    using Wet = lcd::WetTraits;
    out.add(name + ".wet", {of(wet, &Wet::dryGrip), of(wet, &Wet::wetGrip), of(wet, &Wet::clears),
                            of(wet, &Wet::treadDepth), of(wet, &Wet::temperatureShift),
                            of(wet, &Wet::dryWear), of(wet, &Wet::dryHeat), of(wet, &Wet::wetWear)});
    out.curve(name + ".wear", wear ? std::optional(wear->curve) : std::nullopt);
    out.add(name + ".wearLoad", {of(wear, &lcd::TyreWearData::byLoad),
                                 wear ? wear->referenceLoad : std::nullopt, flatSpotSoftness});
}

Values valuesOf(const lcd::CarData& car) {
    Values out;
    const lcd::ChassisData& ch = car.chassis;
    out.add("frontWheelDrive", {car.frontWheelDrive});
    out.add("mass", {ch.mass, ch.frontWeight, ch.wheelbase, ch.gravityHeight});
    out.add("inertia", {ch.pitchInertia, ch.rollInertia, ch.yawInertia});
    out.add("fuelTank", {ch.fuelTank.up, ch.fuelTank.forwards});
    lcd::CurvePoints plan;
    for (const lcd::BodyPlanPoint& p : ch.plan)
        plan.push_back({p.halfWidth, p.forwards});
    out.curve("plan", plan);
    using Twist = lcd::BodyTwist;
    out.add("twist", {of(ch.twist, &Twist::stiffness), of(ch.twist, &Twist::damping),
                      of(ch.twist, &Twist::frontShare), of(ch.twist, &Twist::most)});
    out.add("steering",
            {ch.steeringLock, ch.steeringRatio, ch.steeringFlex, ch.steeringTrail, ch.fullTorque});
    using Help = lcd::PowerSteering;
    const auto fade = ch.powerSteering ? ch.powerSteering->fade : std::nullopt;
    out.add("powerSteering", {of(ch.powerSteering, &Help::ratio), of(ch.powerSteering, &Help::deadband),
                              of(ch.powerSteering, &Help::ramp), of(ch.powerSteering, &Help::most),
                              fade ? std::optional((*fade)[0]) : std::nullopt,
                              fade ? std::optional((*fade)[1]) : std::nullopt});
    addAxle(out, "front", car.front);
    addAxle(out, "rear", car.rear);

    const lcd::EngineData& e = car.engine;
    out.curve("power", e.power);
    out.curve("overrun", e.overrun);
    out.curve("throttle", e.throttle);
    out.curve("torqueForGear", e.torqueForGear);
    out.add("engine", {e.idle, e.inertia, e.limiterCut, e.airShare});

    const lcd::GearboxData& g = car.gearbox;
    out.size("ratios.size", g.ratios.size());
    for (std::size_t i = 0; i < g.ratios.size(); i++)
        out.add("ratios[" + std::to_string(i) + "]", {g.ratios[i]});
    out.add("gearbox", {g.reverse, g.finalDrive, g.efficiency, g.upTime, g.downTime, g.shiftTorque, g.upCut,
                        g.upNeutral, g.upCutByPedal});
    using Down = lcd::GearboxData::DownShift;
    const auto blip = g.down ? g.down->blip : std::nullopt;
    out.add("down",
            {of(g.down, &Down::neutralUntil), of(g.down, &Down::clutchFrom), of(g.down, &Down::clutchUntil),
             of(blip, &Down::Blip::throttle), of(blip, &Down::Blip::rise), of(g.down, &Down::overrun)});
    out.add("gears", {g.limiter, g.shiftUp, g.shiftDown, g.shiftDownBraking, g.upWhileSpinning});
    const lcd::ClutchData& c = car.clutch;
    out.add("clutch", {c.most, c.bites, c.closes, c.launch, c.antiStall});
    const lcd::DifferentialData& d = car.differential;
    using Shafts = lcd::DifferentialData::Shafts;
    out.add("differential", {d.power, d.coast, d.preload, d.faces, d.powerRamp, d.coastRamp,
                             of(d.shafts, &Shafts::stiffness), of(d.shafts, &Shafts::damping)});
    using Lock = lcd::DifferentialData::ByBrakes;
    std::vector<std::optional<double>> lock;
    for (const auto map : {&Lock::power, &Lock::coast}) {
        const auto one = d.byBrakes ? std::optional((*d.byBrakes).*map) : std::nullopt;
        lock.insert(lock.end(), {of(one, &Lock::Map::most), of(one, &Lock::Map::from), of(one, &Lock::Map::full)});
    }
    out.add("lock", {lock[0], lock[1], lock[2], lock[3], lock[4], lock[5]});
    using Four = lcd::FourWheelDrive;
    const std::optional<Four>& four = car.fourWheelDrive;
    const auto other = four ? std::optional(four->differential) : std::nullopt;
    using Plates = lcd::DifferentialData;
    out.add("awd", {of(four, &Four::slope), of(four, &Four::most), of(other, &Plates::power), of(other, &Plates::coast),
                    of(other, &Plates::preload), of(other, &Plates::faces), of(other, &Plates::powerRamp),
                    of(other, &Plates::coastRamp)});
    out.curve("awd.byGear", four ? four->mostByGear : std::nullopt);
    out.add("awd.overrun", {of(four, &Four::mostOverrun)});

    const lcd::BrakeData& b = car.brakes;
    out.add("brakes", {b.most, b.frontShare, b.shareStep, b.byWire, b.handbrake, b.startTemperature,
                       b.garageTemperature, b.ducts, b.rearDucts});
    out.add("discs", {static_cast<double>(b.kind.material), b.frontThickness, b.rearThickness});
    out.add("migration", {b.migration.most, b.migration.from, b.migration.exponent});
    out.curve("pads", b.kind.pads);

    const lcd::AeroData& a = car.aero;
    out.add("aero", {a.frontLift, a.rearLift, a.drag, a.dragHeight, a.frontHeight, a.rearHeight,
                     a.floorHeight, a.tow, a.airDensity, a.sideArea, a.sideForwards});
    out.size("wings", a.wings.size());
    for (std::size_t i = 0; i < a.wings.size(); i++) {
        const lcd::WingData& w = a.wings[i];
        const std::string name = "wings[" + std::to_string(i) + "]";
        out.add(name,
                {static_cast<double>(w.place), static_cast<double>(w.height), w.area, w.forwards, w.angle});
        out.curve(name + ".lift", w.lift);
        out.curve(name + ".drag", w.drag);
        out.curve(name + ".liftForHeight", w.liftForHeight);
        out.curve(name + ".dragForHeight", w.dragForHeight);
    }

    out.size("compounds", car.compounds.size());
    const auto slot = [&](std::size_t i) { return static_cast<double>(car.fitted[i]); };
    out.add("slots", {slot(0), slot(1), slot(2), slot(3), slot(4)});
    for (const lcd::Compound& compound : car.compounds) {
        addTyre(out, "frontTyre", compound.front);
        addTyre(out, "rearTyre", compound.rear);
    }

    const lcd::ElectronicsData& x = car.electronics;
    out.add("fuel", {car.fuelPerSpeed, car.fuelFlow});
    for (const auto& [name, levels] : {std::pair("abs.", &x.abs), std::pair("traction.", &x.traction)})
        for (std::size_t i = 0; i < levels->size(); i++)
            out.add(name + std::to_string(i), {(*levels)[i]});
    out.add("electronics", {x.absRate, x.tractionRate, x.tightening.gain, x.tightening.exponent,
                            x.tightening.least, x.roadTraction});
    for (const auto& [name, l] :
         {std::pair("pro", car.pro), std::pair("semiPro", car.semiPro), std::pair("assisted", car.assisted)})
        out.add(name, {static_cast<double>(l.traction), static_cast<double>(l.tractionCut),
                       static_cast<double>(l.abs)});

    const lcd::AutopilotData& pilot = car.autopilot;
    for (const auto& [name, l] :
         {std::pair("autopilot.semi_pro", pilot.dry), std::pair("autopilot.assisted", pilot.wet)})
        out.add(name, {static_cast<double>(l.traction), static_cast<double>(l.tractionCut),
                       static_cast<double>(l.abs)});
    for (std::size_t i = 0; i < pilot.tractionSlips.size(); i++)
        out.add("autopilot.slips." + std::to_string(i), {pilot.tractionSlips[i]});
    out.add("autopilot", {pilot.braking, pilot.airBraking, pilot.airSpeed, pilot.understeer,
                          static_cast<double>(pilot.line)});
    const auto planned = [&](double lcd::SpeedModel::* field) {
        return car.planning ? std::optional(*car.planning.*field) : std::nullopt;
    };
    using Plan = lcd::SpeedModel;
    out.add("planning",
            {planned(&Plan::mass), planned(&Plan::downforce), planned(&Plan::drag),
             planned(&Plan::rearDownforce), planned(&Plan::rearWeight), planned(&Plan::frictionSideways),
             planned(&Plan::frictionAlong), planned(&Plan::mostBraking), planned(&Plan::power),
             planned(&Plan::fastest), planned(&Plan::loadLoss)});

    using Response = lcd::EngineData::Response;
    out.add("response", {of(e.response, &Response::rise), of(e.response, &Response::fall)});
    using Turbo = lcd::TurboData;
    out.size("turbos", e.moreTurbos.size());
    std::vector<std::optional<Turbo>> turbos{e.turbo};
    turbos.insert(turbos.end(), e.moreTurbos.begin(), e.moreTurbos.end());
    for (const std::optional<Turbo>& one : turbos)
        out.add("turbo", {of(one, &Turbo::most), of(one, &Turbo::referenceRpm), of(one, &Turbo::gamma),
                          of(one, &Turbo::spoolUp), of(one, &Turbo::spoolRpm), of(one, &Turbo::spoolDown),
                          of(one, &Turbo::gaugeMost), of(one, &Turbo::throttleInLaw)});
    const auto antiLag = e.turbo ? e.turbo->antiLag : std::nullopt;
    out.add("antiLag", {of(antiLag, &Turbo::AntiLag::boost), of(antiLag, &Turbo::AntiLag::belowPlate),
                        of(antiLag, &Turbo::AntiLag::leastRpm)});
    for (std::size_t i = 0; i < a.wings.size(); i++) {
        const std::string name = "wings[" + std::to_string(i) + "]";
        out.curve(name + ".liftForYaw", a.wings[i].liftForYaw);
        out.curve(name + ".dragForYaw", a.wings[i].dragForYaw);
    }
    using Plank = lcd::AeroData::Plank;
    out.add("plank", {of(a.plank, &Plank::height), of(a.plank, &Plank::front), of(a.plank, &Plank::rear)});
    using Map = lcd::AeroMap;
    out.add("map", {of(a.map, &Map::lift), of(a.map, &Map::drag), of(a.map, &Map::frontPickup),
                    of(a.map, &Map::rearPickup), of(a.map, &Map::frontDelay), of(a.map, &Map::rearDelay),
                    of(a.map, &Map::dragDelay)});
    if (a.map) {
        const auto row = [&](const std::string& name, const std::vector<double>& numbers) {
            for (std::size_t i = 0; i < numbers.size(); i++)
                out.add(numbers.size() > 1 ? name + "." + std::to_string(i) : name, {numbers[i]});
        };
        row("map.rearHeights", a.map->rearHeights);
        row("map.frontHeights", a.map->frontHeights);
        for (const auto& [name, table] : {std::pair("lift", &a.map->liftFactor), std::pair("drag", &a.map->dragFactor),
                                          std::pair("balance", &a.map->balance)})
            for (std::size_t i = 0; i < table->size(); i++)
                row("map." + std::string(name) + "[" + std::to_string(i) + "]", (*table)[i]);
        for (const auto& [name, lean] : {std::pair("map.roll", &a.map->roll), std::pair("map.yaw", &a.map->yaw)}) {
            out.curve(std::string(name) + ".lift", lean->lift);
            out.curve(std::string(name) + ".drag", lean->drag);
            out.curve(std::string(name) + ".balance", lean->balance);
        }
    }
    using Slide = lcd::ElectronicsData::Slide;
    out.add("drySlide", {of(x.drySlide, &Slide::gain), of(x.drySlide, &Slide::from)});
    out.add("ramAir", {e.ramAir});
    out.curve("powerCap", e.powerCap);
    out.size("gearSets", car.gearSets.size());
    for (const lcd::GearSet& set : car.gearSets) {
        std::vector<double> numbers{set.reverse, set.finalDrive};
        numbers.insert(numbers.end(), set.ratios.begin(), set.ratios.end());
        for (std::size_t i = 0; i < numbers.size(); i++)
            out.add("gearSet." + std::to_string(i), {numbers[i]});
    }
    using Felt = lcd::AeroData::Sensitivity;
    out.add("sensitivity", {of(a.sensitivity, &Felt::damageDrag), of(a.sensitivity, &Felt::front),
                            of(a.sensitivity, &Felt::rear)});
    using Cool = lcd::AeroData::Cooling;
    out.add("cooling", {of(a.cooling, &Cool::frontDuctDrag), of(a.cooling, &Cool::frontDuctLift),
                        of(a.cooling, &Cool::rearDuctDrag), of(a.cooling, &Cool::rearDuctLift),
                        of(a.cooling, &Cool::radiatorDrag), of(a.cooling, &Cool::radiatorLift)});
    const auto slide = [](const lcd::AidLevels& l) {
        return l.slide ? std::optional(static_cast<double>(*l.slide)) : std::nullopt;
    };
    out.add("aids", {x.slideDial, x.enduranceAbs, x.loosestShare, slide(car.pro), slide(car.semiPro),
                     slide(car.assisted)});
    out.curve("powerCapForSpeed", car.engine.powerCapForSpeed);
    const std::optional<lcd::HybridData>& h = car.hybrid;
    using Hybrid = lcd::HybridData;
    const auto curveOf = [&h](lcd::CurvePoints Hybrid::* field) {
        return h ? std::optional((*h).*field) : std::nullopt;
    };
    out.curve("hybrid.drive", curveOf(&Hybrid::drive));
    out.curve("hybrid.charge", curveOf(&Hybrid::charge));
    out.curve("hybrid.forGear", curveOf(&Hybrid::forGear));
    const auto calm = h ? h->calm : std::nullopt;
    const auto pits = h ? h->pitLane : std::nullopt;
    using PitLane = Hybrid::PitLane;
    out.add("hybrid",
            {of(h, &Hybrid::mostDrive), of(h, &Hybrid::mostCharge), of(h, &Hybrid::capacity),
             of(h, &Hybrid::driveEfficiency), of(h, &Hybrid::chargeEfficiency), of(calm, &Hybrid::Calm::rate),
             of(calm, &Hybrid::Calm::below), of(pits, &PitLane::speed), of(pits, &PitLane::seconds),
             of(pits, &PitLane::most), of(pits, &PitLane::leastCharge),
             h ? std::optional(h->onGearbox ? 1.0 : 0.0) : std::nullopt});
    std::vector<std::optional<double>> dials(4);
    if (h && !h->formula) {
        dials = {h->driveDial.start(), h->chargeDial.start(), h->leastSpeed, h->wantedCharge};
        dials.insert(dials.end(), h->driveDial.steps.begin(), h->driveDial.steps.end());
        dials.insert(dials.end(), h->chargeDial.steps.begin(), h->chargeDial.steps.end());
    }
    for (std::size_t i = 0; i < dials.size(); i++)
        out.add("hybrid.dials." + std::to_string(i), {dials[i]});
    using Blocks = lcd::AeroData::SkidBlocks;
    out.add("skidBlocks", {of(a.skidBlocks, &Blocks::rate), of(a.skidBlocks, &Blocks::hardening),
                           of(a.skidBlocks, &Blocks::growth), of(a.skidBlocks, &Blocks::damping),
                           of(a.skidBlocks, &Blocks::friction), of(a.skidBlocks, &Blocks::thickness),
                           of(a.skidBlocks, &Blocks::wear)});
    using Steered = lcd::ElectronicsData::Steered;
    out.add("steered", {of(x.steered, &Steered::full), of(x.steered, &Steered::least)});
    out.add("usualToe", {car.front.usualToe, car.rear.usualToe});
    using ByWork = lcd::FuelByWork;
    out.add("fuelByWork", {of(car.fuelByWork, &ByWork::efficiency), of(car.fuelByWork, &ByWork::heat),
                           of(car.fuelByWork, &ByWork::idling)});
    for (std::size_t i = 0; i < a.wings.size(); i++)
        out.add(a.wings.size() > 1 ? "wings.dragHeight." + std::to_string(i) : "wings.dragHeight",
                {a.wings[i].dragHeight});
    const std::optional<lcd::FormulaEnergy> f = h ? h->formula : std::nullopt;
    using Formula = lcd::FormulaEnergy;
    using OnTurbo = Formula::OnTurbo;
    const auto turbo = f ? f->onTurbo : std::nullopt;
    out.add("formula",
            {f && std::isfinite(f->lapDrive) ? std::optional(f->lapDrive) : std::nullopt,
             of(f, &Formula::lapCharge), of(f, &Formula::startsAt), of(f, &Formula::liftedBelow),
             of(f, &Formula::liftPower), f ? f->liftTorque : std::nullopt, of(turbo, &OnTurbo::most),
             of(turbo, &OnTurbo::spinPower), of(turbo, &OnTurbo::spinTime), of(turbo, &OnTurbo::floor)});
    out.curve("formula.onTurbo", turbo ? std::optional(turbo->forSpeed) : std::nullopt);
    for (std::size_t i = 0; i < lcd::kEnergyModes; i++) {
        using Mode = Formula::Mode;
        const std::string name = "formula." + std::string(lcd::kEnergyModeNames[i]);
        const std::optional<Mode> m = f ? std::optional(f->modes[i]) : std::nullopt;
        out.add(name, {of(m, &Mode::share), of(m, &Mode::leastCharge), of(m, &Mode::braking),
                       of(m, &Mode::lifting), of(m, &Mode::flatOut), of(m, &Mode::partThrottle),
                       of(m, &Mode::overrun), of(m, &Mode::brakeSteps)});
        out.curve(name + ".forSpeed", m ? std::optional(m->forSpeed) : std::nullopt);
        const std::optional<Mode::Managed> managed = m ? m->managed : std::nullopt;
        out.curve(name + ".driveAbove", managed ? std::optional(managed->driveAbove) : std::nullopt);
        out.curve(name + ".chargeBelow", managed ? std::optional(managed->chargeBelow) : std::nullopt);
    }
    const std::optional<Map::Open> open = a.map ? std::optional(a.map->open) : std::nullopt;
    out.add("flaps", {of(a.flaps, &lcd::FlapData::time), of(a.flaps, &lcd::FlapData::leastThrottle),
                      of(open, &Map::Open::front), of(open, &Map::Open::rear), of(open, &Map::Open::drag)});
    for (std::size_t i = 0; i < a.wings.size(); i++)
        out.add("wings[" + std::to_string(i) + "].open", {of(a.wings[i].open, &lcd::WingData::Open::lift),
                                                          of(a.wings[i].open, &lcd::WingData::Open::drag)});
    const lcd::DifferentialData& dif = car.differential;
    out.add("differential.dials", {dif.in, dif.middle, dif.out, dif.dialsUntil, dif.coastBraking, dif.dials});
    out.add("rules", {of(f, &Formula::of2026), of(a.flaps, &lcd::FlapData::onStraights), a.liftAcrossAir});
    out.curve("fuelFlowForSpeed", car.fuelFlowForSpeed);
    out.add("softInWet", {car.engine.softInWet ? 1.0 : 0.0});
    for (std::size_t i = 0; i < lcd::kAeroPackages; i++)
        out.add("package." + std::string(lcd::kAeroPackageNames[i]), {car.aeroPackages[i][0], car.aeroPackages[i][1]});
    return out;
}

std::string baseOf(const Json& one) {
    return one.value("base", "vw-scirocco-gtx");
}

/// A file that changes one place of the Scirocco
std::string changing(const char* place, const Json& value) {
    Json file{{"format", 1}};
    file[Json::json_pointer(place)] = value;
    return file.dump();
}

} // namespace

TEST_CASE("a mod's file changes a car as in the web version, and is refused for the same reasons") {
    std::map<std::string, Json> cars;
    for (const std::string id : {"vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc", "amg-gt3", "lc-gt3",
                                 "lc-lmdh", "lc25", "lc26"}) {
        cars[id] = Json::parse(contentsOf(kRepository / "native/content/cars" / (id + ".json")));
        cars[id].erase("tables");
        // A function there, a list of its values here
        if (cars[id].contains("speedProfile"))
            cars[id]["speedProfile"].erase("downforceCoefAt");
    }
    int taken = 0;
    int refused = 0;
    for (const Json& one : cases()) {
        CAPTURE(one["name"].get<std::string>());
        if (one.contains("whole"))
            continue;
        std::vector<std::string> problems;
        Json made = lcd::patchedProfile(cars.at(baseOf(one)), one["file"], problems);
        if (one.contains("errors")) {
            REQUIRE(problems == one["errors"].get<std::vector<std::string>>());
            refused++;
            continue;
        }
        REQUIRE(problems.empty());
        made.erase("id"); // The game gives the car its own
        Fingerprint hash;
        addJson(hash, made);
        REQUIRE(hash.matches(referenceOf(one["profile"])));
        taken++;
    }
    CHECK(taken > 250);
    CHECK(refused > 450);
}

TEST_CASE("rules that the Scirocco has no use for hold for other cars") {
    Json car = Json::parse(contentsOf(kRepository / "native/content/cars/vw-scirocco-gtx.json"));
    Json& config = car["config"];
    config["gearbox"]["ratios"] = {3, 2, 1};
    config["chassis"]["inertia"]["pitch"] = 0;
    Json& tyre = config["tyreCompounds"]["PhysicsTyreCompound_Road_Street"];
    tyre["rearOverride"] = {{"thermalData", {{"coreCooling", {0, 0}}}}};
    tyre["modelData"]["slip_ratio_limit"] = 0.1;
    tyre["rearOverride"]["modelData"] = {{"slip_ratio_limit", 0}};

    const auto problemsOf = [&](const char* place, const Json& value) {
        std::vector<std::string> problems;
        lcd::patchedProfile(car, Json::parse(changing(place, value)), problems);
        return problems;
    };
    // Three gears may become four, though three numbers elsewhere are a place
    CHECK(problemsOf("/profile/config/gearbox/ratios", {3, 2, 1, 0.5}).empty());
    // What is 0 already may stay so, or be below
    CHECK(problemsOf("/profile/config/chassis/inertia/pitch", 0).empty());
    CHECK(problemsOf("/profile/config/chassis/inertia/yaw", 0).size() == 1);
    // The rear tyre's own value counts, not the front's
    CHECK(problemsOf("/profile/config/tyreCompounds/PhysicsTyreCompound_Road_Street/rearOverride/modelData/"
                     "slip_ratio_limit",
                     0)
              .empty());
}

TEST_CASE("every value of a car is the web version's") {
    int read = 0;
    int inFull = 0;
    for (const Json& one : cases()) {
        if (!one.contains("car"))
            continue;
        CAPTURE(one["name"].get<std::string>());
        const Values made = valuesOf(
            one.contains("whole") ? lcd::wholeCar(one["file"].dump())
                                  : lcd::changedCar(baseOf(one), one["file"].dump(), planOf(one)));
        // For a few they are all there, and then this says which is wrong
        if (one.contains("values")) {
            const Json& wanted = one["values"];
            REQUIRE(made.all.size() == wanted.size());
            for (std::size_t i = 0; i < wanted.size(); i++) {
                CAPTURE(wanted[i][0].get<std::string>());
                REQUIRE(made.all[i].first == wanted[i][0].get<std::string>());
                if (wanted[i][1].is_null())
                    REQUIRE(std::isnan(made.all[i].second));
                else
                    REQUIRE(made.all[i].second == wanted[i][1].get<double>());
            }
            inFull++;
        }
        Fingerprint hash;
        for (const auto& [name, value] : made.all)
            hash.add(value);
        REQUIRE(hash.matches(referenceOf(one["car"])));
        read++;
    }
    CHECK(read > 100);
    CHECK(inFull == 20);
}

TEST_CASE("a changed car's rev lights follow its own shift point") {
    const auto lights = [](const char* id, const Json& gears) {
        const Json file = {{"format", 1}, {"profile", {{"config", {{"gearbox", {{"gears", gears}}}}}}}};
        return lcd::changedCar(id, file.dump(), {}).revLights;
    };
    // As they are on a car with other parts, to the last bit
    for (const char* id : {"vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc", "amg-gt3", "lc-gt3",
                           "lc-lmdh", "lc25", "lc26"})
        CHECK(lights(id, Json::object()) == lcd::ownCar(id).revLights);
    // The Scirocco's are 5800 and 7000 with its shift at 7000: an old V8 shifts at 4400 and has its limit at 5100
    const auto slow = lights("vw-scirocco-gtx", {{"upshift_rpm", 4400}, {"redline_rpm", 5100}});
    CHECK(slow[0] == doctest::Approx(5800.0 * 4400.0 / 7000.0));
    CHECK(slow[1] == doctest::Approx(4400.0));
    const auto fast = lights("nissan-r32-jtcc", {{"upshift_rpm", 8690}, {"redline_rpm", 9500}});
    CHECK(fast[1] == doctest::Approx(7500.0 * 1.1));
    // A lower limiter alone moves them too
    const auto limited = lights("vw-scirocco-gtx", {{"redline_rpm", 5000}});
    CHECK(limited[1] == doctest::Approx(5000.0));
    CHECK(limited[0] == doctest::Approx(5800.0 * 5000.0 / 7000.0));
}

TEST_CASE("the Bonneville is found from its model, and the game's own car by its name") {
    const std::filesystem::path mod = kRepository / "test-content/cars/pontiac-bonneville-1958";
    const auto car = lcd::carOfModel(mod / "cars/bonneville-58/bonneville-58.glb");
    REQUIRE(car);
    CHECK(car->chassis.mass == 1856.0);
    CHECK(car->chassis.plan.size() == 6);
    CHECK(car->chassis.plan[0].forwards == 2.4);
    CHECK(car->compound(lcd::CompoundSlot::Wet).front.force.referenceLoad == 5010.0);
    CHECK(car->compound(lcd::CompoundSlot::Soft).rear.force.referenceLoad == 4100.0);
    CHECK_FALSE(car->autopilot.limits);
    // A garage of its own, though it drives as the Scirocco
    CHECK(car->model == "vw-scirocco-gtx");
    CHECK(car->garageKey == "mod:test.pontiac-1958/bonneville-58");
    // Its steering wheel is the Scirocco's, whose physics it changes, as in the web version; its rev lights are
    // its own, as it never turns at the Scirocco's 5800
    CHECK(car->wheelLock == 900.0);
    CHECK(car->revLights[0] == doctest::Approx(5800.0 * 4400.0 / 7000.0));
    CHECK(car->revLights[1] == doctest::Approx(4400.0));

    const lcd::CarData own = lcd::ownCar("vw-scirocco-gtx");
    CHECK(own.name == "Volkswagen Scirocco GTX 16V");
    CHECK(own.garageKey == "vw-scirocco-gtx");
    CHECK(own.autopilot.limits);
    CHECK(own.startFuel == 22.0);
    CHECK(own.wheelLock == 900.0);

    CHECK_FALSE(lcd::carOfModel(mod / "another.glb"));
    CHECK_FALSE(lcd::carOfModel("/nowhere/at/all.glb"));
    CHECK_THROWS_WITH_AS(lcd::ownCar("liana"), doctest::Contains("No car \"liana\""), std::runtime_error);
}

TEST_CASE("what the simulation can't follow is refused, and not passed over") {
    const auto refusal = [](const std::string& file) -> std::string {
        try {
            lcd::changedCar("vw-scirocco-gtx", file);
            return "";
        } catch (const std::runtime_error& error) {
            return error.what();
        }
    };
    const auto refusalOf = [&](const char* place, const Json& value) {
        return refusal(changing(place, value));
    };
    CHECK(refusalOf("/profile/config/chassis/totalMassKg", 1100) == "");
    for (const auto& [place, value] : std::initializer_list<std::pair<const char*, Json>>{
             {"/profile/config/ers/ERS_MAX_DEPLOY", 1000},
             {"/profile/config/performanceModes/BAL/coastTorqueScale", 0.5},
             {"/profile/config/eAxle", {{"torqueLut", 1}}},
             {"/profile/config/electricDrive", Json::object()}}) {
        CAPTURE(place);
        CHECK(refusalOf(place, value).find("can't do this yet") != std::string::npos);
    }
    // The Scirocco has nothing of what these need
    CHECK(refusalOf("/profile/hasErs", true) != "");
    for (const char* place :
         {"/profile/config/drivenAxle", "/profile/config/suspensions/front/type",
          "/profile/config/suspensions/rear/actuation", "/profile/config/brakes/discMaterial",
          "/profile/config/tyreCompounds/PhysicsTyreCompound_Road_Street/modelData/curve",
          "/profile/electronics/tcStyle"}) {
        CAPTURE(place);
        CHECK(refusalOf(place, "wrong").find("\"wrong\" isn't known here") != std::string::npos);
    }
    CHECK(refusalOf("/profile/config/compoundSlots/wet", "wrong").find("doesn't have") != std::string::npos);
    CHECK(refusalOf("/profile/assistDials/pro/tcLevel", 2.5).find("whole number") != std::string::npos);
    CHECK(refusalOf("/profile/assistDials/pro/tcLevel", 1e30).find("whole number") != std::string::npos);
    CHECK(refusalOf("/profile/autopilotAbs/assisted", 2.5).find("whole number") != std::string::npos);
    CHECK(refusalOf("/profile/racingLine", "wrong").find("isn't known here") != std::string::npos);
    CHECK(refusalOf("/profile/electronics/absLevels", {1, 2, 3, 4}).find("12 numbers") != std::string::npos);
    CHECK(refusalOf("/profile/config/suspensions/front/hardpoints", {{1, 2, 3}}).find("fewer than 6") !=
          std::string::npos);
    CHECK(refusal("{\"format\": 1, \"profile\": {").find("isn't JSON") != std::string::npos);
    CHECK(refusal("{\"format\": 1, \"profile\": {\"padLateralMu\": 1e999}}").find("isn't JSON") !=
          std::string::npos);
}

TEST_CASE("a hybrid that the simulation can't follow is refused") {
    const Json car = Json::parse(contentsOf(kRepository / "native/content/cars/lc-lmdh.json"));
    CHECK_NOTHROW(lcd::wholeCar(car.dump()));
    const auto refused = [&car](const char* place, const Json& value, const char* why) {
        CAPTURE(place);
        Json other = car;
        other[Json::json_pointer(place)] = value;
        CHECK_THROWS_WITH_AS(lcd::wholeCar(other.dump()), doctest::Contains(why), std::runtime_error);
    };
    const char* later = "can't do this yet";
    refused("/config/ers/deployPerLapJ", 4e6, later);
    refused("/config/ers/harvestPerLapJ", 2e6, later);
    refused("/config/ers/liftThrottle", 0.5, later);
    refused("/config/ers/topGearLiftHarvestW", 1e5, later);
    refused("/config/ers/new", 1, later);
    refused("/config/performanceModes/BAL/coastTorqueScale", 0.5, later);
    refused("/config/hybridDials/defaultDeployIndex", 99, "isn't one of its steps");
    refused("/config/hybridDials/defaultRegenIndex", 0.5, "isn't one of its steps");
    refused("/config/hybridDials/deployStepsKw", Json::array(), "isn't a list of numbers");
    refused("/config/ers/ERS_MAX_CHARGE", 0, "more than 0");
    Json other = car;
    other["config"].erase("hybridDials");
    CHECK_THROWS_WITH_AS(lcd::wholeCar(other.dump()), doctest::Contains("regulations is missing"),
                         std::runtime_error);
}

TEST_CASE("a Formula 1 car that the simulation can't follow is refused") {
    const Json car = Json::parse(contentsOf(kRepository / "native/content/cars/lc25.json"));
    CHECK_NOTHROW(lcd::wholeCar(car.dump()));
    const auto refused = [&car](const char* place, const Json& value, const char* why) {
        CAPTURE(place);
        Json other = car;
        other[Json::json_pointer(place)] = value;
        CHECK_THROWS_WITH_AS(lcd::wholeCar(other.dump()), doctest::Contains(why), std::runtime_error);
    };
    const char* later = "can't do this yet";
    refused("/defaultOvertakingRules", "straight-mode-2026", "can't open both wings");
    refused("/config/ers/regulations", "f1-2027", "isn't known here");
    refused("/config/ers/new", 1, later);
    refused("/config/performanceModes/NEW", Json::object(), later);
    refused("/config/performanceModes/BAL/new", 1, later);
    refused("/config/ers/liftThrottle", 0, "more than 0");
    // Without flaps it is a car like another
    Json other = car;
    other["hasDrs"] = false;
    CHECK_FALSE(lcd::wholeCar(other.dump()).aero.flaps);
}

TEST_CASE("a car of the game's own with something new in it is refused") {
    const std::string own = contentsOf(kRepository / "native/content/cars/vw-scirocco-gtx.json");
    CHECK_NOTHROW(lcd::wholeCar(own));
    for (const char* place : {"/new", "/config/new", "/config/chassis/new", "/config/suspensions/front/new",
                              "/tables/new", "/tables/limits/new", "/speedProfile/new", "/braking/new",
                              "/config/tyreCompounds/PhysicsTyreCompound_Road_Street/modelData/new"}) {
        Json car = Json::parse(own);
        car[Json::json_pointer(place)] = 1;
        CAPTURE(place);
        CHECK_THROWS_WITH_AS(lcd::wholeCar(car.dump()), doctest::Contains(".new: the desktop version can't"),
                             std::runtime_error);
    }
    const std::string driven = contentsOf(kRepository / "native/content/cars/nissan-r32-jtcc.json");
    CHECK_NOTHROW(lcd::wholeCar(driven));
    for (const char* place : {"/config/awd/new", "/config/awd/centre/new", "/config/awd/secondaryDiff/new",
                              "/config/differential/brakeLock/new", "/config/differential/brakeLock/coast/new"}) {
        Json car = Json::parse(driven);
        car[Json::json_pointer(place)] = 1;
        CAPTURE(place);
        CHECK_THROWS_WITH_AS(lcd::wholeCar(car.dump()), doctest::Contains(".new: the desktop version can't"),
                             std::runtime_error);
    }
    CHECK_THROWS_WITH_AS(lcd::wholeCar("{"), doctest::Contains("isn't JSON"), std::runtime_error);

    Json uneven = Json::parse(own);
    uneven["tables"]["limits"]["latG"] = {0.9, 0.8};
    CHECK_THROWS_WITH_AS(lcd::wholeCar(uneven.dump()), doctest::Contains("aren't equally long"),
                         std::runtime_error);

    // A car the web version has no lock for has a formula car's; none at all, or turned backwards, is refused
    Json lock = Json::parse(own);
    lock["tables"].erase("wheelLockDeg");
    CHECK(lcd::wholeCar(lock.dump()).wheelLock == 360.0);
    lock["tables"]["wheelLockDeg"] = 0.01;
    CHECK(lcd::wholeCar(lock.dump()).wheelLock == 0.01);
    for (const double wrong : {0.0, -900.0}) {
        lock["tables"]["wheelLockDeg"] = wrong;
        CHECK_THROWS_WITH_AS(lcd::wholeCar(lock.dump()), doctest::Contains("wheelLockDeg has to be more than 0"),
                             std::runtime_error);
    }

    // The same for the rev lights, which have to rise
    Json lights = Json::parse(own);
    CHECK(lcd::wholeCar(lights.dump()).revLights == std::array{5800.0, 7000.0});
    lights["tables"].erase("revLightsRpm");
    CHECK(lcd::wholeCar(lights.dump()).revLights == std::array{10500.0, 12350.0});
    for (const Json& wrong : {Json::array({7000, 5800}), Json::array({0, 7000}), Json::array({5800}),
                              Json::array({5800, 7000, 8000}), Json("7000")}) {
        CAPTURE(wrong.dump());
        lights["tables"]["revLightsRpm"] = wrong;
        CHECK_THROWS_WITH_AS(lcd::wholeCar(lights.dump()), doctest::Contains("revLightsRpm"), std::runtime_error);
    }
}

TEST_CASE("a map of downforce has to have a number for every pair of heights") {
    const Json own = Json::parse(contentsOf(kRepository / "native/content/cars/nissan-r33-jgtc.json"));
    CHECK_NOTHROW(lcd::wholeCar(own.dump()));
    const auto refusalOf = [&](const char* name, const auto& change) -> std::string {
        Json car = own;
        change(car["config"]["aero"]["rhMap"][name]);
        try {
            lcd::wholeCar(car.dump());
            return "";
        } catch (const std::runtime_error& error) {
            return error.what();
        }
    };
    for (const char* name : {"rearRh", "frontRh"}) {
        CAPTURE(name);
        // As high as the one before, or lower
        CHECK(refusalOf(name, [](Json& h) { h[1] = h[0]; }).find("has to rise") != std::string::npos);
        CHECK(refusalOf(name, [](Json& h) { h[1] = -1; }).find("has to rise") != std::string::npos);
        CHECK(refusalOf(name, [](Json& h) { h.erase(0); }).find("a row for each") != std::string::npos);
    }
    for (const char* name : {"cl", "cd", "balance"}) {
        CAPTURE(name);
        for (const auto& found :
             {refusalOf(name, [](Json& t) { t.erase(0); }), refusalOf(name, [](Json& t) { t[1].erase(0); }),
              refusalOf(name, [](Json& t) { t[2].push_back(1); }), refusalOf(name, [](Json& t) { t[0][0] = "1"; }),
              refusalOf(name, [](Json& t) { t[0] = 1; }), refusalOf(name, [](Json& t) { t = 1; })})
            CHECK(found.find("a row for each") != std::string::npos);
    }
}

TEST_CASE("a mod can't have files from elsewhere read") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "lcd_car_test";
    std::filesystem::create_directories(folder);
    for (const char* file :
         {"../secret.json", "/etc/passwd", "a/../../b.json", "", "c:x.json", "a\\b.json"}) {
        CAPTURE(file);
        const Json mod{
            {"cars", {{{"model", "car.glb"}, {"physics", {{"base", "vw-scirocco-gtx"}, {"file", file}}}}}}};
        std::ofstream(folder / "mod.json") << mod.dump();
        CHECK_THROWS_WITH_AS(lcd::carOfModel(folder / "car.glb"), doctest::Contains("isn't in the mod"),
                             std::runtime_error);
    }
    std::filesystem::remove_all(folder);
}

TEST_CASE("a mod without physics of its own drives as the game's car it names") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "lcd-car-as-another";
    const auto carOn = [&](const char* base) {
        std::filesystem::create_directories(folder);
        std::ofstream(folder / "mod.json")
            << Json{{"id", "someone.thing"},
                    {"cars", {{{"id", "one"}, {"model", "car.glb"}, {"physics", base}}}}}
                   .dump();
        return lcd::carOfModel(folder / "car.glb");
    };
    const auto car = carOn("nissan-r33-jgtc");
    REQUIRE(car);
    const lcd::CarData own = lcd::ownCar("nissan-r33-jgtc");
    CHECK(car->chassis.mass == own.chassis.mass);
    CHECK(car->autopilot.limits.has_value() == own.autopilot.limits.has_value());
    CHECK(car->garage.sheet.size() == own.garage.sheet.size());
    // Its setups are its own, though
    CHECK(car->garageKey == "mod:someone.thing/one");
    // One this version doesn't drive
    CHECK_FALSE(carOn("liana"));
    std::filesystem::remove_all(folder);
}

TEST_CASE("damaged files are refused and break nothing") {
    const std::string whole =
        contentsOf(kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/physics.json");
    Inputs in;
    int refused = 0;
    for (int i = 0; i < 1500; i++) {
        std::string file = whole;
        const int places = 1 + static_cast<int>(in.within(0, 4));
        for (int n = 0; n < places; n++) {
            const auto at = static_cast<std::size_t>(in.within(0, static_cast<double>(file.size()) - 40));
            if (i % 3 == 0)
                file.erase(at, static_cast<std::size_t>(in.within(1, 40)));
            else
                file[at] = "0123456789-.e,:{}[]\" \n"[static_cast<std::size_t>(in.within(0, 22))];
        }
        try {
            lcd::changedCar("vw-scirocco-gtx", file);
        } catch (const std::runtime_error&) {
            refused++;
        }
    }
    CHECK(refused > 300);
}
