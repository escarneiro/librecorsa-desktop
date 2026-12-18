#include "audio/car_sound_files.hpp"

#include "audio/sound_file.hpp"

#include "embedded/kLoopHigh.hpp"
#include "embedded/kLoopLow.hpp"
#include "embedded/kLoopMid.hpp"
#include "embedded/kLoopOverrun.hpp"
#include "embedded/kLoopTop.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>
#include <iterator>
#include <span>
#include <stdexcept>
#include <vector>

namespace lcd {

namespace {

std::shared_ptr<const SoundBuffer> decodeBytes(std::span<const unsigned char> bytes) {
    return std::make_shared<SoundBuffer>(decodeSound(std::as_bytes(bytes)));
}

std::vector<char> contentsOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("Sound bank: can't read " + file.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

CarSoundFiles bundledLoops() {
    CarSoundFiles files;
    files.loops = {decodeBytes(kLoopLow), decodeBytes(kLoopMid), decodeBytes(kLoopHigh), decodeBytes(kLoopTop),
                   decodeBytes(kLoopOverrun)};
    return files;
}

CarSoundFiles bankFiles(const std::filesystem::path& folder) {
    const std::vector<char> manifest = contentsOf(folder / "manifest.json");
    CarSoundFiles files;
    files.bank = readBankManifest(std::string_view(manifest.data(), manifest.size()));
    const std::vector<std::string> engine = files.bank->engineFiles();
    for (const std::string& name : files.bank->files()) {
        // The engine's loops are needed; any other file missing or damaged stays silent, as in the web version
        const bool needed = std::find(engine.begin(), engine.end(), name) != engine.end();
        std::error_code missing;
        if (!needed && !std::filesystem::is_regular_file(folder / name, missing)) {
            files.bank->notes.push_back(name + " is missing, so it stays silent");
            continue;
        }
        const std::vector<char> bytes = contentsOf(folder / name);
        try {
            files.bankFiles[name] = std::make_shared<SoundBuffer>(decodeSound(std::as_bytes(std::span(bytes))));
        } catch (const std::exception& error) {
            if (needed)
                throw std::runtime_error("Sound bank: " + name + ": " + error.what());
            files.bank->notes.push_back(name + " can't be played, so it stays silent: " + error.what());
        }
    }
    return files;
}

} // namespace lcd
