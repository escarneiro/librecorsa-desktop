#include "core/exact_math.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json json = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/v4_math_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return json;
}

double fromBits(const Json& hex) {
    return std::bit_cast<double>(
        static_cast<std::uint64_t>(std::stoull(hex.get<std::string>(), nullptr, 16)));
}

/// Equal to the last bit; any NaN is as good as another
bool same(double a, double b) {
    return std::isnan(a) ? std::isnan(b) : std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

} // namespace

TEST_CASE("exact maths: what physics V4's own library gives, to the last bit") {
    const std::map<std::string, double (*)(double)> one{
        {"sin", lcd::exact::sin},   {"cos", lcd::exact::cos},   {"tan", lcd::exact::tan},
        {"asin", lcd::exact::asin}, {"acos", lcd::exact::acos}, {"atan", lcd::exact::atan},
        {"exp", lcd::exact::exp},   {"ln", lcd::exact::log},    {"log10", lcd::exact::log10},
        {"sqrt", lcd::exact::sqrt}};
    const std::map<std::string, double (*)(double, double)> two{
        {"atan2", lcd::exact::atan2}, {"pow", lcd::exact::pow}, {"hypot", lcd::exact::hypot}};
    CHECK(reference().size() == one.size() + two.size());
    for (const auto& [name, cases] : reference().items()) {
        CAPTURE(name);
        REQUIRE(cases.size() >= 4096);
        int wrong = 0;
        for (const Json& c : cases) {
            const double got =
                c.size() == 2 ? one.at(name)(fromBits(c[0])) : two.at(name)(fromBits(c[0]), fromBits(c[1]));
            if (!same(got, fromBits(c.back())) && wrong++ < 3)
                FAIL_CHECK(c.dump() << " gives " << std::hexfloat << got);
        }
        CHECK(wrong == 0);
    }
}
