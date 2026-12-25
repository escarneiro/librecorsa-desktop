// The water on windscreens and visors, and the wipers, against the web's own code
// (tools/windscreen-reference.ts)
#include "sim/windscreen_water.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace glass_water {

using namespace lcd;
using Json = nlohmann::json;
using On = WindscreenWater::On;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(LCD_REPOSITORY "/native/tests/windscreen_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Vector3 vectorAt(const Json& from, std::size_t i = 0) {
    return {from[i].get<double>(), from[i + 1].get<double>(), from[i + 2].get<double>()};
}

/// The tool's one number for many
class Digest {
public:
    void add(float x) { now_ = (now_ ^ std::bit_cast<std::uint32_t>(x)) * 0x01000193U; }
    std::uint32_t now() const { return now_; }

private:
    std::uint32_t now_ = 0x811c9dc5U;
};

std::uint32_t digest(std::span<const GlassDrop> drops) {
    Digest out;
    for (const auto field : {&GlassDrop::x, &GlassDrop::y, &GlassDrop::radius, &GlassDrop::alongX,
                             &GlassDrop::alongY, &GlassDrop::pin})
        for (const GlassDrop& drop : drops)
            out.add(drop.*field);
    return out.now();
}

std::uint32_t digest(const GlassFilm& film) {
    Digest out;
    for (const std::uint32_t patch : film.patches()) {
        out.add(static_cast<float>(patch & 255U));
        out.add(static_cast<float>(patch >> 8U));
    }
    return out.now();
}

const std::map<std::string, WindscreenWater::Amount> kAmounts{{"low", WindscreenWater::Amount::low()},
                                                              {"medium", WindscreenWater::Amount::medium()},
                                                              {"high", WindscreenWater::Amount::high()}};

constexpr double kPerDegree = 3.14159265358979323846 / 180.0;

} // namespace glass_water
using namespace glass_water;

} // namespace

TEST_CASE("the rain turns the wipers' switch as in the web") {
    std::size_t rests = 0;
    for (const Json& drive : reference().at("switches")) {
        WiperSwitch wipers;
        for (const Json& f : drive) {
            wipers.advance(f[0].get<double>(), f[1].get<double>(), f[2].get<double>());
            CHECK(wipers.phase() == f[3].get<double>());
            CHECK(wipers.on() == (f[4].get<int>() == 1));
            rests += wipers.on() && wipers.phase() == 0.0;
        }
    }
    CHECK(rests > 50);
}

TEST_CASE("a car's usual wipers go as the web's") {
    for (const Json& c : reference().at("blades")) {
        const std::vector<WiperBlade> blades =
            usualWipers(c.at("classId").get<std::string>(), c.at("left").get<bool>());
        REQUIRE(blades.size() == c.at("pivots").size());
        for (std::size_t i = 0; i < blades.size(); i++) {
            CHECK(blades[i].pivot == c.at("pivots")[i].get<std::array<double, 2>>());
            CHECK(blades[i].inner == c.at("inner").get<double>());
            CHECK(blades[i].outer == c.at("outer").get<double>());
            for (const Json& at : c.at("at")) {
                CHECK(blades[i].degreesAt(at[0].get<double>()) == at[1].get<double>());
                CHECK(blades[i].strokeFrom(at[0].get<double>()) == at[2].get<double>());
            }
        }
    }
}

TEST_CASE("a windscreen dries as the web's") {
    for (const Json& d : reference().at("drying")) {
        const GlassDrying dries = glassDrying(d[0].get<double>());
        CHECK(dries.drops == d[1].get<double>());
        CHECK(dries.film == d[2].get<double>());
    }
}

TEST_CASE("the water on the glass is the web's, drop for drop") {
    for (const Json& drive : reference().at("drives")) {
        const std::string quality = drive.at("quality").get<std::string>();
        const std::string carClass = drive.at("classId").get<std::string>();
        CAPTURE(quality);
        CAPTURE(carClass);
        WindscreenWater water;
        water.set(kAmounts.at(quality));
        if (const Json& g = drive.at("glass"); !g.is_null()) {
            const auto reach = g.at("reach").get<std::array<double, 4>>();
            water.setGlass(WindscreenWater::Glass{reach[1] - reach[0], reach[3] - reach[2],
                                                  vectorAt(g.at("across")), vectorAt(g.at("up")),
                                                  usualWipers(carClass, drive.at("left").get<bool>())});
        }
        std::size_t wetFrames = 0;
        std::size_t most = 0;
        std::size_t n = 0;
        for (const Json& f : drive.at("frames")) {
            CAPTURE(n);
            n++;
            const auto value = [&](std::size_t i) { return f[i].get<double>(); };
            WindscreenWater::Frame frame;
            frame.seconds = value(0);
            frame.rain = value(1);
            frame.spray = value(2);
            frame.wiperPhase = value(3);
            frame.on = static_cast<On>(f[4].get<int>());
            frame.body = placement(vectorAt(f, 5), {value(8), value(9), value(10), value(11)});
            frame.aspect = drive.at("aspect").get<double>();
            water.advance(frame);
            const bool shown = f[12].get<int>() == 1;
            REQUIRE((water.on() != On::Nothing) == shown);
            CHECK(water.changed() == (f[25].get<int>() == 1));
            CHECK(water.sides().wet == value(21));
            CHECK(water.sides().slid == value(22));
            CHECK(water.sides().stretch == value(23));
            if (!shown)
                continue;
            wetFrames++;
            most = std::max(most, water.drops().size());
            REQUIRE(water.drops().size() == f[13].get<std::size_t>());
            if (!water.drops().empty()) {
                const GlassDrop& drop = water.drops()[f[15].get<std::size_t>()];
                REQUIRE(drop.x == f[16].get<float>());
                REQUIRE(drop.y == f[17].get<float>());
                REQUIRE(drop.radius == f[18].get<float>());
            }
            REQUIRE(digest(water.drops()) == f[14].get<std::uint32_t>());
            CHECK(water.ahead() == std::min(value(24), 1.0 / kAmounts.at(quality).pace));
            if (frame.on != On::Windscreen)
                continue;
            REQUIRE(digest(water.film()) == f[19].get<std::uint32_t>());
            CHECK(water.film().wettest() == value(20));
            const WindscreenWater::BladeNow& blade = water.bladesNow()[0];
            CHECK(blade.strokeFrom * kPerDegree == value(26));
            CHECK(blade.degrees * kPerDegree == value(27));
            CHECK(blade.pace == doctest::Approx(value(28)).epsilon(1e-12));
        }
        CHECK(wetFrames > n / 4);
        CHECK(most > (carClass == "f1" ? 20U : 200U));
        water.clear();
        CHECK(water.drops().empty());
        CHECK(water.sides().wet == 0.0);
    }
}

TEST_CASE("a blade wipes what it crosses, beside its pivot and to both sides") {
    struct Made {
        double beside;
        /// Of its pivot
        double height;
        double sweep;
    };
    // The last one dips below its pivot, which is on the glass
    for (const auto& [beside, height, sweep] :
         {Made{0.0, -0.05, 55.0}, Made{0.25, -0.05, 55.0}, Made{-0.2, -0.05, 55.0}, Made{0.0, 0.45, 118.0}}) {
        CAPTURE(beside);
        CAPTURE(height);
        const double inner = height > 0.0 ? 0.1 : 0.4;
        WiperBlade blade{{0.5, height}, inner, 0.95, beside, 90.0, sweep};
        // Over to the left, to the right and back
        for (int k = 0; k <= 64; k++)
            blade.swing.push_back(std::sin(2.0 * 3.14159265358979323846 * k / 64.0));
        CHECK(blade.turns().size() == 2);
        CHECK(blade.degreesAt(1.0) == doctest::Approx(90.0));
        CHECK(blade.travel() == doctest::Approx(4.0 * sweep));
        constexpr double kWide = 1.4;
        constexpr double kTall = 0.7;
        WindscreenWater water;
        water.set(WindscreenWater::Amount::high());
        water.setGlass(WindscreenWater::Glass{kWide, kTall, {1.0, 0.0, 0.0}, {0.0, 0.6, -0.8}, {blade}});
        WindscreenWater::Frame frame;
        frame.on = On::Windscreen;
        frame.seconds = 1.0 / 60.0;
        frame.rain = 1.0;
        frame.body = placement({}, {});
        for (int i = 0; i < 240; i++)
            water.advance(frame);
        // A stroke in a moment, in which next to nothing falls
        frame.rain = 0.0;
        for (int k = 1; k <= 40; k++) {
            frame.wiperPhase = k / 40.0 * 0.999;
            frame.seconds = 1e-4;
            water.advance(frame);
        }
        frame.seconds = 1.0 / 60.0;
        water.advance(frame);
        // Where the blade's line was at every moment
        constexpr int kMoments = 2880;
        std::vector<std::array<double, 2>> lines;
        for (int k = 0; k <= kMoments; k++) {
            const double angle = blade.degreesAt(k / static_cast<double>(kMoments)) * kPerDegree;
            lines.push_back({std::cos(angle), std::sin(angle)});
        }
        const auto crossed = [&](double x, double y, double within) {
            const double dx = x - 0.5 * kWide;
            const double dy = y - height * kTall;
            const double far = std::hypot(dx, dy);
            return far > inner * kTall + within && far < 0.95 * kTall - within &&
                   std::ranges::any_of(
                       lines,
                       [&](const std::array<double, 2>& way) {
                           return dx * way[0] + dy * way[1] > 0.0 &&
                                  std::abs(dy * way[0] - dx * way[1] - beside * kTall) < 0.0008;
                       });
        };
        std::size_t inside = 0;
        std::size_t outside = 0;
        for (const GlassDrop& drop : water.drops())
            // Behind it are only the traces it leaves
            (drop.radius > 0.0009F && crossed(drop.x, drop.y, 0.02) ? inside : outside)++;
        CHECK(inside < 3);
        CHECK(outside > 100);
        const GlassFilm& film = water.film();
        std::size_t dry = 0;
        std::size_t wrong = 0;
        for (std::size_t j = 0; j < film.rows(); j++)
            for (std::size_t i = 0; i < film.columns(); i++) {
                const double x = (static_cast<double>(i) + 0.5) * kWide / static_cast<double>(film.columns());
                const double y = (static_cast<double>(j) + 0.5) * kTall / static_cast<double>(film.rows());
                const bool wet = (film.patches()[j * film.columns() + i] & 255U) > 2;
                if (crossed(x, y, 0.03)) {
                    dry++;
                    wrong += wet;
                }
            }
        CHECK(dry > 300);
        CHECK(wrong == 0);
        // And the rest is still wet
        CHECK(water.film().wettest() > 0.3);
    }
}

TEST_CASE("drops grow and run only so far") {
    // So small a glass that they soon run into each other
    GlassDrops glass(GlassDrops::On::Windscreen, 50, 0.05, 0.05);
    for (int i = 0; i < 400; i++)
        glass.step(1e-6, 1.0, 1.5, {0.0, 0.0, 0.0}, nullptr);
    float largest = 0.0F;
    for (const GlassDrop& drop : glass.drops())
        largest = std::max(largest, drop.radius);
    CHECK(largest == doctest::Approx(0.0068).epsilon(1e-4));
    // In a gale, on the glass and on a visor
    for (const auto& [on, limit] :
         {std::pair{GlassDrops::On::Windscreen, 1.6}, std::pair{GlassDrops::On::Visor, 3.2}}) {
        GlassDrops blown(on, 50, 1.0, 1.0);
        blown.step(1e-4, 40.0, 1.0, {0.0, 0.0, 200.0}, nullptr);
        double fastest = 0.0;
        for (const GlassDrop& drop : blown.drops())
            fastest = std::max(
                fastest, std::hypot(static_cast<double>(drop.alongX), static_cast<double>(drop.alongY)));
        CHECK(fastest >= limit * 0.999);
        // It wanders a little to the side as well
        CHECK(fastest < limit * 1.02);
    }
}
