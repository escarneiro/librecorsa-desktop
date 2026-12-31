#include "net/car_packet.hpp"

#include "content/js_json.hpp"
#include "core/jsmath.hpp"
#include "net/driver_code.hpp"
#include "net/packet_numbers.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

// Ported from the web version's src/lib/net/state-codec.ts, and src/lib/net/wire.ts's sanitizePacket and
// sanitizeRace. Both are one here: what is seldom sent is checked as it is read

namespace lcd::net {

namespace {

constexpr std::uint8_t kHazard = 1;
constexpr std::uint8_t kHasRace = 2;
constexpr std::uint8_t kHasInfo = 4;
constexpr std::uint8_t kFlashing = 1;
constexpr std::uint8_t kInPits = 2;
constexpr std::uint8_t kOffTrack = 4;
constexpr std::size_t kFixedBytes = 63;

/// A bundle's first byte, which no version gets as high as
constexpr std::uint8_t kBundleMark = 0xfb;
constexpr std::size_t kBundleHeader = 3;
constexpr std::size_t kMostInBundle = 64;
constexpr std::size_t kMostRemembered = 64;

/// No circuit reaches further (m)
constexpr double kFurthest = 100'000.0;
constexpr int kMostLaps = 99;

constexpr std::array<std::string_view, 6> kCompounds{"supersoft", "soft",         "medium",
                                                     "hard",      "intermediate", "wet"};
constexpr std::array<std::string_view, 30> kVehicles{"lc26",
                                                     "lc25",
                                                     "f12026-car",
                                                     "amg-gt3",
                                                     "liana",
                                                     "mtr-496r",
                                                     "lc-lmdh",
                                                     "nissan-r33-jgtc",
                                                     "nissan-r32-jtcc",
                                                     "bmw-m1-procar",
                                                     "vw-scirocco-gtx",
                                                     "chaparral-2d",
                                                     "chaparral-2d-67",
                                                     "porsche-934-rsr",
                                                     "copa-montana",
                                                     "f1-2007",
                                                     "cat04",
                                                     "bmw-m6-gt3",
                                                     "mx5-gt4",
                                                     "aston-vantage-gte",
                                                     "porsche-911-rsr",
                                                     "ferrari-488-gte",
                                                     "nissan-gtr-gt1",
                                                     "lc-gt3",
                                                     "zonda-c12r",
                                                     "ligier-jsp4",
                                                     "audi-r8-hit",
                                                     "oreca-07",
                                                     "vanwall-680",
                                                     "ka100"};

// ---- Bytes, the lowest first ----

class Out {
public:
    void u8(std::uint32_t v) { bytes_.push_back(static_cast<std::uint8_t>(v & 0xffU)); }
    void u16(std::uint32_t v) {
        u8(v);
        u8(v >> 8U);
    }
    void u32(std::uint32_t v) {
        u16(v);
        u16(v >> 16U);
    }
    void f32(double v) { u32(std::bit_cast<std::uint32_t>(static_cast<float>(v))); }
    void f64(double v) {
        const auto bits = std::bit_cast<std::uint64_t>(v);
        u32(static_cast<std::uint32_t>(bits));
        u32(static_cast<std::uint32_t>(bits >> 32U));
    }
    void half(double v) { u16(toHalf(v)); }
    void text(std::string_view v) { bytes_.insert(bytes_.end(), v.begin(), v.end()); }
    void all(std::span<const std::uint8_t> v) { bytes_.insert(bytes_.end(), v.begin(), v.end()); }
    std::vector<std::uint8_t> done() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

/// Reads at places the caller has made sure of
class In {
public:
    explicit In(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
    std::uint32_t u8(std::size_t at) const { return bytes_[at]; }
    std::uint32_t u16(std::size_t at) const { return u8(at) | (u8(at + 1) << 8U); }
    std::uint32_t u32(std::size_t at) const { return u16(at) | (u16(at + 2) << 16U); }
    double f32(std::size_t at) const { return static_cast<double>(std::bit_cast<float>(u32(at))); }
    double f64(std::size_t at) const {
        return std::bit_cast<double>(std::uint64_t{u32(at)} | (std::uint64_t{u32(at + 4)} << 32U));
    }
    double half(std::size_t at) const { return fromHalf(static_cast<std::uint16_t>(u16(at))); }
    std::string_view text(std::size_t at, std::size_t length) const {
        return {reinterpret_cast<const char*>(bytes_.data()) + at, length};
    }

private:
    std::span<const std::uint8_t> bytes_;
};

double held(double v, double low, double high) {
    return std::isfinite(v) ? js::max(low, js::min(high, v)) : 0.0;
}
/// A number to go in whole steps, from 0 up
std::uint32_t steps(double v, double most, double perUnit) {
    return static_cast<std::uint32_t>(js::round(held(v, 0.0, most) * perUnit));
}

// ---- The seldom changing part, as JSON ----

std::string infoJson(const CarInfo& info) {
    js::Writer w(0);
    w.open();
    w.text("driverCode", fromUtf8(info.code));
    w.text("teamColorHex", fromUtf8(info.colour));
    if (info.livery)
        w.text("liveryId", fromUtf8(*info.livery));
    else if (info.saidNoLivery)
        w.null("liveryId");
    if (info.ownColours) {
        w.inside("customLivery");
        w.text("primary", fromUtf8(info.ownColours->primary));
        w.text("secondary", fromUtf8(info.ownColours->secondary));
        w.text("accent", fromUtf8(info.ownColours->accent));
        w.close();
    }
    if (info.name)
        w.text("name", fromUtf8(*info.name));
    if (info.vehicle)
        w.text("vehicle", fromUtf8(*info.vehicle));
    if (info.track)
        w.text("trackId", fromUtf8(*info.track));
    if (info.race) {
        const RaceProgress& race = *info.race;
        const auto orNull = [&w](std::string_view key, const std::optional<double>& v) {
            if (v)
                w.number(key, *v);
            else
                w.null(key);
        };
        w.inside("race");
        w.text("id", fromUtf8(race.race));
        orNull("fin", race.finish);
        if (race.laps)
            w.number("laps", *race.laps);
        orNull("best", race.best);
        orNull("last", race.last);
        if (race.penalty)
            w.number("pen", *race.penalty);
        if (race.compound)
            w.text("cmp", fromUtf8(*race.compound));
        if (race.lapsAtTimeUp)
            w.number("tu", *race.lapsAtTimeUp);
        if (race.retired)
            w.number("ret", 1);
        w.close();
    }
    w.close();
    return toUtf8(w.done());
}

const std::u16string* textAt(const js::Value& from, std::string_view key) {
    const js::Value* v = from.at(key);
    return v != nullptr && v->type == js::Value::Type::String ? &v->text : nullptr;
}

std::optional<double> numberAt(const js::Value& from, std::string_view key, double low, double high) {
    const js::Value* v = from.at(key);
    return v != nullptr && v->isFinite() && v->number >= low && v->number <= high ? std::optional(v->number)
                                                                                  : std::nullopt;
}
std::optional<int> countAt(const js::Value& from, std::string_view key) {
    const std::optional<double> v = numberAt(from, key, 0.0, kMostLaps);
    return v && std::floor(*v) == *v ? std::optional(static_cast<int>(*v)) : std::nullopt;
}

/// Without control characters and angle brackets, cut to so many characters (never within one)
std::string shown(std::u16string text, std::size_t most) {
    std::erase_if(text, [](char16_t c) { return c < 0x20 || c == 0x7f || c == u'<' || c == u'>'; });
    std::size_t end = 0;
    for (std::size_t n = 0; n < most && end < text.size(); n++) {
        const bool pair = text[end] >= 0xD800 && text[end] <= 0xDBFF && end + 1 < text.size() &&
                          text[end + 1] >= 0xDC00 && text[end + 1] <= 0xDFFF;
        end += pair ? 2 : 1;
    }
    return toUtf8(std::u16string_view(text).substr(0, end));
}

std::string colour(const std::u16string* text) {
    const auto hex = [](char16_t c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F');
    };
    if (text != nullptr && text->size() == 7 && text->front() == u'#' &&
        std::all_of(text->begin() + 1, text->end(), hex))
        return toUtf8(*text);
    return "#E10600";
}

template <std::size_t N>
std::optional<std::string> oneOf(const std::array<std::string_view, N>& known, const std::u16string* text) {
    if (text != nullptr)
        for (const std::string_view one : known)
            if (js::sameText(*text, one))
                return std::string(one);
    return std::nullopt;
}

/// Its distance is still to come
std::optional<RaceProgress> raceOf(const js::Value* from) {
    const std::u16string* id = from != nullptr && from->isRecord() ? textAt(*from, "id") : nullptr;
    if (id == nullptr)
        return std::nullopt;
    RaceProgress out;
    out.race = toUtf8(std::u16string_view(*id).substr(0, 32));
    out.finish = numberAt(*from, "fin", 0.0, 1e6);
    out.laps = countAt(*from, "laps");
    out.best = numberAt(*from, "best", 0.0, 1e7);
    out.last = numberAt(*from, "last", 0.0, 1e7);
    out.penalty = numberAt(*from, "pen", 0.0, 600.0);
    out.compound = oneOf(kCompounds, textAt(*from, "cmp"));
    out.lapsAtTimeUp = countAt(*from, "tu");
    out.retired = numberAt(*from, "ret", 1.0, 1.0).has_value();
    return out;
}

CarInfo infoOf(const js::Value& from, std::string_view peer) {
    CarInfo out;
    if (const std::u16string* name = textAt(from, "name"))
        out.name = shown(*name, 16);
    const std::u16string* code = textAt(from, "driverCode");
    out.code = driverCode(code != nullptr ? std::optional(toUtf8(*code)) : std::nullopt, out.name, peer);
    out.colour = colour(textAt(from, "teamColorHex"));
    if (const js::Value* livery = from.at("liveryId")) {
        out.saidNoLivery = livery->type == js::Value::Type::Null;
        // (A mod's is only on its owner's computer)
        if (livery->type == js::Value::Type::String && !livery->text.empty() &&
            !livery->text.starts_with(u"mod:"))
            out.livery = toUtf8(std::u16string_view(livery->text).substr(0, 32));
    }
    if (const js::Value* own = from.at("customLivery"); own != nullptr && own->isRecord()) {
        const std::u16string* primary = textAt(*own, "primary");
        const std::u16string* secondary = textAt(*own, "secondary");
        const std::u16string* accent = textAt(*own, "accent");
        if (primary != nullptr && secondary != nullptr && accent != nullptr)
            out.ownColours = LiveryColours{colour(primary), colour(secondary), colour(accent)};
    }
    const std::u16string* vehicle = textAt(from, "vehicle");
    // (The 2026 Prototype's first id)
    out.vehicle = vehicle != nullptr && *vehicle == u"vf26" ? std::optional<std::string>("lc26")
                                                            : oneOf(kVehicles, vehicle);
    if (const std::u16string* track = textAt(from, "trackId"))
        out.track = toUtf8(std::u16string_view(*track).substr(0, 64));
    out.race = raceOf(from.at("race"));
    return out;
}

/// Numbers all, each held within the limit
template <std::size_t N> bool usable(std::array<double, N>& values, double most) {
    for (double& v : values) {
        if (!std::isfinite(v))
            return false;
        v = js::max(-most, js::min(most, v));
    }
    return true;
}

} // namespace

bool isPeerId(std::string_view text) {
    return !text.empty() && text.size() <= 64 && std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
               c == '-';
    });
}

std::vector<std::uint8_t> encodePacket(const CarPacket& p, bool withInfo) {
    const bool sendable =
        p.peer.size() <= 64 && std::ranges::all_of(p.peer, [](char c) { return c >= 0x20 && c <= 0x7e; });
    const std::string_view id = sendable ? std::string_view(p.peer) : std::string_view();
    const bool hasRace = p.info.race && std::isfinite(p.info.race->distance);
    Out out;
    out.u8(kProtocol);
    out.u8((p.hazard ? kHazard : 0U) | (hasRace ? kHasRace : 0U) | (withInfo ? kHasInfo : 0U));
    out.u32(p.number);
    out.f64(p.at);
    out.u16(steps(p.delay.value_or(0.0), 6553.5, 10.0));
    for (const double v : p.position)
        out.f32(v);
    out.u32(packTurn(p.turn));
    for (const double v : p.velocity)
        out.half(v);
    for (const double v : p.spin)
        out.half(v);
    out.u8(static_cast<std::uint32_t>(
        static_cast<std::int32_t>(js::round(held(p.steering, -1.0, 1.0) * 127.0))));
    out.u8(steps(p.throttle, 1.0, 255.0));
    out.u8(steps(p.brake, 1.0, 255.0));
    out.u8((p.flashing ? kFlashing : 0U) | (p.inPits ? kInPits : 0U) | (p.offTrack ? kOffTrack : 0U));
    for (const double v : p.wheelSpeeds)
        out.half(v);
    out.f32(p.along);
    out.u16(steps(p.speedKmh, 655.35, 100.0));
    out.u8(static_cast<std::uint32_t>(id.size()));
    out.text(id);
    if (hasRace)
        out.f32(p.info.race->distance);
    if (withInfo) {
        const std::string info = infoJson(p.info);
        out.u16(static_cast<std::uint32_t>(info.size()));
        out.text(info);
    }
    return out.done();
}

const CarInfo* CarInfoMemory::of(std::string_view peer) const {
    const auto found = cars_.find(peer);
    return found != cars_.end() ? &found->second : nullptr;
}

void CarInfoMemory::keep(const std::string& peer, CarInfo info) {
    if (!cars_.contains(peer) && cars_.size() >= kMostRemembered)
        cars_.clear();
    cars_.insert_or_assign(peer, std::move(info));
}

void CarInfoMemory::forget(std::string_view peer) {
    if (const auto found = cars_.find(peer); found != cars_.end())
        cars_.erase(found);
}

DecodedPacket decodePacket(std::span<const std::uint8_t> bytes, const CarInfoMemory& memory) {
    using Result = DecodedPacket::Result;
    DecodedPacket out;
    if (bytes.empty())
        return out;
    if (bytes[0] != kProtocol) {
        out.result = Result::OtherProtocol;
        return out;
    }
    if (bytes.size() < kFixedBytes || bytes.size() > kLongestPacket)
        return out;
    const In in(bytes);
    const std::uint32_t flags = in.u8(1);
    const std::size_t idLength = in.u8(62);
    std::size_t at = kFixedBytes + idLength;
    if (at > bytes.size())
        return out;
    CarPacket& p = out.packet;
    p.peer = in.text(kFixedBytes, idLength);
    std::optional<double> distance;
    if ((flags & kHasRace) != 0) {
        if (at + 4 > bytes.size())
            return out;
        distance = in.f32(at);
        at += 4;
    }
    if ((flags & kHasInfo) != 0) {
        if (at + 2 > bytes.size())
            return out;
        const std::size_t length = in.u16(at);
        at += 2;
        if (at + length > bytes.size())
            return out;
        const std::optional<js::Value> info = js::parseJson(fromUtf8(in.text(at, length)));
        if (!info || !info->isRecord())
            return out;
        p.info = infoOf(*info, p.peer);
        out.brought = p.info;
    } else if (const CarInfo* had = memory.of(p.peer)) {
        p.info = *had;
    } else {
        out.result = Result::Unknown;
        return out;
    }
    p.number = in.u32(2);
    p.at = in.f64(6);
    // (More than a second late is no word on it)
    if (const double delay = in.u16(14) / 10.0; delay <= 1000.0)
        p.delay = delay;
    p.position = {in.f32(16), in.f32(20), in.f32(24)};
    p.turn = unpackTurn(in.u32(28));
    p.velocity = {in.half(32), in.half(34), in.half(36)};
    p.spin = {in.half(38), in.half(40), in.half(42)};
    p.steering = clamp(static_cast<double>(static_cast<std::int8_t>(in.u8(44))) / 127.0, -1.0, 1.0);
    p.throttle = in.u8(45) / 255.0;
    p.brake = in.u8(46) / 255.0;
    p.wheelSpeeds = {in.half(48), in.half(50), in.half(52), in.half(54)};
    const double along = in.f32(56);
    p.along = std::isfinite(along) ? js::max(-10'000.0, js::min(10'000'000.0, along)) : 0.0;
    p.speedKmh = js::min(600.0, in.u16(60) / 100.0);
    p.hazard = (flags & kHazard) != 0;
    const std::uint32_t bits = in.u8(47);
    p.flashing = (bits & kFlashing) != 0;
    p.inPits = (bits & kInPits) != 0;
    p.offTrack = (bits & kOffTrack) != 0;
    // The race counts only with its distance
    if (p.info.race) {
        if (distance && *distance >= -10'000.0 && *distance <= 10'000'000.0)
            p.info.race->distance = *distance;
        else
            p.info.race.reset();
    }

    out.result = Result::Unusable;
    if (!isPeerId(p.peer) || !(std::abs(p.at) <= 1e15) || !usable(p.position, kFurthest * 2.0) ||
        !usable(p.turn, 2.0) || !usable(p.velocity, 150.0) || !usable(p.spin, 30.0) ||
        !usable(p.wheelSpeeds, 10'000.0))
        return out;
    if (std::ranges::any_of(p.position, [](double v) { return std::abs(v) > kFurthest; }))
        return out;
    const double length = js::hypot(p.turn[0], p.turn[1], p.turn[2], p.turn[3]);
    if (length < 1e-6)
        return out;
    for (double& v : p.turn)
        v /= length;
    out.result = Result::Good;
    return out;
}

std::vector<std::vector<std::uint8_t>> encodeBundles(const std::vector<std::vector<std::uint8_t>>& packets) {
    std::vector<std::vector<std::uint8_t>> out;
    std::vector<const std::vector<std::uint8_t>*> batch;
    std::size_t size = kBundleHeader;
    const auto send = [&] {
        if (batch.empty())
            return;
        Out bundle;
        bundle.u8(kBundleMark);
        bundle.u8(kProtocol);
        bundle.u8(static_cast<std::uint32_t>(batch.size()));
        for (const std::vector<std::uint8_t>* packet : batch) {
            bundle.u16(static_cast<std::uint32_t>(packet->size()));
            bundle.all(*packet);
        }
        out.push_back(bundle.done());
        batch.clear();
        size = kBundleHeader;
    };
    for (const std::vector<std::uint8_t>& packet : packets) {
        if (packet.size() < kFixedBytes || packet.size() > kLongestPacket)
            continue;
        if (size + 2 + packet.size() > kLongestBundle || batch.size() >= kMostInBundle)
            send();
        batch.push_back(&packet);
        size += 2 + packet.size();
    }
    send();
    return out;
}

bool isBundle(std::span<const std::uint8_t> bytes) {
    return !bytes.empty() && bytes[0] == kBundleMark;
}

std::vector<std::span<const std::uint8_t>> packetsIn(std::span<const std::uint8_t> bytes) {
    if (!isBundle(bytes))
        return {bytes};
    if (bytes.size() < kBundleHeader || bytes[1] != kProtocol || bytes.size() > kLongestBundle ||
        bytes[2] > kMostInBundle)
        return {};
    const In in(bytes);
    std::vector<std::span<const std::uint8_t>> out;
    std::size_t at = kBundleHeader;
    for (std::size_t i = 0; i < bytes[2]; i++) {
        if (at + 2 > bytes.size())
            return {};
        const std::size_t length = in.u16(at);
        at += 2;
        if (length < kFixedBytes || length > kLongestPacket || at + length > bytes.size())
            return {};
        out.push_back(bytes.subspan(at, length));
        at += length;
    }
    return at == bytes.size() ? out : std::vector<std::span<const std::uint8_t>>();
}

} // namespace lcd::net
