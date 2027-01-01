#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace lcd::net {

/// A room's code as typed or pasted: without an invite's "LC-", in capitals, letters and digits, six at most
std::string roomCode(std::string_view typed);
/// One a host may pick: three to six of them
bool isRoomCode(std::string_view code);
/// Six letters and digits, none that can be taken for another
/// @param chance from 0 up to 1
std::string newRoomCode(const std::function<double()>& chance);

/// What a room's password is known by to its server, which never sees the password; none for an empty one
std::optional<std::string> roomKey(std::string_view code, std::string_view password);

std::array<std::uint8_t, 32> sha256(std::string_view text);
std::string base64(std::string_view bytes);
/// Nothing for what isn't
std::optional<std::string> fromBase64(std::string_view text);

/// "https://host/api" as typed, or a server's sockets' "wss://"; empty if it is no address
std::string socketBase(std::string_view address);

} // namespace lcd::net
