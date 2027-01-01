// Physics V4's world against upstream's `SimWorld` (`lc-ai`, revision 10): cars together on flat ground
// between two barriers, each scene the world's calls at set steps and each car's inputs in pieces, as
// tests/v4_world_reference.json (from `native/tools/v4-reference world CARS`) carries them. Each step every
// car's state and what the world keeps beside it go into one running hash, which every ten steps must be the
// Rust's, to the bit; then the rows kept, then the contact incidents.
#include "tests/v4_reference.hpp"
#include "tests/v4_rows.hpp"
#include "v4/world/world.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>

namespace {

using namespace lcd;
using namespace lcd::v4test;

/// The reference's barriers, in its 4 m grid: `near` as upstream's `TrackWallQuery` answers
class GridWalls final : public v4::WallQuery {
public:
    explicit GridWalls(const Json& w)
        : minX_(w["minX"].get<double>()), minZ_(w["minZ"].get<double>()), nx_(w["nx"].get<std::uint32_t>()),
          nz_(w["nz"].get<std::uint32_t>()) {
        for (const Json& x : w["segments"])
            segments_.push_back(x.get<float>());
        for (const Json& x : w["cellStart"])
            cellStart_.push_back(x.get<std::uint32_t>());
        for (const Json& x : w["cellSegs"])
            cellSegs_.push_back(x.get<std::uint32_t>());
    }
    std::span<const float> segments() const override { return segments_; }
    std::size_t near(double x, double z, double radius, std::span<int> out) const override {
        if (segments_.empty())
            return 0;
        const double r2 = radius * radius;
        const auto cell = [](double v, double lo, std::uint32_t n) {
            return std::min(static_cast<double>(n) - 1.0, std::max(0.0, std::floor((v - lo) / 4.0)));
        };
        const double cx0 = cell(x - radius, minX_, nx_);
        const double cx1 = cell(x + radius, minX_, nx_);
        const double cz0 = cell(z - radius, minZ_, nz_);
        const double cz1 = cell(z + radius, minZ_, nz_);
        if (std::isnan(cx0) || std::isnan(cx1) || std::isnan(cz0) || std::isnan(cz1))
            return 0;
        std::size_t count = 0;
        for (auto cz = static_cast<std::size_t>(cz0); cz <= static_cast<std::size_t>(cz1); cz++) {
            for (auto cx = static_cast<std::size_t>(cx0); cx <= static_cast<std::size_t>(cx1); cx++) {
                const std::size_t c = cz * nx_ + cx;
                for (std::size_t k = cellStart_[c]; k < cellStart_[c + 1]; k++) {
                    const std::size_t i = cellSegs_[k];
                    const std::size_t o = i * 6;
                    const double ax = segments_[o];
                    const double az = segments_[o + 1];
                    const double dx = static_cast<double>(segments_[o + 2]) - ax;
                    const double dz = static_cast<double>(segments_[o + 3]) - az;
                    const double len2 = dx * dx + dz * dz;
                    const double t =
                        len2 > 0.0 ? std::min(1.0, std::max(0.0, ((x - ax) * dx + (z - az) * dz) / len2))
                                   : 0.0;
                    const double ex = ax + t * dx - x;
                    const double ez = az + t * dz - z;
                    if (ex * ex + ez * ez > r2)
                        continue;
                    const int id = static_cast<int>(i);
                    if (std::find(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(count), id) !=
                        out.begin() + static_cast<std::ptrdiff_t>(count))
                        continue;
                    if (count >= out.size())
                        return count;
                    out[count++] = id;
                }
            }
        }
        return count;
    }

private:
    std::vector<float> segments_;
    double minX_;
    double minZ_;
    std::uint32_t nx_;
    std::uint32_t nz_;
    std::vector<std::uint32_t> cellStart_;
    std::vector<std::uint32_t> cellSegs_;
};

/// What the world keeps beside the car, in the order of the Rust tool's `slot_row`
std::vector<double> slotRow(const v4::CarSlot& s) {
    const v4::CarDamage& d = s.damage;
    std::vector<double> o{d.front, d.rear, d.left, d.right};
    o.insert(o.end(), d.suspension.begin(), d.suspension.end());
    for (const bool p : d.punctured)
        o.push_back(b(p));
    o.insert(o.end(),
             {b(d.terminal), static_cast<double>(d.version), static_cast<double>(s.contactSteps),
              b(s.contact), b(s.retired), s.odometerM, s.wallContactS, static_cast<double>(s.recoveries)});
    o.insert(o.end(), {static_cast<double>(s.trackLimits.wheelOffMask), b(s.trackLimits.allFourOff)});
    const v4::EnergyRules& e = s.energy;
    o.insert(o.end(), {b(e.earned), b(e.active), static_cast<double>(e.activations), b(e.inUse),
                       b(e.boostLatched), b(e.autoNow), b(e.motorPush)});
    if (s.control)
        o.insert(o.end(), {static_cast<double>(s.control->mode), static_cast<double>(s.control->spins),
                           b(s.control->needsMarshal)});
    else
        o.insert(o.end(), {-1.0, 0.0, 0.0});
    if (s.aids)
        o.insert(o.end(), {s.aids->activity().tcCut, s.aids->activity().absCut});
    else
        o.insert(o.end(), {-1.0, -1.0});
    o.push_back(s.lastSteer);
    const v4::WakeSampleV4& w = s.vehicle.v4Wake;
    o.insert(o.end(), {w.dragMultiplier, w.frontDownforceMultiplier, w.rearDownforceMultiplier,
                       w.coolingAirflowMultiplier, w.wakeIntensity, w.sprayIntensity});
    return o;
}

std::vector<std::vector<double>> rowsOf(v4::World& world) {
    std::vector<std::vector<double>> out;
    for (v4::CarSlot& s : world.cars()) {
        std::vector<double> r = rowOf(s.vehicle, 0.0);
        const std::vector<double> extra = slotRow(s);
        r.insert(r.end(), extra.begin(), extra.end());
        out.push_back(std::move(r));
    }
    return out;
}

void call(v4::World& world, const Json& c) {
    const auto f = [&](std::size_t i) { return c[i].get<double>(); };
    const auto place = [&](std::size_t i) { return c[i].get<std::size_t>(); };
    const auto text = [&](std::size_t i) { return c[i].get<std::string>(); };
    const std::string name = c[1].get<std::string>();
    if (name == "damage")
        world.setDamageLevel(place(2), text(3));
    else if (name == "tyres")
        world.setTyresJson(place(2), text(3));
    else if (name == "surface")
        world.setTrackSurfaceJson(text(2));
    else if (name == "evolution")
        world.initTrackEvolution(f(2), f(3));
    else if (name == "sky")
        world.setSky(f(2), f(3), f(4), f(5));
    else if (name == "wind")
        world.setWind(f(2), f(3));
    else if (name == "water")
        world.setWaterMm(f(2));
    else if (name == "realism")
        world.setSimRealismJson(text(2));
    else if (name == "weather")
        world.setWeatherJson(place(2), text(3));
    else if (name == "fuelUse")
        world.setFuelUse(place(2), c[3].get<bool>());
    else if (name == "raceFuel")
        world.setRaceFuel(place(2), std::pair<double, bool>{f(3), c[4].get<bool>()});
    else if (name == "aids")
        world.setDriverAidsJson(place(2), text(3));
    else if (name == "live")
        world.setLiveControlsJson(place(2), text(3));
    else if (name == "aero")
        world.setAeroJson(place(2), text(3));
    else if (name == "overtaking")
        world.setOvertakingRules(place(2), text(3));
    else if (name == "session")
        world.setRaceSessionJson(place(2), text(3));
    else if (name == "control")
        world.setRaceControlJson(place(2), text(3));
    else if (name == "buttons")
        world.setEnergyButtons(place(2), {c[3].get<bool>(), c[4].get<bool>()});
    else if (name == "startRace")
        world.startRace(c[2].get<std::uint32_t>(), c[3].get<std::uint32_t>());
    else
        FAIL("no call " << name);
}

struct Scene {
    std::vector<std::uint64_t> hashes;
    std::vector<std::pair<std::uint64_t, std::vector<std::vector<double>>>> rows;
    std::vector<v4::ContactIncident> incidents;
};

Scene run(const Json& cars, const Json& walls, const Json& s, std::uint64_t steps, std::uint64_t hashEvery,
          bool everyRow = false) {
    v4::World world(std::make_shared<WorldFlat>(), std::make_shared<GridWalls>(walls));
    std::vector<std::string> names;
    for (const auto& [name, _] : cars.items())
        names.push_back(name);
    const auto codeOf = [&](const std::string& name) {
        return 60u + static_cast<std::uint32_t>(std::find(names.begin(), names.end(), name) - names.begin());
    };
    const auto at = [&](std::uint64_t step) {
        for (const Json& c : s["calls"])
            if (c[0].get<std::uint64_t>() == step)
                call(world, c);
    };
    for (const Json& car : s["cars"])
        world.registerCarJson(codeOf(car[0].get<std::string>()), cars[car[0].get<std::string>()].dump());
    at(0);
    for (const Json& car : s["cars"])
        world.spawnCar(car[1].get<std::size_t>(), codeOf(car[0].get<std::string>()), car[2].get<double>(),
                       0.0, car[3].get<double>(), car[4].get<double>(), car[5].get<double>());
    Scene out;
    std::uint64_t hash = 0xcbf2'9ce4'8422'2325ULL;
    const auto keep = [&](std::uint64_t step, const std::vector<std::vector<double>>& now) {
        for (const std::vector<double>& r : now)
            hash = fold(hash, r);
        if (step > 0 && step % hashEvery == 0)
            out.hashes.push_back(hash);
        if (everyRow || step <= 1 || step % 500 == 0)
            out.rows.emplace_back(step, now);
    };
    keep(0, rowsOf(world));
    std::array<v4::VehicleInputs, v4::kMaxGridCars> vin{};
    for (std::uint64_t step = 1; step <= steps; step++) {
        at(step);
        vin.fill({});
        for (const Json& p : s["inputs"]) {
            const Json* piece = nullptr;
            for (const Json& q : p[1])
                if (q[0].get<double>() <= static_cast<double>(step - 1))
                    piece = &q;
            REQUIRE(piece != nullptr);
            v4::VehicleInputs& in = vin[p[0].get<std::size_t>()];
            in.throttle = (*piece)[1].get<double>();
            in.brake = (*piece)[2].get<double>();
            in.steer = (*piece)[3].get<double>();
            if (piece->size() > 4) {
                const auto n = [&](std::size_t i) { return (*piece)[i].get<double>(); };
                v4::DriverDevices d;
                d.steer = n(3);
                d.padSteer = n(4);
                d.kbSteer = n(5);
                d.steerLeft = n(6);
                d.steerRight = n(7);
                d.rim = n(8) != 0.0;
                world.setDriverDevices(p[0].get<std::size_t>(), d);
            }
        }
        world.step(vin);
        keep(step, rowsOf(world));
    }
    out.incidents = world.incidents();
    return out;
}

/// The first number of `got` that differs from the reference's rows `rows` (every kept step), or none
void firstDifference(const Json& rows, const Scene& got) {
    for (std::size_t k = 0; k < rows.size() && k < got.rows.size(); k++) {
        const Json& cars_ = rows[k]["rows"];
        for (std::size_t c = 0; c < cars_.size(); c++) {
            std::size_t off = 0;
            const std::vector<double> expected = nums(cars_[c]);
            if (!sameList(expected, got.rows[k].second[c], off)) {
                const std::vector<double>& mine = got.rows[k].second[c];
                std::string more;
                for (std::size_t i = off, n = 0; i < expected.size(); i++)
                    if (!bits(expected[i], mine[i]) &&
                        (n < 12 || i >= kBody + 4 * kWheel ||
                         (i >= kBody && (i - kBody) % kWheel < 40 && n < 60))) {
                        more += " " +
                                (i < kBody + 4 * kWheel ? placeOf(i)
                                                        : "slot " + std::to_string(i - kBody - 4 * kWheel)) +
                                "=" + full(expected[i]) + "/" + full(mine[i]) + ";";
                        n++;
                    }
                MESSAGE(more);
                const std::string where = off < kBody + 4 * kWheel
                                              ? placeOf(off)
                                              : "slot " + std::to_string(off - kBody - 4 * kWheel);
                FAIL("step " << got.rows[k].first << ", car " << c << ", " << where << ": "
                             << full(expected[off]) << " against " << full(got.rows[k].second[c][off]));
            }
        }
    }
    MESSAGE("no number differs");
}

} // namespace

// LCD_V4_WORLD_TRACE=FILE, a `world-trace CARS SCENE` of the tool (every step's rows): the first number that
// differs
TEST_CASE("physics V4: the world's trace") {
    const char* file = std::getenv("LCD_V4_WORLD_TRACE");
    if (file == nullptr)
        return;
    std::ifstream in(file);
    REQUIRE(in);
    const Json s = Json::parse(in);
    const Json ref = readReference("v4_world_reference.json");
    const Json cars = readReference("v4_cars_reference.json")["cars"];
    const Scene got = run(cars, ref["walls"], s, ref["steps"].get<std::uint64_t>(), 10, true);
    firstDifference(s["rows"], got);
}

TEST_CASE("physics V4: cars together in the world, as upstream's") {
    const Json ref = readReference("v4_world_reference.json");
    const Json cars = readReference("v4_cars_reference.json")["cars"];
    const auto steps = ref["steps"].get<std::uint64_t>();
    const auto every = ref["hashEvery"].get<std::uint64_t>();
    for (const Json& s : ref["scenes"]) {
        const std::string name = s["name"].get<std::string>();
        CAPTURE(name);
        const Scene got = run(cars, ref["walls"], s, steps, every);
        // The first hash that differs, then the first kept row at or after it, names the number
        const Json& hashes = s["hashes"];
        REQUIRE(got.hashes.size() == hashes.size());
        std::size_t firstOff = hashes.size();
        for (std::size_t k = 0; k < hashes.size() && firstOff == hashes.size(); k++)
            if (hex(got.hashes[k]) != hashes[k].get<std::string>())
                firstOff = k;
        const Json& rows = s["rows"];
        REQUIRE(got.rows.size() == rows.size());
        for (std::size_t k = 0; k < rows.size(); k++) {
            const std::uint64_t step = rows[k]["step"].get<std::uint64_t>();
            REQUIRE(got.rows[k].first == step);
            const Json& cars_ = rows[k]["rows"];
            REQUIRE(got.rows[k].second.size() == cars_.size());
            for (std::size_t c = 0; c < cars_.size(); c++) {
                std::size_t off = 0;
                const std::vector<double> expected = nums(cars_[c]);
                const bool same = sameList(expected, got.rows[k].second[c], off);
                if (!same) {
                    const std::string where = off < kBody + 4 * kWheel
                                                  ? placeOf(off)
                                                  : "slot " + std::to_string(off - kBody - 4 * kWheel);
                    FAIL_CHECK("step " << step << ", car " << c << ", " << where << ": "
                                       << full(off < expected.size() ? expected[off] : 0.0) << " against "
                                       << full(off < got.rows[k].second[c].size() ? got.rows[k].second[c][off]
                                                                                  : 0.0));
                }
                REQUIRE(same);
            }
        }
        CHECK_MESSAGE(firstOff == hashes.size(),
                      "hash " << firstOff << " (step " << (firstOff + 1) * every << ") differs");
        const Json& inc = s["incidents"];
        REQUIRE(got.incidents.size() == inc.size());
        for (std::size_t k = 0; k < inc.size(); k++) {
            CHECK(got.incidents[k].step == inc[k][0].get<std::uint64_t>());
            CHECK(got.incidents[k].a == inc[k][1].get<unsigned>());
            CHECK(got.incidents[k].b == inc[k][2].get<unsigned>());
            CHECK(bits(num(inc[k][3]), got.incidents[k].impactMs));
            CHECK(bits(num(inc[k][4]), got.incidents[k].sM));
        }
    }
}
