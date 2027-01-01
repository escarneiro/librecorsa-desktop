// The computer drivers' plans on V4 against upstream's lc-ai (revision 10): the AI track, its projections,
// the cars' limits, speed and drive plans, one made a little at a time, the line within a car's lock and the
// speeds beside the line, on three made-up circuits; what water leaves of each car's grip, its rubber's grip
// in the wet, and its g-g-v table measured on its own physics, all as tests/v4_plans_reference.json (from
// `native/tools/v4-reference plans CARS`) has them, to the bit.
#include "core/exact_math.hpp"
#include "tests/v4_grid_walls.hpp"
#include "tests/v4_reference.hpp"
#include "tests/v4_rows.hpp"
#include "v4/world/lock_line.hpp"
#include "v4/world/wet_plan.hpp"
#include "v4/world/world.hpp"

#include <cstdio>
#include <memory>
#include <string>

namespace {

using namespace lcd;
using namespace lcd::v4test;

constexpr std::uint64_t kSeed = 0xcbf2'9ce4'8422'2325ULL;

std::string hash(const std::vector<double>& xs) {
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(fold(kSeed, xs)));
    return out;
}

const Json& reference() {
    static const Json r = readReference("v4_plans_reference.json");
    return r;
}

const Json& cars() {
    static const Json c = readReference("v4_cars_reference.json")["cars"];
    return c;
}

void sameNumbers(const Json& expected, const std::vector<double>& actual, const std::string& what) {
    std::size_t at = 0;
    INFO(what);
    const bool same = sameList(nums(expected), actual, at);
    INFO("first differing at " << at);
    CHECK(same);
}

Json planRow(const v4::DrivePlan& p) {
    return Json::array({hash(p.n), hash(p.v), hash(p.vOpen), hash(p.vExpected), hash(p.kappa), hash(p.dnds)});
}

void samePlan(const Json& expected, const v4::DrivePlan& p, const std::string& what) {
    INFO(what);
    for (std::size_t k = 0; k < 6; k++) {
        INFO("array " << k);
        CHECK(expected[k].get<std::string>() == planRow(p)[k].get<std::string>());
    }
    CHECK(bits(num(expected[6]), p.lapS));
    CHECK(bits(num(expected[7]), p.limits.lockKappa));
}

std::vector<double> limitsRow(const v4::CarLimits& l) {
    std::vector<double> xs{l.lockKappa, l.maxKappa(), l.topSpeedMs()};
    for (const double v : {0.0, 7.0, 15.0, 31.5, 55.0, 85.0, 97.0}) {
        for (const double g : {6.0, 9.81, 14.0}) {
            xs.push_back(l.lateral(v, g));
            xs.push_back(l.braking(v, g));
        }
        xs.push_back(l.traction(v));
    }
    return xs;
}

/// The car alone on flat ground, as the tool's `car_world`
std::unique_ptr<v4::World> carWorld(const std::string& name, double waterMm) {
    auto w = std::make_unique<v4::World>(std::make_shared<WorldFlat>(), nullptr);
    w->registerCarJson(70, cars()[name].dump());
    w->spawnCar(0, 70, 0.0, 0.0, 0.0, 0.0, 20.0);
    w->setWaterMm(waterMm);
    return w;
}

struct Limits {
    std::string name;
    v4::CarLimits dry;
    v4::CarLimits given;
};

const std::vector<Limits>& allLimits() {
    static const std::vector<Limits> all = [] {
        std::vector<Limits> out;
        for (const auto& [name, _] : cars().items()) {
            auto w = carWorld(name, 0.0);
            const v4::VehiclePhysics& v = w->cars()[0].vehicle;
            const v4::GgvTable* t4 = v4::ggvTableV4(name);
            const v4::GgvTable& table = t4 != nullptr ? *t4 : v4::ggvTableOrDefault(name);
            out.push_back({name, v4::CarLimits(table, 0.97).withLockOf(v.config).withFullPullOut(true),
                           *v4::CarLimits::forConfig(v.config, name, 1.03)});
        }
        return out;
    }();
    return all;
}

v4::AiTrack trackOf(const Json& c, const v4::WallQuery* walls) {
    std::vector<v4::CenterlineSample> samples;
    for (const Json& s : c["samples"])
        samples.push_back({num(s[0]), num(s[1]), num(s[2]), num(s[3]), num(s[4]), s[5].get<int>() == 1,
                           s[6].get<int>() == 1});
    std::optional<v4::AiTrack> t = v4::AiTrack::fromCenterline(samples, num(c["lengthM"]));
    REQUIRE(t);
    t->keepOffBarriers(c["walls"].get<bool>() ? walls : nullptr);
    return std::move(*t);
}

} // namespace

TEST_CASE("physics V4: the computer's track, as upstream's AI reads it") {
    const GridWalls walls(reference()["walls"]);
    for (const Json& c : reference()["circuits"]) {
        const std::string name = c["name"];
        INFO(name);
        const v4::AiTrack t = trackOf(c, &walls);
        const Json& tr = c["track"];
        CHECK(t.n == tr["n"].get<std::size_t>());
        CHECK(bits(num(tr["ds"]), t.ds));
        std::vector<double> kl(t.kerbL.begin(), t.kerbL.end());
        std::vector<double> kr(t.kerbR.begin(), t.kerbR.end());
        const std::vector<const std::vector<double>*> arrays{
            &t.x,     &t.y,    &t.z,     &t.tx,    &t.tz, &t.rx, &t.rz,   &t.kappa,
            &t.width, &t.bank, &t.slope, &t.vcurv, &kl,   &kr,   &t.cutL, &t.cutR};
        for (std::size_t k = 0; k < arrays.size(); k++) {
            INFO("array " << k);
            CHECK(tr["hashes"][k].get<std::string>() == hash(*arrays[k]));
        }
        std::size_t row = 0;
        for (std::size_t i = 0; i < t.n; i += 37, row++)
            sameNumbers(tr["some"][row], {t.x[i], t.kappa[i], t.slope[i], t.vcurv[i], t.cutL[i], t.cutR[i]},
                        "point " + std::to_string(i));
        const Json& proj = c["projections"];
        std::size_t r = 0;
        for (std::uint32_t k = 0; k < 60; k++) {
            const double s = t.lengthM * static_cast<double>(k) / 60.0 + 0.37;
            const double off = 9.0 * exact::sin(static_cast<double>(k) * 1.7) + (k % 11 == 0 ? 40.0 : 0.0);
            const v4::Vec3 at = t.worldPos(s, off);
            const double x = k == 7 ? std::numeric_limits<double>::quiet_NaN() : at.x;
            for (const std::optional<double> hint : {std::optional<double>{}, std::optional<double>{s - 3.0},
                                                     std::optional<double>{s + 0.5 * t.lengthM}}) {
                const v4::TrackProjection p = t.project(x, at.z, hint);
                sameNumbers(proj[r++],
                            {p.s, p.lateralM, p.tx, p.tz, p.rx, p.rz, p.width, p.bank, p.kappa, p.slope},
                            "projection " + std::to_string(k));
            }
            sameNumbers(proj[r++],
                        {at.x, at.y, at.z, t.headingRad(s), t.wrap(s - 2.0 * t.lengthM),
                         t.deltaS(s, s + 0.7 * t.lengthM)},
                        "place " + std::to_string(k));
        }
        std::vector<double> values;
        for (int i = 0; i < 333; i++)
            values.push_back(exact::sin(static_cast<double>(i) * 0.05));
        CHECK(c["resampled"].get<std::string>() == hash(v4::resamplePeriodic(values, t)));
    }
    sameNumbers(reference()["air"],
                {v4::circuitAirDensityAt(0.0, 27.0), v4::circuitAirDensityAt(350.0, 12.0),
                 v4::circuitAirDensityAt(2200.0, 35.0), v4::circuitAirDensityAt(-20.0, -5.0)},
                "air");
}

TEST_CASE("physics V4: the computer's plans, lock lines and speeds beside the line") {
    const GridWalls walls(reference()["walls"]);
    const std::vector<Limits>& limits = allLimits();
    for (const Json& c : reference()["circuits"]) {
        const std::string name = c["name"];
        INFO(name);
        const v4::AiTrack t = trackOf(c, &walls);
        std::vector<double> wavy(t.n);
        for (std::size_t i = 0; i < t.n; i++)
            wavy[i] = 0.3 * (0.5 * t.width[i] - 2.0) * exact::sin(static_cast<double>(i) * 0.031);
        const std::vector<double> zero(t.n, 0.0);
        REQUIRE(c["cars"].size() == limits.size());
        for (std::size_t k = 0; k < limits.size(); k++) {
            const Json& e = c["cars"][k];
            const Limits& l = limits[k];
            INFO(l.name);
            REQUIRE(e["car"].get<std::string>() == l.name);
            CHECK(e["ownTable"].get<bool>() == (v4::ggvTableV3(l.name) != nullptr));
            samePlan(e["plans"][0], v4::DrivePlan(t, zero, l.dry), "on the line");
            samePlan(e["plans"][1], v4::DrivePlan(t, zero, l.given.withFullPullOut(false)), "given");
            auto line = std::make_shared<const v4::DrivePlan>(t, wavy, l.dry);
            samePlan(e["plans"][2], *line, "wavy");
            CHECK(e["open"].get<std::string>() == hash(v4::openSpeeds(t, l.dry, v4::pathGeometry(t, wavy))));
            v4::PlanWork work(line, l.given.withFullPullOut(false));
            std::uint32_t goes = 0;
            std::optional<v4::DrivePlan> made;
            while (!made) {
                goes++;
                made = work.goOn(t, 1000);
            }
            samePlan(e["work"], *made, "a little at a time");
            CHECK(e["goes"].get<std::uint32_t>() == goes);
            const std::optional<v4::LockLine> locked = v4::lineWithin(t, zero, l.dry);
            REQUIRE(e["locked"].is_null() == !locked);
            if (locked) {
                CHECK(e["locked"]["line"].get<std::string>() == hash(locked->line));
                CHECK(bits(num(e["locked"]["lockKappa"]), locked->lockKappa));
                std::vector<double> some;
                for (std::size_t i = 0; i < locked->line.size(); i += 11)
                    some.push_back(locked->line[i]);
                sameNumbers(e["locked"]["some"], some, "the line within the lock");
                v4::CarLimits lent = l.dry;
                lent.lockKappa = locked->lockKappa;
                samePlan(e["locked"]["plan"], v4::DrivePlan(t, locked->line, lent), "within the lock");
            }
            const v4::BesideSpeeds beside(t, *line, [&](double s) {
                const double half = 0.5 * t.at(t.width, s);
                return std::pair{t.at(t.cutL, s) - half, half - t.at(t.cutR, s)};
            });
            std::vector<double> shares;
            for (std::uint32_t q = 0; q < 40; q++) {
                const double s = t.lengthM * static_cast<double>(q) / 40.0 + 1.3;
                for (const double off : {-7.0, -4.1, -1.5, -0.6, 0.0, 0.2, 1.5, 2.9, 6.0, 9.5})
                    shares.push_back(beside.at(s, off));
            }
            CHECK(e["beside"].get<std::string>() == hash(shares));
            sameNumbers(e["besideSome"], std::vector<double>(shares.begin(), shares.begin() + 40), "beside");
        }
    }
}

TEST_CASE("physics V4: each car's limits, on water, and measured on its own physics") {
    const std::vector<Limits>& limits = allLimits();
    REQUIRE(reference()["cars"].size() == limits.size());
    for (std::size_t k = 0; k < limits.size(); k++) {
        const Json& e = reference()["cars"][k];
        const Limits& l = limits[k];
        INFO(l.name);
        REQUIRE(e["car"].get<std::string>() == l.name);
        sameNumbers(e["limits"], limitsRow(l.dry), "limits");
        sameNumbers(e["given"], limitsRow(l.given), "given");
        {
            auto w = carWorld(l.name, 0.0);
            const v4::VehiclePhysics& v = w->cars()[0].vehicle;
            std::size_t row = 0;
            for (const auto [water, wear] :
                 {std::pair{0.0, 0.0}, {0.3, 0.0}, {1.1, 0.25}, {2.5, 0.0}, {5.0, 1.0}}) {
                const v4::WetShare share = v4::wetShareOf(v, *l.dry.table, water, wear);
                std::vector<double> xs;
                for (const double s : {0.0, 4.0, 10.0, 33.0, 71.5, 100.0, 130.0}) {
                    xs.push_back(share.lateral(s));
                    xs.push_back(share.braking(s));
                }
                const v4::CarLimits wet = l.dry.onWater(share.ofIt(0.9));
                xs.insert(xs.end(), {wet.lateral(40.0, 9.81), wet.braking(40.0, 9.81), wet.traction(40.0),
                                     wet.traction(12.0)});
                sameNumbers(e["wet"][row++], xs, "water " + std::to_string(water));
            }
        }
        {
            auto w = carWorld(l.name, 1.4);
            std::vector<v4::VehicleInputs> inp(v4::kMaxGridCars);
            std::vector<double> grips;
            for (int s = 0; s < 600; s++) {
                inp[0].throttle = s < 300 ? 0.6 : 0.0;
                inp[0].brake = s < 300 ? 0.0 : 0.5;
                w->step(inp);
                if (s % 100 == 99)
                    grips.push_back(v4::rubberGrip(w->cars()[0].vehicle));
            }
            sameNumbers(e["rubberGrip"], grips, "rubber's grip");
        }
        v4::World w(std::make_shared<WorldFlat>(), nullptr);
        w.registerCarJson(71, cars()[l.name]["config"].dump());
        const Json measured = Json::parse(w.carLimitsJson(71, "{}"));
        for (const char* key : {"speedsMs", "latG", "brakeG", "accelG"})
            sameNumbers(e["measured"][key], nums(measured[key]), std::string("measured ") + key);
        const auto own = w.ownLimits(71);
        REQUIRE(own);
        CHECK(own->second == 1);
        CHECK(own->first->table.speedsMs.size() == e["measured"]["speedsMs"].size());
        const Json given = Json::parse(w.carLimitsJson(
            71,
            R"({"speedsMs":[10,30,60],"latG":[1.1,1.4,2.2],"brakeG":[1.2,1.5,2.0],"accelG":[0.7,0.4,-0.1]})"));
        CHECK(given == e["givenTable"]);
        CHECK(w.ownLimits(71)->second == 2);
        std::size_t r = 0;
        for (const char* bad : {R"({"speedsMs":[10,5],"latG":[1,1],"brakeG":[1,1],"accelG":[1,1]})",
                                R"({"speedsMs":[10,20],"latG":[1,0],"brakeG":[1,1],"accelG":[1,1]})",
                                R"({"speedsMs":[10,20],"latG":[1,1]})", R"({"what":1})", "[]"}) {
            INFO(bad);
            bool refused = false;
            try {
                w.carLimitsJson(71, bad);
            } catch (const std::runtime_error&) {
                refused = true;
            }
            CHECK(refused == e["refused"][r++].get<bool>());
        }
        CHECK(w.ownLimits(71)->second == 2);
        auto model = carWorld(l.name, 0.0);
        CHECK_THROWS_AS(model->carLimitsJson(70, "{}"), std::runtime_error);
        CHECK(e["refusedWithId"].get<bool>());
    }
}
