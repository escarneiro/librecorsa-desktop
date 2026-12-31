#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd::net {

/// A driver's three letters for the lists (A to Z and digits, at least one letter): the code they gave if it
/// has any, else made of their name, else of their id in the room, else "DRV". Accents go ("Éric" is ERI)
std::string driverCode(const std::optional<std::string>& given, const std::optional<std::string>& name,
                       std::string_view id);

struct CodeEntry {
    std::string id;
    std::optional<std::string> code;
    std::optional<std::string> name;
};

/// A code of its own for each driver, in their order, by id: the first keeps theirs, one that has the same
/// gets other letters of the name, or else a digit or letter at the end
std::vector<std::pair<std::string, std::string>> ownCodes(const std::vector<CodeEntry>& drivers);

} // namespace lcd::net
