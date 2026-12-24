#pragma once

// The menus' sounds, as upstream's src/lib/audio/ui-sound.ts plays its recorded sets: a short cue for each
// thing the player does, a different take each time, a touch off in pitch and level, through a soft limiter
// and a room. Its fourth set, made in the browser for when no file loads, is left out.

#include "audio/nodes.hpp"
#include "audio/shaper.hpp"
#include "audio/sound_random.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// The web's UI_SOUND_EVENTS, in its order
enum class UiCue : std::uint8_t {
    Move,
    Confirm,
    Back,
    Refuse,
    ToggleOn,
    ToggleOff,
    Tab,
    Tick,
    Open,
    Close,
    Notify,
    Start,
    HoldProgress,
    HoldDone,
};
inline constexpr std::size_t kUiCues = 14;
/// The web's name for it: "move", "toggleOn"
std::string_view nameOf(UiCue cue);
std::optional<UiCue> uiCueNamed(std::string_view name);

enum class UiSoundSet : std::uint8_t { Felt, Desk, Marimba };
inline constexpr std::size_t kUiSoundSets = 3;
/// Its name in the settings and its folder's: "felt"
std::string_view nameOf(UiSoundSet set);
std::optional<UiSoundSet> uiSoundSetNamed(std::string_view name);

/// The sets' takes, decoded: by set, cue, take
struct UiSoundTakes {
    std::array<std::array<std::vector<std::shared_ptr<const SoundBuffer>>, kUiCues>, kUiSoundSets> takes;
};
/// Gives a file of the sets, such as "felt/move-1.ogg"; empty when there is none
using UiSoundFiles = std::function<std::vector<std::byte>(const std::string& name)>;
/// Reads every set. A take that can't be read is left out: its cue plays the others, or stays silent.
/// @throws std::runtime_error when a set has none at all
UiSoundTakes readUiSounds(const UiSoundFiles& files, double sampleRate = kSampleRate);

/// How a cue is played (PlayOptions)
struct UiPlay {
    /// 0 to 1, for a cue that follows a value: its pitch climbs with it
    std::optional<double> value = {};
    /// -1 left to 1 right
    double pan = 0.0;
    double db = 0.0;
    /// The least time since the last such cue (ms), in place of the cue's own
    std::optional<double> gapMs = {};
    /// Seconds from now
    double delay = 0.0;
    /// Even if one has just sounded
    bool force = false;
};

/// The menus' sounds as part of a sound graph: made before it starts, then played from its thread
class UiSound {
public:
    /// @param takes outlive this
    /// @param level the interface's own volume times the player's, 0 to 1
    UiSound(SoundGraph& graph, SoundNode& out, const UiSoundTakes& takes, UiSoundSet set, double level,
            std::uint32_t seed);

    /// The set and the level from now on, eased
    void apply(UiSoundSet set, double level);
    /// Plays a cue now, unless one like it has just sounded; the oldest give way when too many sound
    bool play(UiCue cue, const UiPlay& how);
    /// Fades the cues of this kind that began less than `within` seconds ago: what the player did was
    /// something else
    void steal(UiCue cue, double within);
    /// Plays a cue at a time of the graph's clock, giving no way to others: a sequence laid out ahead (the
    /// web's renderUiSequence, which the reference plays)
    bool place(UiCue cue, double at, const UiPlay& how) { return add(cue, at, how, false); }
    /// Something sounds, or is about to
    bool sounding() const { return count_ > 0; }
    /// Lets go of what has ended: before each quantum
    void tidy();

private:
    struct Voice {
        BufferSourceNode* source = nullptr;
        GainNode* out = nullptr;
        PanNode* pan = nullptr;
        GainNode* send = nullptr;
        UiCue cue = UiCue::Move;
        double start = 0.0;
        double end = 0.0;
    };
    /// What the web's Performer keeps of each cue
    struct Past {
        std::optional<double> last;
        int run = 0;
        std::optional<std::size_t> take;
    };
    /// Ten sound at once, and the ones that gave way fade out beside them
    static constexpr std::size_t kVoices = 24;

    bool add(UiCue cue, double at, const UiPlay& how, bool live);
    void fade(Voice& voice, double at, double tau);
    Past& pastOf(UiCue cue) { return past_[static_cast<std::size_t>(cue)]; }

    SoundGraph& graph_;
    const UiSoundTakes& takes_;
    UiSoundSet set_;
    double level_;
    SoundRandom random_;
    GainNode* drive_ = nullptr;
    GainNode* makeup_ = nullptr;
    BiquadNode* warm_ = nullptr;
    GainNode* out_ = nullptr;
    std::array<Voice, kVoices> voices_;
    /// The voices in use, oldest first, then the free ones
    std::array<std::size_t, kVoices> order_{};
    std::size_t count_ = 0;
    std::array<Past, kUiCues> past_;
};

/// One cue for one thing the player did (upstream's useUiSound.ts): what a press brings about in the same
/// moment is gathered, and only the strongest plays. One that comes within 80 ms of another gives way to it,
/// or takes its place if it is stronger.
class UiCueGatherer {
public:
    struct Candidate {
        UiCue cue = UiCue::Move;
        std::optional<double> value = {};
        /// The focus followed the mouse: quieter, and no more than ten a second
        bool hover = false;
    };
    struct Steal {
        UiCue cue;
        double within;
    };
    struct Result {
        std::vector<Steal> steals;
        /// Which candidate plays, its cue, and how
        std::optional<std::size_t> played;
        UiCue cue = UiCue::Move;
        UiPlay how;
        /// A message came in: heard as well, after the other
        std::optional<UiPlay> notify;
    };

    void add(const Candidate& candidate) { gathered_.push_back(candidate); }
    bool empty() const { return gathered_.empty(); }
    /// @param nowMs any steady clock
    Result take(double nowMs);

private:
    struct Played {
        UiCue cue;
        int strength;
        double at;
    };
    std::vector<Candidate> gathered_;
    std::optional<Played> played_;
};

} // namespace lcd
