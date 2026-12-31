#include "net/driver_code.hpp"

#include <unicode/locid.h>
#include <unicode/normalizer2.h>
#include <unicode/unistr.h>

#include <algorithm>
#include <set>
#include <stdexcept>

// Ported from the web version's src/lib/net/wire.ts (normalizeDriverCode, dedupeDriverCodes)

namespace lcd::net {

namespace {

bool isLetter(char c) {
    return c >= 'A' && c <= 'Z';
}
bool isDigit(char c) {
    return c >= '0' && c <= '9';
}
bool hasLetter(std::string_view text) {
    return std::ranges::any_of(text, isLetter);
}

/// In capitals and without accents. Whatever isn't then a letter from A to Z or a digit is a space
std::string plain(std::string_view text) {
    UErrorCode status = U_ZERO_ERROR;
    const icu::Normalizer2* nfd = icu::Normalizer2::getNFDInstance(status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string("ICU has no NFD: ") + u_errorName(status));
    const auto length = static_cast<int32_t>(text.size());
    const icu::UnicodeString decomposed =
        nfd->normalize(icu::UnicodeString::fromUTF8(icu::StringPiece(text.data(), length)), status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string("ICU can't decompose text: ") + u_errorName(status));
    icu::UnicodeString bare;
    for (int32_t i = 0; i < decomposed.length(); i++)
        if (const char16_t c = decomposed.charAt(i); c < 0x300 || c > 0x36F)
            bare.append(c);
    bare.toUpper(icu::Locale::getRoot());
    std::string out;
    for (int32_t i = 0; i < bare.length(); i++) {
        const char16_t c = bare.charAt(i);
        const char ascii = c < 0x80 ? static_cast<char>(c) : ' ';
        out += isLetter(ascii) || isDigit(ascii) ? ascii : ' ';
    }
    return out;
}

std::string without(std::string text, bool (*unwanted)(char)) {
    std::erase_if(text, unwanted);
    return text;
}
std::string lettersOf(std::string text) {
    return without(std::move(text), [](char c) { return !isLetter(c); });
}
std::string joined(std::string text) {
    return without(std::move(text), [](char c) { return c == ' '; });
}

/// The words that have a letter
std::vector<std::string> wordsOf(std::string_view name) {
    const std::string text = plain(name) + " ";
    std::vector<std::string> out;
    std::string word;
    for (const char c : text) {
        if (c != ' ') {
            word += c;
            continue;
        }
        if (hasLetter(word))
            out.push_back(word);
        word.clear();
    }
    return out;
}

/// What a room's id has to offer: without its "peer"
std::string partOfId(std::string_view id) {
    std::string text = plain(id);
    if (text.starts_with("PEER"))
        text.erase(0, 4);
    return joined(std::move(text));
}

} // namespace

std::string driverCode(const std::optional<std::string>& given, const std::optional<std::string>& name,
                       std::string_view id) {
    const std::string code = given ? joined(plain(*given)) : std::string();
    if (hasLetter(code.substr(0, 3)))
        return code.substr(0, 3);
    const std::vector<std::string> words = name ? wordsOf(*name) : std::vector<std::string>();
    std::string all;
    for (const std::string& word : words)
        all += word;
    const std::string letters = lettersOf(all);

    // (The web looks for more of the name here, and always comes to the same three)
    if (hasLetter(code))
        return code.substr(0, 3);
    if (words.size() >= 2)
        if (const std::string last = lettersOf(words.back()); last.size() >= 3)
            return last.substr(0, 3);
    if (letters.size() >= 3)
        return letters.substr(0, 3);
    if (all.size() >= 3 && hasLetter(all.substr(0, 3)))
        return all.substr(0, 3);
    if (hasLetter(all))
        return (all + partOfId(id) + "DRV").substr(0, 3);
    const std::string own = partOfId(id);
    if (own.size() >= 3 && hasLetter(own.substr(0, 3)))
        return own.substr(0, 3);
    return "DRV";
}

std::vector<std::pair<std::string, std::string>> ownCodes(const std::vector<CodeEntry>& drivers) {
    std::vector<std::pair<std::string, std::string>> out;
    std::set<std::string, std::less<>> used;
    const auto free = [&used](const std::string& code) { return !used.contains(code); };
    for (const CodeEntry& driver : drivers) {
        if (std::ranges::any_of(out, [&](const auto& had) { return had.first == driver.id; }))
            continue;
        const std::string base = driverCode(driver.code, driver.name, driver.id);
        std::string chosen = free(base) ? base : std::string();
        if (chosen.empty() && driver.name) {
            const std::vector<std::string> words = wordsOf(*driver.name);
            std::vector<std::string> others;
            if (words.size() >= 2) {
                const std::string first = lettersOf(words.front());
                const std::string last = lettersOf(words.back());
                if (first.size() >= 3)
                    others.push_back(first.substr(0, 3));
                if (!first.empty() && last.size() >= 2)
                    others.push_back(first.substr(0, 1) + last.substr(0, 2));
                if (first.size() >= 2 && !last.empty())
                    others.push_back(first.substr(0, 2) + last.substr(0, 1));
            }
            std::string all;
            for (const std::string& word : words)
                all += word;
            for (std::size_t i = 3; i < all.size(); i++)
                others.push_back(base.substr(0, 2) + all[i]);
            for (const std::string& other : others)
                if (other.size() == 3 && hasLetter(other) && free(other)) {
                    chosen = other;
                    break;
                }
        }
        if (chosen.empty())
            for (const char last : std::string_view("23456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"))
                if (const std::string other = base.substr(0, 2) + last; free(other)) {
                    chosen = other;
                    break;
                }
        if (chosen.empty())
            for (int n = 10; n <= 99; n++)
                if (const std::string other =
                        (isLetter(base[0]) ? base.substr(0, 1) : "D") + std::to_string(n);
                    free(other)) {
                    chosen = other;
                    break;
                }
        if (chosen.empty())
            chosen = base;
        used.insert(chosen);
        out.emplace_back(driver.id, chosen);
    }
    return out;
}

} // namespace lcd::net
