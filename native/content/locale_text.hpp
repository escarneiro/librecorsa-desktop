#pragma once

#include <string>
#include <vector>

namespace lcd {

// Text as the web's menus treat it, by ICU (the library V8 uses for the same work)

/// The browsers' `fold`: decomposed (NFD), marks dropped, lower case, so "osnabruck" finds "Osnabrück"
std::string foldForSearch(const std::string& text);

/// The words of a search, folded: JavaScript's `fold(query.trim()).split(/\s+/).filter(Boolean)`
std::vector<std::string> searchWords(const std::string& query);

/// Nothing but space as JavaScript's `trim` takes it
bool isBlank(const std::string& text);

/// JavaScript's `s.charAt(0).toUpperCase() + s.slice(1)`: the first character in capitals (an astral one as it is)
std::string capitalized(const std::string& text);

/// JavaScript's `text.trim().slice(0, most)`, in capitals first if asked
std::string shortened(const std::string& text, int most, bool capitals = false);

/// JavaScript's `a.localeCompare(b)` in English: below, at or above 0
int compareText(const std::string& a, const std::string& b);

} // namespace lcd
