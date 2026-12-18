#pragma once

#include <nlohmann/json_fwd.hpp>

#include <string>
#include <vector>

namespace lcd {

/// One of the game's cars with the changes of a mod's `physics.json` (the web's `mod-physics.ts`). The file
/// can only change what that car has, to a value of the same kind, and add the few values that cars may leave
/// out.
/// @param car as in `content/cars/`
/// @param file the whole `physics.json`
/// @param problems gets what is wrong with the file, each with its place. The result is of use only when it
/// stays empty.
nlohmann::ordered_json patchedProfile(const nlohmann::ordered_json& car, const nlohmann::ordered_json& file,
                                      std::vector<std::string>& problems);

} // namespace lcd
