// Finding which axis is a wheel's rim, a pedal or a handbrake: frame by frame against the web version's own
// calibrator (tests/axis_calibration_reference.json, from tools/axis-calibration-reference.ts), and what only
// matters here, axes that haven't said anything and gamepads, with made-up devices
#include "input/axis_calibration.hpp"
#include "input/controls.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <string>
#include <vector>

using namespace lcd;

namespace {

using Json = nlohmann::json;
using Stage = AxisCalibration::Stage;

WheelPart partOf(const std::string& id) {
    for (const WheelPart part : kWheelParts)
        if (id == idOf(part))
            return part;
    FAIL("no such part: ", id);
    return WheelPart::Steer;
}

InputDevice device(std::uint32_t id, const std::string& key, const std::string& name,
                   const std::vector<double>& axes) {
    InputDevice d;
    d.id = id;
    d.name = name;
    d.vendor = static_cast<std::uint16_t>(std::stoi(key.substr(0, 4), nullptr, 16));
    d.product = static_cast<std::uint16_t>(std::stoi(key.substr(5), nullptr, 16));
    for (const double v : axes)
        d.axes.push_back({v, true});
    return d;
}

/// The axis at these values, one a frame of 20 ms, from its rest on
std::optional<AxisCalibration::Result> moved(AxisCalibration& calibration, InputDevice d, std::size_t axis,
                                             const std::vector<double>& values, double& nowMs) {
    for (const double v : values) {
        d.axes[axis] = {v, true};
        if (const auto out = calibration.update({d}, nowMs += 20.0))
            return out;
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("the axis that moves is found, and its ends, as the web version's calibrator finds them") {
    std::ifstream in(std::string(LCD_REPOSITORY) + "/native/tests/axis_calibration_reference.json");
    REQUIRE(in);
    const Json reference = Json::parse(in);
    int rims = 0;
    int pedals = 0;
    int saved = 0;
    int none = 0;
    int run = 0;
    for (const Json& r : reference["runs"]) {
        CAPTURE(run);
        run++;
        const WheelPart part = partOf(r["target"]);
        // The other parts' axes, on whichever parts
        WheelAxes own;
        std::vector<WheelPart> others;
        for (const WheelPart other :
             {WheelPart::Handbrake, WheelPart::Clutch, WheelPart::Brake, WheelPart::Throttle})
            if (other != part)
                others.push_back(other);
        for (std::size_t i = 0; i < r["exclude"].size(); i++)
            own.pedal(others.at(i)) = WheelAxis{r["exclude"][i]["key"], r["exclude"][i]["axis"], 0.0, 1.0};
        std::vector<InputDevice> devices;
        for (const Json& d : r["devices"])
            devices.push_back(device(static_cast<std::uint32_t>(devices.size() + 1), d["key"], d["name"],
                                     d["rests"].get<std::vector<double>>()));

        AxisCalibration calibration(part, own);
        CHECK_FALSE(calibration.update(devices, 0.0));
        CHECK(calibration.stage() == Stage::Rest);
        calibration.proceed();
        REQUIRE_FALSE(calibration.update(devices, 0.0));
        std::optional<AxisCalibration::Result> result;
        for (const Json& f : r["frames"]) {
            CAPTURE(f);
            REQUIRE_FALSE(result);
            for (std::size_t d = 0; d < devices.size(); d++)
                for (std::size_t i = 0; i < devices[d].axes.size(); i++)
                    devices[d].axes[i].value = f["axes"][d][i];
            result = calibration.update(devices, f["t"]);
            REQUIRE(calibration.meter() == f["meter"].get<double>());
            REQUIRE((calibration.stage() == Stage::Locked) == (f["stage"] == "locked"));
            if (f["save"] && !result) {
                result = calibration.save();
                saved += result.has_value();
            }
        }
        const Json& expected = r["result"];
        REQUIRE(result.has_value() == !expected.is_null());
        if (!result) {
            none++;
        } else if (part == WheelPart::Steer) {
            rims++;
            CHECK(std::get<WheelRim>(*result) ==
                  WheelRim{expected["key"], expected["axis"], expected["center"], expected["invert"]});
        } else {
            pedals++;
            CHECK(std::get<WheelAxis>(*result) ==
                  WheelAxis{expected["key"], expected["axis"], expected["idle"], expected["full"]});
        }
    }
    CHECK(rims > 30);
    CHECK(pedals > 20);
    CHECK(saved > 5);
    CHECK(none > 30);
}

TEST_CASE("a pedal that hadn't said where it rests is measured from where it comes back to") {
    // The system's made-up lowest value: for this pedal the floor
    InputDevice pedals = device(7, "0eb7:0001", "Pedals", {-1.0, -1.0});
    pedals.axes[0].heard = pedals.axes[1].heard = false;
    double nowMs = 0.0;
    AxisCalibration brake(WheelPart::Brake, {});
    brake.proceed();
    CHECK_FALSE(brake.update({pedals}, nowMs));
    CHECK(brake.meter() == 0.0);
    // Its first word comes on the way down
    CHECK_FALSE(moved(brake, pedals, 0, {0.7, 0.2, -0.6, -0.95, -0.95}, nowMs));
    CHECK(brake.stage() == Stage::Locked);
    // Past its first word, and only once it stands still
    CHECK_FALSE(moved(brake, pedals, 0, {0.0, 0.5, 0.9, 0.98}, nowMs));
    const auto rests = moved(brake, pedals, 0, std::vector<double>(20, 0.985), nowMs);
    REQUIRE(rests);
    CHECK(std::get<WheelAxis>(*rests) == WheelAxis{"0eb7:0001", 0, 0.985, -0.95});
    CHECK(nowMs == doctest::Approx(9 * 20.0 + 300.0));

    // A hundredth of the way is a sensor's noise, a little more is a pedal still on its way
    for (const double step : {0.0099, 0.0104}) {
        CAPTURE(step);
        pedals.axes[0] = {-1.0, false};
        AxisCalibration slow(WheelPart::Brake, {});
        slow.proceed();
        CHECK_FALSE(slow.update({pedals}, nowMs));
        CHECK_FALSE(moved(slow, pedals, 0, {0.2, -0.9, 0.9}, nowMs));
        std::vector<double> way;
        for (int i = 0; i < 20; i++)
            way.push_back(i % 2 == 0 ? 0.9 + step : 0.9);
        CHECK(moved(slow, pedals, 0, way, nowMs).has_value() == (step < 0.01));
    }

    // One that had is done at once, at a quarter of its way
    pedals.axes[0] = {1.0, true};
    AxisCalibration known(WheelPart::Brake, {});
    known.proceed();
    CHECK_FALSE(known.update({pedals}, nowMs));
    CHECK_FALSE(moved(known, pedals, 0, {0.0, -1.0, 0.4}, nowMs));
    const auto now = moved(known, pedals, 0, {0.6}, nowMs);
    REQUIRE(now);
    CHECK(std::get<WheelAxis>(*now) == WheelAxis{"0eb7:0001", 0, 1.0, -1.0});
}

TEST_CASE("a gamepad's sticks, and what is plugged in meanwhile, are no wheel") {
    InputDevice pad = device(1, "054c:05c4", "Pad", std::vector<double>(6, 0.0));
    pad.gamepad = true;
    InputDevice wheel = device(2, "1234:5678", "Wheel", {0.05});
    AxisCalibration rim(WheelPart::Steer, {});
    rim.proceed();
    CHECK_FALSE(rim.update({pad, wheel}, 0.0));
    InputDevice late = device(3, "1234:5679", "Another", {0.0});
    CHECK_FALSE(rim.update({pad, wheel, late}, 10.0));
    pad.axes[0].value = -1.0;
    late.axes[0].value = 1.0;
    for (double t = 20.0; t < 1000.0; t += 20.0)
        REQUIRE_FALSE(rim.update({pad, wheel, late}, t));
    CHECK(rim.meter() == 0.0);
    wheel.axes[0].value = -0.3;
    CHECK_FALSE(rim.update({pad, wheel, late}, 1000.0));
    CHECK_FALSE(rim.update({pad, wheel, late}, 1250.0));
    const auto found = rim.update({pad, wheel, late}, 1251.0);
    REQUIRE(found);
    CHECK(std::get<WheelRim>(*found) == WheelRim{"1234:5678", 0, 0.05, false});
    // The rim is never saved by hand
    CHECK_FALSE(rim.save());
}

TEST_CASE("a pedal's own axis may be measured again, the rim's is left alone") {
    WheelAxes own;
    own.steer = WheelRim{"0eb7:0001", 0, 0.0, false};
    own.throttle = WheelAxis{"0eb7:0001", 1, 1.0, -1.0};
    const InputDevice pedals = device(7, "0eb7:0001", "Pedals", {0.0, 1.0});
    double nowMs = 0.0;
    AxisCalibration again(WheelPart::Throttle, own);
    again.proceed();
    CHECK_FALSE(again.update({pedals}, nowMs));
    CHECK_FALSE(moved(again, pedals, 0, {0.5, 1.0, 1.0}, nowMs));
    CHECK(again.stage() == Stage::Act);
    CHECK_FALSE(moved(again, pedals, 1, {0.0, -0.9}, nowMs));
    // Unplugged, it reads as let go: what it reached is kept
    const auto gone = again.update({}, nowMs + 20.0);
    REQUIRE(gone);
    CHECK(std::get<WheelAxis>(*gone) == WheelAxis{"0eb7:0001", 1, 1.0, -0.9});
}
