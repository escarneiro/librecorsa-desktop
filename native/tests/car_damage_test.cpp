#include "hud/damage_words.hpp"
#include "sim/car_damage.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

/// What hits break against the web's own code, to the last bit (tools/car-damage-reference.ts)
namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(LCD_REPOSITORY "/native/tests/car_damage_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

std::string text(lcd::DamagePull pull) {
    return pull == lcd::DamagePull::Left ? "left" : pull == lcd::DamagePull::Right ? "right" : "";
}

Json seen(const std::optional<lcd::DamageReading>& d) {
    if (!d)
        return nullptr;
    Json out{d->front, d->rear, d->left, d->right};
    for (const std::size_t w : lcd::kDamageOrder)
        out.push_back(d->suspension[w]);
    for (const std::size_t w : lcd::kDamageOrder)
        out.push_back(d->punctured[w] ? 1 : 0);
    out.push_back(d->overall);
    out.push_back(d->out ? 1 : 0);
    out.push_back(text(d->pull));
    return out;
}

Json words(const lcd::DamageAlert& alert, bool open) {
    const lcd::hud::DamageAlertWords w = lcd::hud::damageAlertWords(alert, open);
    return {{"badge", w.badge},
            {"text", w.title},
            {"detail", w.detail},
            {"icon", w.puncture ? "puncture" : "damage"}};
}

} // namespace

TEST_CASE("made-up hits break what they break in the web") {
    constexpr std::array zones{"front", "rear", "left", "right"};
    constexpr std::array kinds{"terminal", "puncture", "steering", "suspension", "front", "rear", "side"};
    constexpr std::array corners{"fl", "fr", "rl", "rr"};
    std::size_t alerts = 0;
    for (const Json& car : reference().at("cars")) {
        std::size_t rolled = 0;
        lcd::CarDamage damage([&] { return car.at("chances").at(rolled++).get<double>(); }, car["size"][0],
                              car["size"][1]);
        damage.level = lcd::damageLevelNamed(car["level"].get<std::string>());
        lcd::DamageAlerts notices;
        CHECK(damage.effects().power == 1.0);
        for (const Json& step : car.at("steps")) {
            if (step.contains("repaired"))
                damage.repair();
            const Json& h = step["hit"];
            const auto report = damage.hit({.left = h[0], .forward = h[1], .speed = h[2], .wall = h[3] == 1});
            CHECK(damage.pristine() == step["new"].get<bool>());
            REQUIRE(report.has_value() == !step["report"].is_null());
            if (report)
                CHECK(Json{report->severity, zones[static_cast<std::size_t>(report->zone)],
                           report->puncture ? 1 : 0, report->out ? 1 : 0} == step["report"]);
            const lcd::VehicleDamage e = damage.effects();
            Json effects{e.frontDownforce, e.rearDownforce, e.drag};
            for (const std::size_t w : lcd::kDamageOrder)
                effects.push_back(e.grip[w]);
            for (const std::size_t w : lcd::kDamageOrder)
                effects.push_back(e.toe[w]);
            effects.push_back(e.power);
            REQUIRE(effects == step["effects"]);
            const std::optional<lcd::DamageReading> now = damage.reading();
            REQUIRE(seen(now) == step["seen"]);

            if (step.contains("ms")) {
                const std::optional<lcd::DamageAlert> alert = notices.update(now, step["ms"]);
                REQUIRE(alert.has_value() == step.contains("alert"));
                if (alert) {
                    alerts++;
                    const Json& a = step["alert"];
                    CHECK(a["kind"] == kinds[static_cast<std::size_t>(alert->kind)]);
                    CHECK(a["critical"] == alert->critical);
                    CHECK(a["corner"] == (alert->wheel ? corners[*alert->wheel] : ""));
                    CHECK(a["pull"] == text(alert->pull));
                    CHECK(a["words"] == Json{words(*alert, true), words(*alert, false)});
                }
            }
            if (now)
                CHECK(step["worst"] ==
                      Json{lcd::hud::worstPart(*now, true), lcd::hud::worstPart(*now, false)});
        }
        CHECK(rolled == car.at("chances").size());
    }
    CHECK(alerts > 400);
}

TEST_CASE("a car that begins to pull says so once a front wheel is bent by 18 %") {
    const auto pulls = [](double left, double right) {
        lcd::DamageAlerts notices;
        notices.update(std::nullopt, 0.0);
        lcd::DamageReading now;
        now.suspension = {left, right, 0.0, 0.0};
        now.overall = 0.15;
        now.pull = lcd::DamagePull::Left;
        const auto alert = notices.update(now, 100.0);
        return alert && alert->kind == lcd::DamageAlert::Kind::Steering;
    };
    CHECK(pulls(0.18, 0.05));
    CHECK(pulls(0.05, 0.19));
    CHECK(!pulls(0.17, 0.17));
}
