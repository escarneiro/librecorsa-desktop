#include "audio/car_sound_files.hpp"

#include "audio/bundled_loops.hpp"
#include "audio/sound_file.hpp"

#include "embedded/kLoopHigh.hpp"
#include "embedded/kLoopLow.hpp"
#include "embedded/kLoopMid.hpp"
#include "embedded/kLoopOverrun.hpp"
#include "embedded/kLoopTop.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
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
    // The sweeps before the loops, which can be missing where those are whole
    std::vector<std::string> names = files.bank->files();
    const auto isSweep = [&](const std::string& name) {
        return files.bank->granular &&
               std::ranges::any_of(files.bank->granular->tracks, [&](const auto& track) { return track.file == name; });
    };
    std::ranges::stable_partition(names, isSweep);
    for (const std::string& name : names) {
        // The engine's loops are needed; any other file missing or damaged stays silent, as in the web version
        const bool needed = std::find(engine.begin(), engine.end(), name) != engine.end() &&
                            !files.bank->sweepsIn(files.bankFiles);
        const char* const without = isSweep(name) ? "so the engine's loops play" : "so it stays silent";
        std::error_code missing;
        if (!needed && !std::filesystem::is_regular_file(folder / name, missing)) {
            files.bank->notes.push_back(name + " is missing, " + without);
            continue;
        }
        const std::vector<char> bytes = contentsOf(folder / name);
        try {
            files.bankFiles[name] = std::make_shared<SoundBuffer>(decodeSound(std::as_bytes(std::span(bytes))));
        } catch (const std::exception& error) {
            if (needed)
                throw std::runtime_error("Sound bank: " + name + ": " + error.what());
            files.bank->notes.push_back(name + " can't be played, " + without + ": " + error.what());
        }
    }
    return files;
}

namespace {

/// The bundled loops as a bank's
CarSoundFiles bankOf(const CarSoundFiles& bundled) {
    CarSoundFiles out;
    SoundBankManifest bank;
    auto& outside = bank.engine[kOutside];
    for (std::size_t i = 0; i < bundled.loops.size(); i++) {
        if (!bundled.loops[i])
            continue;
        const BundledLoop& of = kBundledLoops[i];
        SoundBankManifest::Loop loop;
        loop.file = std::to_string(i);
        loop.on = !of.overrun;
        loop.key = of.baseRpm;
        for (double rpm = kBundledLowest; rpm <= kBundledHighest; rpm += 100.0)
            loop.gain.push_back({rpm, bundledShare(of, rpm) *
                                          (of.overrun ? kOverrunLevel * overrunShare(rpm) : kBundledLevel)});
        outside.push_back(std::move(loop));
        out.bankFiles[std::to_string(i)] = bundled.loops[i];
    }
    if (outside.empty())
        return out;
    bank.throttleGain[kOutside] = {{{0.0, 0.35}, {1.0, 1.0}}, {{0.0, 1.0}, {1.0, 0.0}}};
    bank.rpmFloor = kBundledLowest;
    out.bank = std::move(bank);
    return out;
}

} // namespace

std::vector<ModelSound> outsidesOf(std::span<const ModelSound> sounds) {
    std::vector<ModelSound> out(sounds.begin(), sounds.end());
    for (ModelSound& sound : out)
        if (!sound.files->bank)
            sound.files = std::make_shared<CarSoundFiles>(bankOf(*sound.files));
    return out;
}

} // namespace lcd
