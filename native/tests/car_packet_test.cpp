#include "content/js_json.hpp"
#include "net/car_packet.hpp"
#include "net/driver_code.hpp"
#include "net/packet_numbers.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

// Cars' packets next to the web version's own (tools/car-packet-reference.ts)

namespace {

using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;
using Result = lcd::net::DecodedPacket::Result;

const Json& reference() {
    static const Json all = [] {
        // (LCD_CAR_PACKET_REFERENCE: another file's, such as one made with WIDE=1)
        const char* other = std::getenv("LCD_CAR_PACKET_REFERENCE");
        const std::string file =
            other != nullptr ? other : LCD_REPOSITORY "/native/tests/car_packet_reference.json";
        std::ifstream in(file, std::ios::binary);
        REQUIRE_MESSAGE(in, file);
        return Json::parse(in);
    }();
    return all;
}

Bytes unhex(const std::string& text) {
    Bytes out;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        std::uint8_t byte = 0;
        std::from_chars(text.data() + i, text.data() + i + 2, byte, 16);
        out.push_back(byte);
    }
    return out;
}
std::string hex(const Bytes& bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t b : bytes) {
        out += kDigits[b >> 4U];
        out += kDigits[b & 15U];
    }
    return out;
}
std::string bits(double x) {
    std::array<char, 17> out{};
    const std::uint64_t v = std::isnan(x) ? 0x7ff8000000000000U : std::bit_cast<std::uint64_t>(x);
    return {out.data(), std::to_chars(out.data(), out.data() + out.size(), v, 16).ptr};
}
double number(const std::string& text) {
    std::uint64_t v = 0;
    std::from_chars(text.data(), text.data() + text.size(), v, 16);
    return std::bit_cast<double>(v);
}
std::vector<std::string> split(const std::string& text, char at) {
    std::vector<std::string> out(1);
    for (const char c : text)
        if (c == at)
            out.emplace_back();
        else
            out.back() += c;
    return out;
}
std::optional<std::string> maybe(const Json& v) {
    return v.is_null() ? std::nullopt : std::optional(v.get<std::string>());
}

/// As the tool's `said`
Json said(const lcd::net::CarPacket& p) {
    Json out{{"peer", p.peer}, {"n", p.number}, {"code", p.info.code}, {"col", p.info.colour}};
    std::string values = bits(p.at) + "," + bits(p.delay.value_or(-1.0));
    const auto add = [&values](const auto& all) {
        for (const double v : all)
            values += "," + bits(v);
    };
    add(p.position);
    add(p.turn);
    add(p.velocity);
    add(p.spin);
    add(std::array{p.steering, p.throttle, p.brake});
    add(p.wheelSpeeds);
    add(std::array{p.along, p.speedKmh});
    out["v"] = values;
    for (const bool flag : {p.hazard, p.flashing, p.inPits, p.offTrack})
        out["f"] = (out.contains("f") ? out["f"].get<std::string>() : std::string()) + (flag ? "1" : "0");
    if (p.info.livery)
        out["liv"] = *p.info.livery;
    else if (p.info.saidNoLivery)
        out["liv"] = nullptr;
    if (const auto& own = p.info.ownColours)
        out["own"] = own->primary + "," + own->secondary + "," + own->accent;
    if (p.info.name)
        out["name"] = *p.info.name;
    if (p.info.vehicle)
        out["car"] = *p.info.vehicle;
    if (p.info.track)
        out["trk"] = *p.info.track;
    if (const auto& r = p.info.race) {
        std::string race = r->race + "|" + bits(r->distance);
        const auto one = [&race](std::optional<double> v) {
            race += "|" + (v ? bits(*v) : std::string("-"));
        };
        one(r->finish);
        one(r->laps ? std::optional<double>(*r->laps) : std::nullopt);
        one(r->best);
        one(r->last);
        one(r->penalty);
        race += "|" + r->compound.value_or("-") + "|" +
                (r->lapsAtTimeUp ? std::to_string(*r->lapsAtTimeUp) : "-") + "|" + (r->retired ? "1" : "0");
        out["race"] = race;
    }
    return out;
}

/// The other way round
lcd::net::CarPacket packetOf(const Json& from) {
    lcd::net::CarPacket p;
    p.peer = from.at("peer");
    p.number = from.contains("n") ? from.at("n").get<std::uint32_t>() : 0;
    const std::vector<std::string> values = split(from.at("v"), ',');
    std::size_t at = 0;
    const auto take = [&](auto& into) {
        for (double& v : into)
            v = number(values.at(at++));
    };
    std::array<double, 2> when{};
    take(when);
    p.at = when[0];
    if (when[1] != -1.0)
        p.delay = when[1];
    take(p.position);
    take(p.turn);
    take(p.velocity);
    take(p.spin);
    std::array<double, 3> feet{};
    take(feet);
    p.steering = feet[0];
    p.throttle = feet[1];
    p.brake = feet[2];
    take(p.wheelSpeeds);
    std::array<double, 2> last{};
    take(last);
    p.along = last[0];
    p.speedKmh = last[1];
    const std::string flags = from.at("f");
    p.hazard = flags[0] == '1';
    p.flashing = flags[1] == '1';
    p.inPits = flags[2] == '1';
    p.offTrack = flags[3] == '1';
    p.info.code = from.at("code");
    p.info.colour = from.at("col");
    if (from.contains("liv")) {
        p.info.livery = maybe(from.at("liv"));
        p.info.saidNoLivery = from.at("liv").is_null();
    }
    if (from.contains("own")) {
        const std::vector<std::string> own = split(from.at("own"), ',');
        p.info.ownColours = lcd::net::LiveryColours{own.at(0), own.at(1), own.at(2)};
    }
    const auto text = [&](const char* key) {
        return from.contains(key) ? std::optional(from.at(key).get<std::string>()) : std::nullopt;
    };
    p.info.name = text("name");
    p.info.vehicle = text("car");
    p.info.track = text("trk");
    if (from.contains("race")) {
        const std::vector<std::string> r = split(from.at("race"), '|');
        const auto v = [&r](std::size_t i) {
            return r.at(i) == "-" ? std::nullopt : std::optional(number(r.at(i)));
        };
        lcd::net::RaceProgress race;
        race.race = r.at(0);
        race.distance = *v(1);
        race.finish = v(2);
        if (v(3))
            race.laps = static_cast<int>(*v(3));
        race.best = v(4);
        race.last = v(5);
        race.penalty = v(6);
        if (r.at(7) != "-")
            race.compound = r.at(7);
        if (r.at(8) != "-")
            race.lapsAtTimeUp = std::stoi(r.at(8));
        race.retired = r.at(9) == "1";
        p.info.race = race;
    }
    return p;
}

} // namespace

TEST_CASE("a car's packet is written as the web version writes it") {
    CHECK(reference().at("protocol") == lcd::net::kProtocol);
    std::size_t checked = 0;
    for (const Json& one : reference().at("written")) {
        CAPTURE(one.at("in").dump());
        const lcd::net::CarPacket packet = packetOf(one.at("in"));
        const std::string ours = hex(lcd::net::encodePacket(packet, one.at("info")));
        // (Text cut within a pair is half a character there, which the web sends as its escape: here it is
        // U+FFFD)
        if (one.at("in").dump().find("\xef\xbf\xbd") != std::string::npos)
            continue;
        CHECK(ours == one.at("out").get<std::string>());
        checked++;
    }
    CHECK(checked > 100);
    // Values at their limits and past them, as nobody has checked them yet
    for (const Json& one : reference().at("edges")) {
        CAPTURE(one.at("in").dump());
        CHECK(hex(lcd::net::encodePacket(packetOf(one.at("in")), true)) == one.at("out").get<std::string>());
    }
}

TEST_CASE("a packet from outside is read, checked or refused as the web version does") {
    lcd::net::CarInfoMemory memory;
    std::map<std::string, std::size_t> kinds;
    for (const Json& one : reference().at("read")) {
        CAPTURE(one.dump());
        const Bytes bytes = unhex(one.at("b"));
        const lcd::net::DecodedPacket got = lcd::net::decodePacket(bytes, memory);
        const std::string reason = got.result == Result::Good            ? "good"
                                   : got.result == Result::OtherProtocol ? "version"
                                   : got.result == Result::Malformed     ? "malformed"
                                   : got.result == Result::Unknown       ? "no-info"
                                                                         : "unusable";
        kinds[reason]++;
        CHECK(reason == one.value("r", "good"));
        if (got.result != Result::Good || !one.contains("p"))
            continue;
        CHECK(said(got.packet) == one.at("p"));
        CHECK(got.brought.has_value() == (one.at("info") == 1));
        if (got.brought)
            memory.keep(got.packet.peer, *got.brought);
    }
    for (const char* kind : {"good", "version", "malformed", "no-info", "unusable"})
        CHECK_MESSAGE(kinds[kind] > 2, kind);
}

TEST_CASE("what a car said of itself is kept, but never of more than 64 cars") {
    lcd::net::CarInfoMemory memory;
    const auto called = [](const char* code) {
        lcd::net::CarInfo info;
        info.code = code;
        return info;
    };
    CHECK(memory.of("a") == nullptr);
    memory.keep("a", called("AAA"));
    memory.keep("a", called("BBB"));
    REQUIRE(memory.of("a") != nullptr);
    CHECK(memory.of("a")->code == "BBB");
    for (int i = 0; i < 63; i++)
        memory.keep("id" + std::to_string(i), {});
    CHECK(memory.of("a") != nullptr);
    // One that is known changes nothing, one more clears it
    memory.keep("id3", called("CCC"));
    CHECK(memory.of("a") != nullptr);
    memory.keep("more", {});
    CHECK(memory.of("a") == nullptr);
    CHECK(memory.of("more") != nullptr);
    memory.forget("more");
    CHECK(memory.of("more") == nullptr);
}

TEST_CASE("a driver's id in a room") {
    CHECK(lcd::net::isPeerId("peer_a-Z09"));
    CHECK(lcd::net::isPeerId(std::string(64, 'a')));
    CHECK_FALSE(lcd::net::isPeerId(std::string(65, 'a')));
    for (const char* bad : {"", "a b", "a.b", "é", "a/b", "a@b", "a[b", "a`b", "a{b", "a:b"})
        CHECK_FALSE_MESSAGE(lcd::net::isPeerId(bad), bad);
}

TEST_CASE("several cars' packets in one message, as the web version's") {
    std::vector<Bytes> messages;
    for (const Json& one : reference().at("messages"))
        messages.push_back(unhex(one));
    for (const Json& one : reference().at("bundles")) {
        std::vector<Bytes> packets;
        for (const Json& i : one.at("in"))
            packets.push_back(i.get<int>() < 0 ? Bytes(static_cast<std::size_t>(-i.get<int>()))
                                               : messages.at(i.get<std::size_t>()));
        const std::vector<Bytes> got = lcd::net::encodeBundles(packets);
        REQUIRE(got.size() == one.at("out").size());
        for (std::size_t i = 0; i < got.size(); i++) {
            CHECK(got[i].size() <= lcd::net::kLongestBundle);
            if (one.at("out")[i].is_number())
                CHECK(got[i].size() == one.at("out")[i].get<std::size_t>());
            else
                CHECK(hex(got[i]) == one.at("out")[i].get<std::string>());
        }
    }
    for (const Json& one : reference().at("opened")) {
        CAPTURE(one.dump());
        const Bytes bytes = unhex(one.at("b"));
        CHECK(lcd::net::isBundle(bytes) == one.at("is").get<bool>());
        std::vector<std::size_t> lengths;
        for (const auto& packet : lcd::net::packetsIn(bytes))
            lengths.push_back(packet.size());
        CHECK(Json(lengths) == one.at("n"));
    }
}

TEST_CASE("short numbers and turns have the web version's bits") {
    for (const Json& one : reference().at("halves")) {
        CAPTURE(one.dump());
        CHECK(lcd::net::toHalf(number(one[0])) == one[1].get<std::uint16_t>());
    }
    std::uint32_t hash = 0x811c9dc5U;
    for (std::uint32_t i = 0; i < 65536; i++)
        for (const char c : bits(lcd::net::fromHalf(static_cast<std::uint16_t>(i))))
            hash = (hash ^ static_cast<std::uint8_t>(c)) * 0x01000193U;
    CHECK(hash == reference().at("halfHash").get<std::uint32_t>());
    for (const Json& one : reference().at("turns")) {
        CAPTURE(one.dump());
        const std::vector<std::string> parts = split(one[0], ',');
        const std::uint32_t packed =
            lcd::net::packTurn({number(parts[0]), number(parts[1]), number(parts[2]), number(parts[3])});
        CHECK(packed == one[1].get<std::uint32_t>());
        std::string back;
        for (const double v : lcd::net::unpackTurn(packed))
            back += (back.empty() ? "" : ",") + bits(v);
        CHECK(back == one[2].get<std::string>());
    }
}

TEST_CASE("drivers' three letters are the web version's") {
    for (const Json& one : reference().at("letters")) {
        CAPTURE(one.dump());
        CHECK(lcd::net::driverCode(maybe(one[0]), maybe(one[1]), one[2].get<std::string>()) ==
              one[3].get<std::string>());
    }
    for (const Json& one : reference().at("lists")) {
        CAPTURE(one.dump());
        std::vector<lcd::net::CodeEntry> drivers;
        for (const Json& driver : one[0])
            drivers.push_back({driver[0], maybe(driver[1]), maybe(driver[2])});
        Json got = Json::array();
        for (const auto& [id, code] : lcd::net::ownCodes(drivers))
            got.push_back({id, code});
        CHECK(got == one[1]);
    }
}

TEST_CASE("JSON nested without end is refused, not followed") {
    CHECK(lcd::js::parseJson(std::u16string(900, u'[') + std::u16string(900, u']')).has_value());
    CHECK_FALSE(lcd::js::parseJson(std::u16string(100000, u'[') + std::u16string(100000, u']')).has_value());
}
