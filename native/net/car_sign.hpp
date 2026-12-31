#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

/// Which car of a mod somebody drives. The web only tells the game's own car whose physics it changes, and
/// shows that one; this program puts the mod's in the place of a livery's name, for whoever has it too. The
/// web takes it for a livery that it doesn't know
namespace lcd::net {

struct CarSign {
    /// Of its listed id, sixteen hex digits
    std::string car;
    /// Its livery, by its place in the car's list
    std::size_t skin = 0;

    bool operator==(const CarSign&) const = default;
};
/// @param id the listed car's, "mod:<package>/<car>"
std::string signOf(std::string_view id);
/// "car-0123456789abcdef-2"
std::string liveryWord(const CarSign& sign);
/// None when it names a real livery
std::optional<CarSign> signIn(std::string_view livery);

} // namespace lcd::net
