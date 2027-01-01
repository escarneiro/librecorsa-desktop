#include "net/lobby_view.hpp"

#include "core/js_text.hpp"
#include "net/room_drivers.hpp"
#include "sim/weather.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <functional>
#include <utility>

namespace lcd::net {

namespace {

constexpr std::array<std::pair<std::string_view, std::string_view>, 29> kVehicles{
    {{"lc26", "LC26 Prototype"},
     {"lc25", "LC25 Prototype"},
     {"f1-2007", "F1 2007"},
     {"cat04", "ETSEIB Motorsport CAT04"},
     {"amg-gt3", "Mercedes-AMG GT3 Evo"},
     {"bmw-m6-gt3", "BMW M6 GT3"},
     {"mx5-gt4", "Mazda MX-5 NE GT4"},
     {"aston-vantage-gte", "Aston Martin V8 Vantage GTE"},
     {"porsche-911-rsr", "Porsche 911 RSR"},
     {"ferrari-488-gte", "Ferrari 488 GTE Evo"},
     {"nissan-gtr-gt1", "Nissan GT-R NISMO GT1"},
     {"lc-gt3", "LC-GT3"},
     {"mtr-496r", "MTRacing 496R"},
     {"zonda-c12r", "Pagani Zonda C12R"},
     {"ligier-jsp4", "Ligier JS P4"},
     {"audi-r8-hit", "Audi R8 Hypercar"},
     {"oreca-07", "Oreca 07"},
     {"vanwall-680", "Vanwall Vandervell 680"},
     {"lc-lmdh", "LC-LMDH"},
     {"liana", "Suzuki Liana 1.6"},
     {"nissan-r33-jgtc", "Nissan Skyline GT-R R33 JGTC"},
     {"nissan-r32-jtcc", "Nissan Skyline GT-R R32 JTCC"},
     {"bmw-m1-procar", "BMW M1 Procar"},
     {"vw-scirocco-gtx", "Volkswagen Scirocco GTX 16V"},
     {"chaparral-2d", "Chaparral 2D"},
     {"chaparral-2d-67", "Chaparral 2D 427"},
     {"porsche-934-rsr", "Porsche 934 Turbo RSR"},
     {"copa-montana", "Chevrolet Copa Montana"},
     {"ka100", "KA100 Kart"}}};
constexpr std::array<std::string_view, kClassWords.size()> kClassTitles{
    "Any car",   "Formula Open-Wheel",   "GT3",       "Hypercar",       "Prototypes",
    "Stock Car", "Classic GT & Touring", "Road cars", "Formula Student"};

std::optional<int> wholeOf(std::string_view text) {
    int out = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(out) : std::nullopt;
}

template <class Words> std::optional<std::size_t> placeIn(const Words& words, std::string_view word) {
    const auto found = std::ranges::find(words, word);
    return found != words.end() ? std::optional(static_cast<std::size_t>(found - words.begin()))
                                : std::nullopt;
}

std::string onOff(bool on) {
    return on ? "on" : "off";
}

template <std::size_t N>
constexpr bool isOneOf(const std::array<int, N>& numbers, const std::optional<int>& number) {
    return number && std::ranges::find(numbers, *number) != numbers.end();
}

} // namespace

RoomSettings withDefaults(RoomSettings settings) {
    settings.start = settings.start.value_or(StartKind::Standing);
    settings.manualStart = settings.manualStart.value_or(false);
    settings.grid = settings.grid.value_or(GridOrder::Qualifying);
    settings.rules = settings.rules.value_or(RoomRules{});
    settings.rules->racingLine = settings.rules->racingLine.value_or(LineRule::Player);
    settings.qualifyingMinutes = settings.qualifyingMinutes.value_or(0);
    return settings;
}

std::optional<RoomSettings> withChoice(const RoomSettings& settings, std::string_view what,
                                       std::string_view choice) {
    RoomSettings out = withDefaults(settings);
    const std::optional<int> number = wholeOf(choice);
    const auto word = [choice](const auto& words, auto& into) {
        const std::optional<std::size_t> at = placeIn(words, choice);
        if (at)
            into = words[*at];
        return at.has_value();
    };
    const auto kind = [choice]<class T>(const auto& words, std::optional<T>& into) {
        const std::optional<std::size_t> at = placeIn(words, choice);
        if (at)
            into = static_cast<T>(*at);
        return at.has_value();
    };
    const bool on = choice == "on";
    const bool flag = on || choice == "off";
    bool good = false;
    if (what == "carClass") {
        good = word(kClassWords, out.carClass);
    } else if (what == "weather") {
        good = word(kWeatherNames, out.weather);
    } else if (what == "timeOfDay") {
        good = word(kDayWords, out.timeOfDay);
    } else if (what == "timePace") {
        good = isOneOf(std::array{0, 1, 5, 15, 60}, number);
        if (good)
            out.timePace = *number;
    } else if (what == "length") {
        good = choice == "laps" || choice == "time";
        if (choice == "time")
            out.raceMinutes = out.raceMinutes.value_or(30);
        else
            out.raceMinutes.reset();
    } else if (what == "raceMinutes") {
        good = isOneOf(std::array{10, 15, 20, 30, 45, 60}, number);
        out.raceMinutes = number;
    } else if (what == "laps") {
        good = number.has_value();
        out.laps = std::clamp(number.value_or(1), 1, 50);
    } else if (what == "qualifying") {
        good = isOneOf(std::array{0, 3, 5, 10}, number);
        out.qualifyingMinutes = number;
    } else if (what == "computers") {
        good = number && *number >= 0 && *number <= kMostRoomDrivers;
        out.computerDrivers = number;
    } else if (what == "computerSkill") {
        good = number && *number >= 0 && *number <= 100;
        out.computerSkill = number;
    } else if (what == "gridOrder") {
        good = kind(kGridWords, out.grid);
    } else if (what == "start") {
        good = kind(kStartWords, out.start);
        if (out.start == StartKind::Rolling)
            out.manualStart = false;
    } else if (what == "launch") {
        good = choice == "manual" || choice == "assisted";
        out.manualStart = choice == "manual";
    } else if (what == "rules.preset") {
        good = word(kRuleWords, out.rules->preset);
    } else if (what == "rules.trackLimits") {
        good = flag;
        out.rules->trackLimits = on;
    } else if (what == "rules.penalties") {
        good = flag;
        out.rules->penalties = on;
    } else if (what == "rules.damage") {
        good = word(kDamageWords, out.rules->damage);
    } else if (what == "rules.stewards") {
        good = flag;
        out.rules->stewards = on;
    } else if (what == "rules.pitStops") {
        good = isOneOf(std::array{0, 1, 2}, number);
        if (good)
            out.rules->pitStops = *number;
    } else if (what == "watchDelay") {
        good = isOneOf(std::array{0, 15, 30, 60}, number);
        out.watchDelay = number;
    } else if (what == "rules.racingLine") {
        good = kind(kLineWords, out.rules->racingLine);
    } else if (what == "ghostMode") {
        good = flag;
        out.collisions = on ? Collisions::Off : Collisions::GhostFirstLap;
    } else if (what == "collisions") {
        const std::optional<std::size_t> at = placeIn(kCollisionWords, choice);
        // The last of them is an open race's
        good = at && static_cast<Collisions>(*at) != Collisions::Protected;
        if (good)
            out.collisions = static_cast<Collisions>(*at);
    }
    return good ? std::optional(out) : std::nullopt;
}

std::vector<std::pair<std::string_view, std::string>> choicesOf(const RoomSettings& settings) {
    const RoomSettings s = withDefaults(settings);
    const auto at = [](const auto& words, auto value) {
        return std::string(words[static_cast<std::size_t>(value)]);
    };
    std::vector<std::pair<std::string_view, std::string>> out{
        {"carClass", s.carClass},
        {"length", s.raceMinutes ? "time" : "laps"},
        {"raceMinutes", std::to_string(s.raceMinutes.value_or(30))},
        {"laps", std::to_string(s.laps)},
        {"qualifying", std::to_string(*s.qualifyingMinutes)},
        {"gridOrder", at(kGridWords, *s.grid)},
        {"computers", std::to_string(std::clamp(s.computerDrivers.value_or(0), 0, kMostRoomDrivers))},
        {"computerSkill", std::to_string(std::lround(roomSkill(s)))},
        {"start", at(kStartWords, *s.start)},
        {"launch", *s.manualStart ? "manual" : "assisted"},
        {"rules.preset", s.rules->preset},
        {"rules.trackLimits", onOff(s.rules->trackLimits)},
        {"rules.penalties", onOff(s.rules->penalties)},
        {"rules.damage", s.rules->damage},
        {"rules.stewards", onOff(s.rules->stewards)},
        {"rules.pitStops", std::to_string(s.rules->pitStops)},
        {"rules.racingLine", at(kLineWords, *s.rules->racingLine)},
        {"watchDelay", std::to_string(s.watchDelay.value_or(0))},
        {"ghostMode", onOff(s.collisions == Collisions::Off)},
        {"collisions", at(kCollisionWords, s.collisions)}};
    if (s.weather)
        out.emplace_back("weather", *s.weather);
    if (s.timeOfDay)
        out.emplace_back("timeOfDay", *s.timeOfDay);
    if (s.timePace)
        out.emplace_back("timePace", std::to_string(std::lround(*s.timePace)));
    return out;
}

std::string wordsOfCall(const Call& call) {
    const std::string seconds = js::text(call.seconds.value_or(0.0)) + " s";
    switch (call.kind) {
    case CallKind::TimePenalty:
        switch (call.reason) {
        case CallReason::Unserved:
            return "+" + seconds + ", penalty not served";
        case CallReason::FullCourseYellow:
        case CallReason::RedFlag:
            return "+" + seconds + ", speeding under the flag";
        case CallReason::VirtualSafetyCar:
            return "+" + seconds + ", too fast under the safety car";
        case CallReason::NeutralPass:
            return "+" + seconds + ", overtook under the flag";
        case CallReason::MandatoryStop:
            return "+" + seconds + ", pit stop not made";
        default:
            return "+" + seconds + " penalty";
        }
    case CallKind::Disqualified:
        return call.reason == CallReason::Unserved ? "Disqualified, penalty not served" : "Disqualified";
    case CallKind::ToPits:
        return "Sent back to the pits";
    case CallKind::DriveThrough:
        return "Drive-through";
    case CallKind::StopGo:
        return seconds + " stop-go";
    case CallKind::Served:
        return "Penalty served";
    case CallKind::Cleared:
        return call.settles ? "Penalty rescinded" : "All penalties rescinded";
    case CallKind::Message:
        return "Message: " + call.text.value_or("");
    case CallKind::Investigation:
        return "Under investigation";
    case CallKind::NoAction:
        return "No further action";
    case CallKind::Removed:
        return "Removed from the race";
    case CallKind::Ghost:
        return "Ghosted for " + js::text(call.ghostFor.value_or(0.0)) + " s";
    default:
        break;
    }
    return "Warning";
}

FlagWords wordsOfFlag(const FlagNow& now, const std::optional<RaceFlagShown>& flag) {
    FlagWords out{.kind = "green", .drawn = "green", .words = "Green flag"};
    switch (now.kind) {
    case RaceFlagKind::FullCourseYellow:
        out = {"fcy", "doubleYellow",
               "Full-course yellow · " + std::to_string(now.limitKmh.value_or(kYellowLimits[1])) + " km/h"};
        break;
    case RaceFlagKind::VirtualSafetyCar:
        out = {"vsc", "yellow", "Virtual safety car"};
        break;
    case RaceFlagKind::Red:
        out = {"red", "red", "Red flag"};
        break;
    case RaceFlagKind::Chequered:
        out = {"chequered", "chequered",
               "Chequered flag after lap " + std::to_string(flag ? flag->laps.value_or(0) : 0)};
        break;
    case RaceFlagKind::Green:
        break;
    }
    if (now.greenIn)
        out.words += " · green in " + js::text(std::ceil(*now.greenIn)) + " s";
    return out;
}

std::string_view titleOfVehicle(std::string_view vehicle) {
    const auto found =
        std::ranges::find(kVehicles, vehicle, &std::pair<std::string_view, std::string_view>::first);
    return found != kVehicles.end() ? found->second : vehicle;
}

std::string_view titleOfClass(std::string_view carClass) {
    const std::optional<std::size_t> at = placeIn(kClassWords, carClass);
    return at ? kClassTitles[*at] : carClass;
}

int connectionSteps(const std::optional<double>& trip, double loss) {
    if (!trip || !std::isfinite(*trip))
        return 0;
    int steps = 5;
    for (const double limit : {70.0, 120.0, 180.0, 260.0})
        steps -= *trip >= limit ? 1 : 0;
    if (std::isfinite(loss))
        steps -= loss >= 8.0 ? 2 : loss >= 2.0 ? 1 : 0;
    return std::max(1, steps);
}

std::string withoutCodes(std::string text, std::span<const std::string> codes) {
    const auto isOfWord = [&text](std::size_t i) {
        const char c = text[i];
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    };
    for (const std::string& code : codes) {
        if (code.empty())
            continue;
        for (std::size_t at = text.find(code); at != std::string::npos; at = text.find(code, at)) {
            const std::size_t end = at + code.size();
            if ((at > 0 && isOfWord(at - 1)) || (end < text.size() && isOfWord(end))) {
                at = end;
                continue;
            }
            // Of "LC-ABC123" the whole
            std::size_t from = at;
            if (at >= 3 && text[at - 1] == '-' && (at == 3 || !isOfWord(at - 4))) {
                const std::string_view before = std::string_view(text).substr(at - 3, 2);
                const auto is = [before](char a, char b) {
                    return (before[0] | 0x20) == a && (before[1] | 0x20) == b;
                };
                if (is('l', 'c'))
                    from = at - 3;
            }
            if (at >= 4 && text[at - 1] == '-' && (at == 4 || !isOfWord(at - 5))) {
                std::string before = text.substr(at - 4, 3);
                for (char& c : before)
                    c = static_cast<char>(c | 0x20);
                if (before == "rwa")
                    from = at - 4;
            }
            text.replace(from, end - from, kHiddenCode);
            at = from + kHiddenCode.size();
        }
    }
    return text;
}

TrackCopy trackCopy(const RoomSettings& settings, bool listed, std::string_view hash) {
    if (!listed)
        return TrackCopy::Missing;
    return settings.trackMod && !hash.empty() && settings.trackMod->hash != hash ? TrackCopy::Other
                                                                                 : TrackCopy::Same;
}

} // namespace lcd::net
