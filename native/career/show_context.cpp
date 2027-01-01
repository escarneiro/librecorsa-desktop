#include "career/show_context.hpp"

#include <algorithm>
#include <map>
#include <tuple>
#include <utility>

namespace lcd::career {

namespace {

constexpr std::string_view kSpaces = " \t\r\n\v\f";

std::vector<std::string_view> wordsOf(std::string_view text) {
    std::vector<std::string_view> out;
    while (true) {
        const std::size_t from = text.find_first_not_of(kSpaces);
        if (from == std::string_view::npos)
            return out;
        text.remove_prefix(from);
        const std::size_t length = std::min(text.find_first_of(kSpaces), text.size());
        out.push_back(text.substr(0, length));
        text.remove_prefix(length);
    }
}

std::string joined(const std::vector<std::string_view>& words, std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i)
        out.append(i > 0 ? " " : "").append(words[i]);
    return out;
}

bool isNumber(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

/// Of any alphabet: what isn't ASCII counts as one
bool hasLetter(std::string_view word) {
    return std::ranges::any_of(word, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 0x80;
    });
}

} // namespace

ShownName ShownName::of(const ShowDriver& driver) {
    if (!driver.first.empty() && isNumber(driver.last))
        return {"", driver.first + " " + driver.last};
    return {driver.first, driver.last};
}

ShowDriver showPlayer(std::string_view name, std::string code, std::string colour) {
    const std::vector<std::string_view> words = wordsOf(name);
    ShowDriver out{
        .code = std::move(code), .first = {}, .last = {}, .colour = std::move(colour), .player = true};
    if (words.size() > 1 && hasLetter(words.back())) {
        out.first = joined(words, words.size() - 1);
        out.last = words.back();
    } else {
        out.last = words.empty() ? out.code : joined(words, words.size());
    }
    return out;
}

const ShowDriver* ShowContext::driver(std::string_view code) const {
    const auto found = std::ranges::find(drivers, code, &ShowDriver::code);
    return found != drivers.end() ? &*found : nullptr;
}

bool ShowContext::hasStandings() const {
    return !test && round > 0 &&
           std::ranges::any_of(standings, [](const Standing& it) { return it.points > 0; });
}

std::vector<ShowDriver> ShowContext::field() const {
    std::vector<ShowDriver> out = drivers;
    if (hasStandings()) {
        std::map<std::string_view, int> places;
        for (const Standing& it : standings)
            places.insert_or_assign(it.code, it.place - 1);
        std::ranges::stable_sort(out, {}, [&](const ShowDriver& it) {
            const auto found = places.find(it.code);
            return found != places.end() ? found->second : 99;
        });
    } else {
        std::ranges::stable_sort(
            out, {}, [](const ShowDriver& it) { return std::tuple(!it.player, it.number.value_or(999)); });
    }
    return out;
}

ShowContext showOf(const Career& career, const RacePlan& plan, const Conditions& conditions,
                   ShowDriver player) {
    const Season& season = *career.season;
    ShowContext out;
    out.series = season.series;
    out.round = plan.round;
    out.rounds = static_cast<int>(season.rounds.size());
    out.laps = plan.laps;
    out.stops = plan.stops;
    out.qualifying = plan.qualifying;
    for (const RacePlan::Driver& it : plan.drivers) {
        const Rival* rival = career.rival(it.id);
        out.drivers.push_back(
            rival != nullptr ? ShowDriver{it.code, rival->first, rival->last, rival->number, rival->color}
                             : ShowDriver{it.code, "", it.code, std::nullopt, ""});
    }
    int place = 0;
    for (const lcd::career::Standing& it : standingsOf(season)) {
        const Rival* rival = career.rival(it.who);
        const bool me = it.who == kMe;
        out.standings.push_back({++place,
                                 me                 ? player.code
                                 : rival != nullptr ? rival->codeAgainst(player.code)
                                                    : it.who,
                                 it.points, me});
    }
    out.drivers.push_back(std::move(player));
    out.conditions = conditions;
    return out;
}

ShowContext showOfTestDay(const Season& season, int round, const Conditions& conditions, ShowDriver player) {
    ShowContext out;
    out.series = season.series;
    out.round = round;
    out.rounds = static_cast<int>(season.settings.circuits.size());
    out.drivers.push_back(std::move(player));
    out.conditions = conditions;
    out.test = true;
    return out;
}

} // namespace lcd::career
