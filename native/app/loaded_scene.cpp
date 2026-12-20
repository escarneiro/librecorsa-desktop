#include "app/loaded_scene.hpp"

#include "app/track_painter.hpp"
#include "content/body_floor.hpp"
#include "content/track_file.hpp"
#include "content/track_scenery.hpp"

#include <exception>
#include <utility>

namespace lcd {

LoadedCar loadCar(const std::filesystem::path& model, std::string id) {
    LoadedCar out;
    out.file = model;
    out.id = std::move(id);
    out.model = loadModel(model);
    // A model on its own is shown as it is
    out.data = carOfModel(model);
    out.mod = modCarOf(model);
    if (!out.data)
        return out;
    out.bodyDrop = floorGap(out.model, *out.data).value_or(0.0);
    // The car's own bank, as the web plays it; without one, or with one that can't be read here, the engine loops
    // built into the program
    out.soundSource = {.limiterRpm = out.data->gearbox.limiter, .physicsLimiterRpm = std::nullopt};
    if (const std::optional<ModSound> bank = modSoundOf(model)) {
        try {
            auto files = std::make_shared<CarSoundFiles>(bankFiles(bank->folder));
            for (const std::string& note : files->bank->notes)
                out.notes.push_back("Sound bank: " + note);
            out.soundSource = {.limiterRpm = bank->limiterRpm, .physicsLimiterRpm = out.data->gearbox.limiter};
            out.sound = std::move(files);
        } catch (const std::exception& e) {
            out.notes.push_back(std::string(e.what()) + "\nThe built-in engine sound plays instead.");
        }
    }
    if (!out.sound)
        out.sound = std::make_shared<CarSoundFiles>(bundledLoops());
    return out;
}

LoadedTrack loadTrackScene(const std::filesystem::path& data, std::string id) {
    LoadedTrack out{data, std::move(id), Track(loadTrack(data)), {}};
    out.scenery = makeTrackScenery(out.track, paintTrackPictures());
    return out;
}

} // namespace lcd
