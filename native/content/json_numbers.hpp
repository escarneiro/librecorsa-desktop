#pragma once

#include <string>

namespace lcd {

/// The JSON text with each number too big for a double written as null. JSON.parse reads such a number as Infinity,
/// which the web's checks refuse as they refuse null (they want it finite), and JSON.stringify writes as null;
/// nlohmann/json refuses the whole document instead. Numbers too small become 0 in both.
std::string jsonWithoutInfinities(const std::string& text);

} // namespace lcd
