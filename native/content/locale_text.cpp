#include "content/locale_text.hpp"

#include <unicode/coll.h>
#include <unicode/locid.h>
#include <unicode/normalizer2.h>
#include <unicode/uchar.h>
#include <unicode/unistr.h>

#include <memory>
#include <stdexcept>

namespace lcd {

namespace {

/// What JavaScript's `\s` and `trim` take as space
bool isJsSpace(UChar32 c) {
    return c == 0x09 || c == 0x0A || c == 0x0B || c == 0x0C || c == 0x0D || c == 0x20 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 ||
           c == 0xFEFF;
}

icu::UnicodeString folded(const std::string& text) {
    UErrorCode status = U_ZERO_ERROR;
    const icu::Normalizer2* nfd = icu::Normalizer2::getNFDInstance(status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string("ICU has no NFD: ") + u_errorName(status));
    const icu::UnicodeString decomposed = nfd->normalize(icu::UnicodeString::fromUTF8(text), status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string("ICU can't decompose text: ") + u_errorName(status));
    icu::UnicodeString out;
    for (int32_t i = 0; i < decomposed.length();) {
        const UChar32 c = decomposed.char32At(i);
        if ((U_GET_GC_MASK(c) & U_GC_M_MASK) == 0)
            out.append(c);
        i += U16_LENGTH(c);
    }
    // toLowerCase: the full mappings, Final_Sigma too, as in no language of its own
    out.toLower(icu::Locale::getRoot());
    return out;
}

const icu::Collator& english() {
    thread_local const std::unique_ptr<icu::Collator> collator = [] {
        UErrorCode status = U_ZERO_ERROR;
        std::unique_ptr<icu::Collator> made(icu::Collator::createInstance(icu::Locale::getEnglish(), status));
        if (U_FAILURE(status) || !made)
            throw std::runtime_error(std::string("ICU has no English collator: ") + u_errorName(status));
        return made;
    }();
    return *collator;
}

} // namespace

std::string foldForSearch(const std::string& text) {
    std::string out;
    folded(text).toUTF8String(out);
    return out;
}

std::vector<std::string> searchWords(const std::string& query) {
    const icu::UnicodeString text = folded(query);
    std::vector<std::string> words;
    icu::UnicodeString word;
    const auto flush = [&] {
        if (!word.isEmpty()) {
            std::string utf8;
            words.push_back(word.toUTF8String(utf8));
            word.remove();
        }
    };
    for (int32_t i = 0; i < text.length();) {
        const UChar32 c = text.char32At(i);
        if (isJsSpace(c))
            flush();
        else
            word.append(c);
        i += U16_LENGTH(c);
    }
    flush();
    return words;
}

bool isBlank(const std::string& text) {
    const icu::UnicodeString u = icu::UnicodeString::fromUTF8(text);
    for (int32_t i = 0; i < u.length();) {
        const UChar32 c = u.char32At(i);
        if (!isJsSpace(c))
            return false;
        i += U16_LENGTH(c);
    }
    return true;
}

std::string capitalized(const std::string& text) {
    icu::UnicodeString u = icu::UnicodeString::fromUTF8(text);
    if (u.isEmpty())
        return text;
    // One UTF-16 unit, as `charAt` takes: half of an astral character stays as it is
    icu::UnicodeString first(u, 0, 1);
    first.toUpper(icu::Locale::getRoot());
    std::string out;
    (first + icu::UnicodeString(u, 1)).toUTF8String(out);
    return out;
}

std::string shortened(const std::string& text, int most, bool capitals) {
    icu::UnicodeString u = icu::UnicodeString::fromUTF8(text);
    int32_t from = 0;
    int32_t to = u.length();
    // Every space of JavaScript's is one unit long
    while (from < to && isJsSpace(u.charAt(from)))
        from++;
    while (to > from && isJsSpace(u.charAt(to - 1)))
        to--;
    icu::UnicodeString kept(u, from, to - from);
    if (capitals)
        kept.toUpper(icu::Locale::getRoot());
    kept.truncate(most);
    std::string out;
    kept.toUTF8String(out);
    return out;
}

int compareText(const std::string& a, const std::string& b) {
    UErrorCode status = U_ZERO_ERROR;
    const UCollationResult result =
        english().compare(icu::UnicodeString::fromUTF8(a), icu::UnicodeString::fromUTF8(b), status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string("ICU can't compare text: ") + u_errorName(status));
    return result;
}

} // namespace lcd
