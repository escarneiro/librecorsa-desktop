#pragma once

#include "net/messages.hpp"
#include "sim/weather.hpp"

namespace lcd::net {

/// A drive's weather as a room's host tells it
RoomWeather roomWeather(const Weather::Told& weather);
/// And back
Weather::Told weatherOf(const RoomWeather& weather);

} // namespace lcd::net
