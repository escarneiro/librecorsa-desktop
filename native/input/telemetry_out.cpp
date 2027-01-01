#include "input/telemetry_out.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/car_data.hpp"
#include "sim/drive_state.hpp"
#include "sim/race.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace lcd {

namespace {

constexpr double kNothing = std::numeric_limits<double>::quiet_NaN();

/// Rounded to `places` and held to [low, high]; anything not finite reads as 0
double rounded(double x, int places, double low = -std::numeric_limits<double>::infinity(),
               double high = std::numeric_limits<double>::infinity()) {
    const double f = std::pow(10.0, places);
    const double v = std::isfinite(x) ? x : 0.0;
    return js::round(js::min(high, js::max(low, v)) * f) / f;
}

std::array<double, 4> four(const std::array<double, 4>& a, int places,
                           double low = -std::numeric_limits<double>::infinity(),
                           double high = std::numeric_limits<double>::infinity()) {
    return {rounded(a[0], places, low, high), rounded(a[1], places, low, high),
            rounded(a[2], places, low, high), rounded(a[3], places, low, high)};
}

double clamp01(double x) {
    return js::max(0.0, js::min(1.0, x));
}

/// How far a tyre's normalised slip (1 at its peak) is past the peak: 0 below 0.85, 1 from 1.15
double pastPeak(double slip) {
    const double x = clamp01((slip - 0.85) / 0.3);
    return x * x * (3.0 - 2.0 * x);
}

/// Slip one axle carries beyond the other for the cue to count fully as that axle's
constexpr double kBalanceSpan = 0.2;

std::string_view surfaceName(Surface surface) {
    switch (surface) {
    case Surface::Kerb:
    case Surface::Sausage:
        return "kerb";
    case Surface::Runoff:
    case Surface::Gravel:
        return "runoff";
    case Surface::Grass:
        return "grass";
    default:
        return "asphalt";
    }
}

/// The top of each model's rev dial (the web's `telemetryMaxRpm`)
double dialTop(const std::string& model) {
    static const std::map<std::string, double, std::less<>> tops{
        {"lc26", 15500},           {"lc25", 15000},           {"f12026-car", 15000},
        {"amg-gt3", 8250},         {"lc-gt3", 8750},          {"lc-lmdh", 9000},
        {"nissan-r33-jgtc", 8000}, {"nissan-r32-jtcc", 9000}, {"vw-scirocco-gtx", 8000},
    };
    const auto it = tops.find(model);
    return it != tops.end() ? it->second : 0.0;
}

void quote(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (u < 0x20) {
            static constexpr std::string_view kShort[] = {"b", "t", "n", "", "f", "r"};
            if (u >= 8 && u <= 13 && u != 11) {
                out += '\\';
                out += kShort[u - 8];
            } else {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out += kHex[u >> 4];
                out += kHex[u & 15];
            }
        } else {
            out += c;
        }
    }
    out += '"';
}

/// Writes one object's fields in order, as JSON.stringify does
class Fields {
public:
    explicit Fields(std::string& out) : out_(out) { out_ += '{'; }
    ~Fields() { out_ += '}'; }
    Fields(const Fields&) = delete;
    Fields& operator=(const Fields&) = delete;

    void number(std::string_view name, double x) {
        key(name);
        out_ += std::isfinite(x) ? js::text(x) : "null";
    }
    void text(std::string_view name, std::string_view value) {
        key(name);
        quote(out_, value);
    }
    void flag(std::string_view name, bool value) {
        key(name);
        out_ += value ? "true" : "false";
    }
    void numbers(std::string_view name, const std::array<double, 4>& values) {
        key(name);
        out_ += '[';
        for (std::size_t i = 0; i < values.size(); i++) {
            out_ += i ? "," : "";
            out_ += std::isfinite(values[i]) ? js::text(values[i]) : "null";
        }
        out_ += ']';
    }
    void texts(std::string_view name, const std::array<std::string, 4>& values) {
        key(name);
        out_ += '[';
        for (std::size_t i = 0; i < values.size(); i++) {
            out_ += i ? "," : "";
            quote(out_, values[i]);
        }
        out_ += ']';
    }

private:
    std::string& out_;
    bool first_ = true;

    void key(std::string_view name) {
        out_ += std::exchange(first_, false) ? "" : ",";
        quote(out_, name);
        out_ += ':';
    }
};

} // namespace

HandlingCues handlingCues(const std::array<WheelSlip, 4>& slips) {
    const CarSlip s = carSlip(slips);
    return {.understeer = pastPeak(s.front) * clamp01((s.front - s.rear) / kBalanceSpan),
            .oversteer = pastPeak(s.rear) * clamp01((s.rear - s.front) / kBalanceSpan)};
}

ChassisAngles chassisAngles(const Quaternion& q) {
    // The world heights of the car's forward and right axes and of its up axis, each a unit long
    const double forwardY = 2.0 * (q.y * q.z - q.w * q.x);
    const double rightY = -2.0 * (q.x * q.y + q.w * q.z);
    const double upY = 1.0 - 2.0 * (q.x * q.x + q.z * q.z);
    return {.pitch = js::asin(js::max(-1.0, js::min(1.0, forwardY))), .roll = js::atan2(-rightY, upY)};
}

TelemetryCar telemetryCar(const CarData& car) {
    const double limiter = car.gearbox.limiter;
    return {.maxRpm = dialTop(car.model),
            .limiterRpm = limiter,
            .shiftRpm = js::min(car.revLights[1], limiter),
            .gearCount = static_cast<double>(car.gearbox.ratios.size())};
}

TelemetryIn telemetryIn(const DriveState& state, double lapLength) {
    TelemetryIn out;
    const CarPlace& place = state.place;
    out.speedKmh = js::max(0.0, place.forwards * 3.6);
    // The engine's speed: none while it is off and the motor drives alone
    out.rpm = state.motor && state.motor->alone ? 0.0 : js::round(state.engineRpm);
    out.gear = state.gear;
    // As the web's: the player's own pedals while they drive, the car's while the autopilot does
    out.throttle = state.autopilot || state.putBack ? state.throttle : state.pedals[0];
    out.brake = state.autopilot || state.putBack ? state.brake : state.pedals[1];
    out.steering = state.pose.steering;
    out.clutch = state.clutchGrip;
    // The web's car forgets them as it is put somewhere else, until its next step
    out.lateralG = state.placed ? -0.0 : state.pose.lateralG; // -0 as the web's -0 / g
    out.longitudinalG = state.placed ? 0.0 : state.pose.longitudinalG;
    out.chassisVerticalG = state.chassisG;
    // A car without a motor has the web's battery of one joule, always full
    out.ersBatteryPercent = state.motor ? state.motor->charge : 100.0;
    out.boosts = state.pose.boosts;
    out.drsOpen = state.flaps && state.flaps->open;
    out.aeroMode = out.drsOpen ? "X_MODE" : "Z_MODE";
    out.absActive = state.brakes < 0.98;
    out.tcActive = state.traction < 0.98;
    // The web's car keeps it to two places, which the packet then rounds to one
    out.fuelKg = js::round(state.fuel * 100.0) / 100.0;
    for (std::size_t i = 0; i < 4; i++) {
        const TyreReading& tyre = state.tyres[i];
        out.tyreTempC[i] = tyre.temp;
        out.tyrePsi[i] = tyre.psi;
        out.tyreWearPct[i] = tyre.wearPct;
        out.brakeTempC[i] = tyre.brake;
        out.slipRatios[i] = state.slips[i].ratio;
        out.travelMm[i] = state.travels[i];
        out.surfaces[i] = surfaceName(state.surfaces[i]);
        out.onKerb = out.onKerb || out.surfaces[i] == "kerb";
    }
    out.slips = state.slips;
    out.lap = state.times.lap;
    out.lapTimeMs = state.times.now;
    out.lastLapMs = state.times.last.value_or(kNothing);
    out.bestLapMs = state.times.best.value_or(kNothing);
    out.position = state.race != nullptr ? static_cast<double>(state.race->position) : kNothing;
    out.trackProgress = lapLength > 0.0 ? place.s / lapLength : kNothing;
    out.offTrack = place.offTrack;
    out.steeringTorque = state.steeringTorque;
    return out;
}

TelemetryPacket telemetryPacket(const TelemetryIn& t, const TelemetryExtra& extra) {
    const HandlingCues cues = handlingCues(t.slips);
    TelemetryPacket p;
    p.car = extra.car;
    p.track = extra.track;
    p.t = rounded(extra.nowMs, 0);
    p.speedKmh = rounded(t.speedKmh, 1);
    p.rpm = rounded(t.rpm, 0);
    p.maxRpm = rounded(extra.maxRpm, 0);
    p.limiterRpm = rounded(extra.limiterRpm, 0);
    p.shiftRpm = rounded(extra.shiftRpm, 0);
    p.gearCount = rounded(extra.gearCount, 0);
    p.gear = rounded(t.gear, 0);
    p.throttle = rounded(t.throttle, 3, 0.0, 1.0);
    p.brake = rounded(t.brake, 3, 0.0, 1.0);
    p.steer = rounded(t.steering, 3, -1.0, 1.0);
    p.clutch = rounded(t.clutch, 3, 0.0, 1.0);
    p.gLat = rounded(t.lateralG, 3);
    p.gLon = rounded(t.longitudinalG, 3);
    // The measured heave, not the aero load the cameras use: a motion rig plays this one
    p.gVert = rounded(std::isfinite(t.chassisVerticalG) ? t.chassisVerticalG : 1.0, 3);
    p.yawRate = rounded(extra.yawRate, 3);
    p.pitch = rounded(extra.pitch, 3);
    p.roll = rounded(extra.roll, 3);
    p.ersPct = rounded(t.ersBatteryPercent, 1, 0.0, 100.0);
    p.boost = t.boosts;
    p.drs = t.drsOpen;
    p.aeroMode = t.aeroMode;
    p.fuelKg = rounded(t.fuelKg, 1);
    p.tyreTempC = four(t.tyreTempC, 1);
    p.tyrePsi = four(t.tyrePsi, 1);
    p.tyreWearPct = four(t.tyreWearPct, 1, 0.0, 100.0);
    p.brakeTempC = four(t.brakeTempC, 1);
    p.wheelSlip = four(t.slipRatios, 3);
    p.suspTravelMm = four(t.travelMm, 1);
    p.surface = t.surfaces;
    p.lap = rounded(t.lap, 0);
    p.lapTimeMs = rounded(t.lapTimeMs, 0);
    p.lastLapMs = rounded(t.lastLapMs, 0);
    p.bestLapMs = rounded(t.bestLapMs, 0);
    p.position = rounded(t.position, 0);
    p.trackPos = rounded(t.trackProgress, 3, 0.0, 1.0);
    p.kerb = t.onKerb;
    p.offTrack = t.offTrack;
    p.abs = t.absActive;
    p.tc = t.tcActive;
    p.ffb = rounded(t.steeringTorque, 3, -1.0, 1.0);
    p.oversteerPct = rounded(cues.oversteer * 100.0, 1, 0.0, 100.0);
    p.understeerPct = rounded(cues.understeer * 100.0, 1, 0.0, 100.0);
    return p;
}

TelemetryPacket restingPacket(TelemetryPacket last, double nowMs) {
    last.t = rounded(nowMs, 0);
    last.speedKmh = 0.0;
    last.rpm = 0.0;
    last.gLat = 0.0;
    last.gLon = 0.0;
    last.gVert = 1.0;
    last.yawRate = 0.0;
    last.pitch = 0.0;
    last.roll = 0.0;
    last.wheelSlip = {};
    last.kerb = false;
    last.abs = false;
    last.tc = false;
    last.ffb = 0.0;
    last.oversteerPct = 0.0;
    last.understeerPct = 0.0;
    return last;
}

std::string telemetryJson(const TelemetryPacket& p) {
    std::string out;
    out.reserve(900);
    {
        Fields f(out);
        f.number("v", 1);
        f.text("car", p.car);
        f.text("track", p.track);
        f.number("t", p.t);
        f.number("speedKmh", p.speedKmh);
        f.number("rpm", p.rpm);
        f.number("maxRpm", p.maxRpm);
        f.number("limiterRpm", p.limiterRpm);
        f.number("shiftRpm", p.shiftRpm);
        f.number("gearCount", p.gearCount);
        f.number("gear", p.gear);
        f.number("throttle", p.throttle);
        f.number("brake", p.brake);
        f.number("steer", p.steer);
        f.number("clutch", p.clutch);
        f.number("gLat", p.gLat);
        f.number("gLon", p.gLon);
        f.number("gVert", p.gVert);
        f.number("yawRate", p.yawRate);
        f.number("pitch", p.pitch);
        f.number("roll", p.roll);
        f.number("ersPct", p.ersPct);
        f.flag("boost", p.boost);
        f.flag("drs", p.drs);
        f.text("aeroMode", p.aeroMode);
        f.number("fuelKg", p.fuelKg);
        f.numbers("tyreTempC", p.tyreTempC);
        f.numbers("tyrePsi", p.tyrePsi);
        f.numbers("tyreWearPct", p.tyreWearPct);
        f.numbers("brakeTempC", p.brakeTempC);
        f.numbers("wheelSlip", p.wheelSlip);
        f.numbers("suspTravelMm", p.suspTravelMm);
        f.texts("surface", p.surface);
        f.number("lap", p.lap);
        f.number("lapTimeMs", p.lapTimeMs);
        f.number("lastLapMs", p.lastLapMs);
        f.number("bestLapMs", p.bestLapMs);
        f.number("position", p.position);
        f.number("trackPos", p.trackPos);
        f.flag("kerb", p.kerb);
        f.flag("offTrack", p.offTrack);
        f.flag("abs", p.abs);
        f.flag("tc", p.tc);
        f.number("ffb", p.ffb);
        f.number("oversteerPct", p.oversteerPct);
        f.number("understeerPct", p.understeerPct);
    }
    return out;
}

TelemetryScheduler::TelemetryScheduler(double hz) : period_(1000.0 / (hz > 0.0 ? hz : 60.0)) {
    jitter_ = js::min(2.0, period_ * 0.15);
}

void TelemetryScheduler::reset() {
    active_ = false;
    due_.reset();
}

TelemetryScheduler::Action TelemetryScheduler::step(double nowMs, bool enabled, bool live) {
    if (!enabled) {
        reset();
        return Action::None;
    }
    if (!live) {
        due_.reset();
        return std::exchange(active_, false) ? Action::Resting : Action::None;
    }
    if (!due_ || nowMs < *due_ - period_ * 2.0) {
        active_ = true;
        due_ = nowMs + period_;
        return Action::Live;
    }
    if (nowMs < *due_ - jitter_)
        return Action::None;
    active_ = true;
    *due_ += period_;
    if (*due_ <= nowMs - jitter_)
        due_ = nowMs + period_;
    return Action::Live;
}

} // namespace lcd
