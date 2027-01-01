#pragma once

#include "content/car_file.hpp"
#include "content/car_livery.hpp"
#include "content/game_content.hpp"
#include "sim/track.hpp"

#include <QVariantMap>

#include <array>
#include <filesystem>
#include <optional>
#include <vector>

namespace lcd {

/// What the title screen says of the circuit and the car it drives, for QML: `circuit` (name, layout, city,
/// lengthM, turns, quality, and its outline: points, w, h, start) and `car` (title, classId, tyres, livery,
/// swatch, year, quality, picture, and what showLivery adds).
/// @param listed the circuit as the menus list it, for its layout and quality; none for a file given alone
/// @param model the car's model file; a model outside a mod is named after its file
/// @param listedCar the car as the menus list it, for its year, quality and picture; none for a file given alone
QVariantMap titleContent(const Track& track, const ContentTrack* listed, const std::filesystem::path& model,
                         const std::optional<ModCar>& car, const ContentCar* listedCar = nullptr);

/// The car's `livery` (its name), `swatch` and `picture` in this one of its liveries, its `id`, the livery's id as
/// `skin`, and `skins`, all to choose from
void showLivery(QVariantMap& car, const ContentCar& listed, const CarSkins& kept);

/// A circuit's outline as the web's HUD map draws it (`buildHudMap`): the samples in driving order in a box whose
/// longer side is 1000, `w` by `h`, and where the start line is
QVariantMap circuitOutline(const Track& track);

/// The same of points round the lap from above, [x, z] in metres (a catalogue's), the start at `start` or the
/// first
QVariantMap circuitOutline(const std::vector<std::array<double, 2>>& points, bool closed,
                           std::optional<std::array<double, 2>> start = std::nullopt);

} // namespace lcd
