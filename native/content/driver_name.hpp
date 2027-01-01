#pragma once

#include "content/player_settings.hpp"

#include <functional>
#include <string>
#include <string_view>

namespace lcd {

// The player's name as the others see it (the web's player-settings.ts and mp-name-prompt.ts)

/// What can be shown of it, sixteen characters at most; the usual one for nothing (`sanitizeDriverName`)
std::string driverNameOf(std::string_view text);

/// Until the player gives one: "Apex Falcon 427", with the code FAL unless they chose another
/// (`randomDriverProfile`)
/// @param chance from 0 up to 1
void makeUpDriver(PlayerSettings& settings, const std::function<double()>& chance);

/// The player's own from now on. A made-up name takes its code with it
/// @param typed what they wrote; nothing keeps the name as it is
void nameDriver(PlayerSettings& settings, std::string_view typed);

/// To be asked before the first room, and only once: the name is still a made-up one
bool asksForName(const PlayerSettings& settings);

} // namespace lcd
