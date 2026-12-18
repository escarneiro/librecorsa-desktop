#pragma once

// Where a car's sound comes from: its bank's folder, or the engine loops built into the program

#include "audio/car_sound.hpp"

#include <filesystem>

namespace lcd {

/// The bundled engine loops (the web's public/audio/f1_real_*.wav, built in), for a car without a bank
CarSoundFiles bundledLoops();

/// A bank's manifest.json and the files it names, decoded
/// @throws std::runtime_error naming what is wrong or missing
CarSoundFiles bankFiles(const std::filesystem::path& folder);

} // namespace lcd
