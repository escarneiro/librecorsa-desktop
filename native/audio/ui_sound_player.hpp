#pragma once

// The menus' sounds playing on the system's device. Nothing is read, and no device opened, until they are
// turned on; the device rests when nothing has sounded for a while.

#include "audio/output.hpp"
#include "audio/sound_graph.hpp"
#include "audio/ui_sound.hpp"
#include "core/latest.hpp"
#include "core/queue.hpp"

#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

/// All of it from one thread, the interface's
class UiSoundPlayer {
public:
    /// @param files called from another thread, once at a time
    /// @param problem told in words when they can't be played: once, not at every try
    UiSoundPlayer(UiSoundFiles files, std::function<void(const std::string&)> problem);
    ~UiSoundPlayer();
    UiSoundPlayer(const UiSoundPlayer&) = delete;
    UiSoundPlayer& operator=(const UiSoundPlayer&) = delete;

    /// @param level the interface's own volume times the player's, 0 while muted
    void set(bool on, UiSoundSet set, double level);
    /// Heard at once; while the files are still being read, once they are, if that takes little time
    void play(UiCue cue, const UiPlay& how, double nowMs);
    void steal(UiCue cue, double within);
    /// Each frame
    void update(double nowMs);
    bool ready() const { return live_ != nullptr; }

private:
    class Live;
    struct Waiting {
        UiCue cue;
        UiPlay how;
        double at;
    };

    void failed(const std::string& why, double nowMs);

    UiSoundFiles files_;
    std::function<void(const std::string&)> problem_;
    bool told_ = false;
    bool on_ = false;
    UiSoundSet set_ = UiSoundSet::Felt;
    double level_ = 0.0;
    std::future<UiSoundTakes> reading_;
    std::optional<double> failedAt_;
    std::optional<Waiting> waiting_;
    std::unique_ptr<Live> live_;
};

} // namespace lcd
