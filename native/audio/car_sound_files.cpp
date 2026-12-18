#include "audio/car_sound_files.hpp"

#include "audio/sound_file.hpp"

#include "embedded/kLoopHigh.hpp"
#include "embedded/kLoopLow.hpp"
#include "embedded/kLoopMid.hpp"
#include "embedded/kLoopOverrun.hpp"
#include "embedded/kLoopTop.hpp"

#include <fstream>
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
    for (const auto& view : files.bank->engine)
        for (const auto& loop : view) {
            if (files.bankFiles.contains(loop.file))
                continue;
            const std::vector<char> bytes = contentsOf(folder / loop.file);
            try {
                files.bankFiles[loop.file] = std::make_shared<SoundBuffer>(decodeSound(std::as_bytes(std::span(bytes))));
            } catch (const std::exception& error) {
                throw std::runtime_error("Sound bank: " + loop.file + ": " + error.what());
            }
        }
    return files;
}

} // namespace lcd
