#pragma once

#include "net/messages.hpp"
#include "net/steward/race_flags.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd::net {

// What a room's page needs to know (the web's MultiplayerPanel.tsx)

/// With every rule that an older host's settings leave out (`withLobbyDefaults`). Weather, hour and launch
/// stay as they are: left out they mean something
RoomSettings withDefaults(RoomSettings settings);

/// One of the host's choices, by the page's names ("laps", "rules.damage"...) and in its words
/// @returns nothing if there is no such choice
std::optional<RoomSettings> withChoice(const RoomSettings& settings, std::string_view what,
                                       std::string_view choice);
/// All of them as they stand, for the page
std::vector<std::pair<std::string_view, std::string>> choicesOf(const RoomSettings& settings);

/// Of the web's own cars; the model's name for another
std::string_view titleOfVehicle(std::string_view vehicle);
/// "GT3"; "Any car" for no class
std::string_view titleOfClass(std::string_view carClass);

/// How good a driver's connection is, in five steps; 0 while it is being measured (net-meter.ts)
/// @param trip there and back (ms)
/// @param loss of the packets (%)
int connectionSteps(const std::optional<double>& trip, double loss);

/// A call of race control's or its director's, in the director's list
std::string wordsOfCall(const Call& call);
/// "fcy"... as the page names a flag, how it is drawn, and "Full-course yellow · 80 km/h · green in 7 s"
struct FlagWords {
    std::string_view kind;
    std::string_view drawn;
    std::string words;
};
FlagWords wordsOfFlag(const FlagNow& now, const std::optional<RaceFlagShown>& flag);
/// What a full-course yellow may allow (km/h), and how long a stop-and-go may be (s)
inline constexpr std::array kYellowLimits{60, 80, 100};
inline constexpr std::array kStopGoSeconds{10, 20, 30};

inline constexpr std::string_view kHiddenCode = "••••••";
/// A line without any of these rooms' codes in it (`maskRoomCodesInText`)
std::string withoutCodes(std::string text, std::span<const std::string> codes);

/// Whether this computer's copy of the room's circuit is the host's (`roomTrackStatus`)
enum class TrackCopy : std::uint8_t { Same, Missing, Other };
/// @param listed the circuit is here
/// @param hash of the package it is in here; empty while unknown, which counts as the same
TrackCopy trackCopy(const RoomSettings& settings, bool listed, std::string_view hash);

} // namespace lcd::net
