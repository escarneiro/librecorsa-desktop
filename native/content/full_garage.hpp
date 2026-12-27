#pragma once

#include "sim/setup_data.hpp"

#include <string_view>
#include <vector>

namespace lcd {

/// Whether the Garage also offers what the web version's no longer does (`--full-garage`): for the Scirocco,
/// and mods' cars made on it, their springs, dampers, brakes and so on, which the web's sheet for road cars
/// leaves out since December 2026; for the Skylines a few rows. To be set before any car is read; off
/// without.
void offerFullGarage(bool on);
bool fullGarageOffered();

/// A game car's setup sheet with those rows, each on its page, in the sheet's order; other cars' as it is
std::vector<SetupGroup> fullSheet(std::string_view car, std::vector<SetupGroup> sheet);

} // namespace lcd
