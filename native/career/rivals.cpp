#include "career/rivals.hpp"

#include "core/jsmath.hpp"
#include "core/seeded_chance.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>
#include <utility>

namespace lcd::career {

namespace {

/// Of real drivers: nobody made up may read as one of them
constexpr std::array<std::string_view, 48> kRealCodes{
    "VER", "HAM", "LEC", "NOR", "PIA", "RUS", "SAI", "ALO", "GAS", "OCO", "ALB", "STR",
    "HUL", "TSU", "BOT", "ZHO", "MAG", "LAW", "BEA", "ANT", "BOR", "HAD", "COL", "DOO",
    "PER", "RIC", "SAR", "LAT", "VET", "RAI", "KUB", "GIO", "MSC", "MAZ", "KVY", "GRO",
    "BUT", "MAS", "ROS", "WEB", "BAR", "KOB", "DIR", "VAN", "ERI", "NAS", "HAR", "GUT"};

constexpr std::array<std::string_view, 54> kFirst{
    "Elias",  "Tomas",  "Nils",  "Ruben", "Ivo",  "Jonah", "Kenji", "Dario",  "Felix", "Hugo",  "Arjun",
    "Sami",   "Oskar",  "Marco", "Leon",  "Caio", "Diego", "Yuto",  "Rafael", "Jan",   "Emil",  "Lena",
    "Ines",   "Maya",   "Sofia", "Chloe", "Aiko", "Freya", "Zara",  "Nadia",  "Amara", "Priya", "Kai",
    "Mateus", "Anders", "Pavel", "Luca",  "Theo", "Bruno", "Omar",  "Tariq",  "Jules", "Mika",  "Rhea",
    "Ilse",   "Selin",  "Noor",  "Hana",  "Wren", "Iker",  "Ezra",  "Soren",  "Otto",  "Remy"};

constexpr std::array<std::string_view, 54> kLast{
    "Brandt",  "Kurek",      "Ekberg",   "Salgado", "Petrak",     "Whitlock", "Arakawa",    "Lucchesi",
    "Morrow",  "Lavigne",    "Mehta",    "Halonen", "Lindqvist",  "Ferrante", "Hartwig",    "Moreira",
    "Fuentes", "Kaneda",     "Duarte",   "Novotny", "Strand",     "Vogt",     "Carvalho",   "Okafor",
    "Brenner", "Marchetti",  "Tanabe",   "Lund",    "Haddadi",    "Petrova",  "Mensah",     "Iyer",
    "Takeda",  "Quintero",   "Rask",     "Dvorak",  "Pellegrini", "Aubert",   "Castellano", "Saleh",
    "Benali",  "Fontaine",   "Koskela",  "Desai",   "Engel",      "Yilmaz",   "Rahimi",     "Sato",
    "Ashby",   "Etxeberria", "Calloway", "Thorsen", "Kessler",    "Delacroix"};

constexpr std::array<std::string_view, 20> kColors{"#e8442e", "#2f80ed", "#27ae60", "#f2c94c", "#9b51e0",
                                                   "#eb5757", "#2d9cdb", "#6fcf97", "#f2994a", "#bb6bd9",
                                                   "#56ccf2", "#219653", "#f2c94c", "#828282", "#ff7eb6",
                                                   "#00b8a9", "#c0392b", "#16a085", "#d35400", "#8e44ad"};

constexpr std::size_t kPool = 48;

using Taken = std::set<std::string, std::less<>>;

std::size_t pick(SeededChance& chance, std::size_t of) {
    return static_cast<std::size_t>(chance() * static_cast<double>(of));
}

std::string_view takeOne(std::vector<std::string_view>& from, SeededChance& chance) {
    const auto at = from.begin() + static_cast<std::ptrdiff_t>(pick(chance, from.size()));
    const std::string_view out = *at;
    from.erase(at);
    return out;
}

std::string digit(std::size_t n) {
    return std::to_string(n % 10);
}

/// A code and a second one, both of nobody else
std::pair<std::string, std::string> codesOf(std::string_view last, Taken& taken) {
    std::string up;
    for (const char c : last)
        up += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    std::vector<std::string> open{up.substr(0, 3), up.substr(0, 1) + up.substr(2, 2),
                                  up.substr(0, 2) + up.back(), up.substr(0, 1) + up.substr(up.size() - 2)};
    std::erase_if(open, [&](const std::string& c) {
        return c.size() != 3 || std::ranges::find(kRealCodes, c) != kRealCodes.end() || taken.contains(c);
    });
    const std::string code = !open.empty() ? open.front() : up.substr(0, 2) + digit(taken.size());
    taken.insert(code);
    const auto second = std::ranges::find_if(open, [&](const std::string& c) { return !taken.contains(c); });
    std::string other = second != open.end() ? *second : code.substr(0, 2) + digit(taken.size());
    for (std::size_t k = 0; taken.contains(other); k++)
        other = code.substr(0, 2) + digit(k);
    taken.insert(other);
    return {code, other};
}

double hundredths(double x) {
    return js::round(x * 100.0) / 100.0;
}

} // namespace

const std::string& Rival::codeAgainst(const std::string& playerCode) const {
    const auto same = [](char a, char b) {
        return a == static_cast<char>(std::toupper(static_cast<unsigned char>(b)));
    };
    return std::ranges::equal(code, playerCode, same) ? otherCode : code;
}

double Rival::pace() const {
    return js::round((0.934 + 0.042 * rating) * 1000.0) / 1000.0;
}

std::vector<Rival> makeRivals(std::int64_t seed) {
    SeededChance chance(static_cast<std::uint32_t>(seed) ^ 0x5bd1e995U);
    std::vector<std::string_view> firsts(kFirst.begin(), kFirst.end());
    std::vector<std::string_view> lasts(kLast.begin(), kLast.end());
    static_assert(kFirst.size() >= kPool && kLast.size() >= kPool);
    Taken taken;
    std::set<int> numbers;
    std::vector<Rival> out;
    for (std::size_t i = 0; i < kPool; i++) {
        Rival rival;
        rival.id = "r" + std::to_string(i);
        rival.first = takeOne(firsts, chance);
        rival.last = takeOne(lasts, chance);
        std::tie(rival.code, rival.otherCode) = codesOf(rival.last, taken);
        rival.number = 2 + static_cast<int>(pick(chance, 97));
        while (!numbers.insert(rival.number).second)
            rival.number = rival.number >= 99 ? 2 : rival.number + 1;
        rival.color = kColors[pick(chance, kColors.size())];
        rival.rating = chance();
        rival.aggression = hundredths(chance() * 1.3 - 0.5);
        rival.consistency = hundredths(chance() * 0.16 - 0.08);
        out.push_back(std::move(rival));
    }
    return out;
}

std::vector<std::string> drawGrid(std::span<const Rival> pool, int size, std::span<const std::string> carried,
                                  const std::set<std::string, std::less<>>& used, std::uint32_t seed) {
    SeededChance chance(seed);
    const std::size_t most = static_cast<std::size_t>(std::max(0, size));
    std::vector<std::string> out;
    for (const std::string& id : carried)
        if (out.size() < most && std::ranges::find(pool, id, &Rival::id) != pool.end())
            out.push_back(id);
    std::array<std::vector<std::string>, 2> newAndKnown;
    for (const Rival& rival : pool)
        if (std::ranges::find(out, rival.id) == out.end())
            newAndKnown[used.contains(rival.id) ? 1 : 0].push_back(rival.id);
    for (std::vector<std::string>& ids : newAndKnown) {
        for (std::size_t i = ids.size(); i-- > 1;)
            std::swap(ids[i], ids[pick(chance, i + 1)]);
        for (std::string& id : ids)
            if (out.size() < most)
                out.push_back(std::move(id));
    }
    return out;
}

} // namespace lcd::career
