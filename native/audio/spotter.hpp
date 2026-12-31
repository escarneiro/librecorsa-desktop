#pragma once

// The spotter (the web's `spotter.ts`): a recorded voice that calls the cars alongside the player's, as on a
// team's radio, and a blue flag. `Spotter` says what to call and when, `SpotterVoice` speaks it

#include "audio/nodes.hpp"
#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"
#include "audio/sound_random.hpp"
#include "core/quaternion.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace lcd {

enum class SpotterCall : std::uint8_t {
    CarLeft,
    CarRight,
    ThreeWide,
    ClearLeft,
    ClearRight,
    Clear,
    StillThere,
    BlueFlag
};
constexpr std::size_t kSpotterCalls = 8;

/// The voices as the settings name them: "jim" (George), "clare" (Emma) and "geoffrey" (Adam)
constexpr std::array<std::string_view, 3> kSpotterVoices{"jim", "clare", "geoffrey"};

/// Whom it calls, one frame after the other. A car that hovers at the edge isn't called again and again
class Spotter {
public:
    struct Said {
        /// The call in progress ends
        bool cut = false;
        /// This one is said, in place of the one in progress
        std::optional<SpotterCall> call;
    };

    /// @param now by any clock (s). After a pause of half a second it starts afresh
    /// @param forwards the player's speed (m/s): nothing is called at a crawl
    Said update(double now, const Vector3& position, const Quaternion& orientation, double forwards,
                std::span<const Vector3> others);
    /// Nobody is alongside; the call in progress is the caller's to cut
    void reset();

private:
    enum class Sides { Clear, Left, Right, Both };

    Sides sides_ = Sides::Clear;
    double calledAt_ = -1e9;
    double alongsideSince_ = 0.0;
    bool saidStillThere_ = false;
    double updatedAt_ = -1e9;
};

/// Every voice's clips, decoded
using SpotterClips =
    std::array<std::array<std::shared_ptr<const SoundBuffer>, kSpotterCalls>, kSpotterVoices.size()>;
/// Those built into the program (public/audio/spotter), decoded at the first call and kept
const SpotterClips& spotterClips();

/// What the sound thread is told: the newest order counts
struct SpotterOrder {
    /// Nothing is said, and the call in progress ends
    std::optional<SpotterCall> call;
    /// Its place in `kSpotterVoices`
    std::size_t voice = 0;
    /// 0 to 1
    double volume = 1.0;
    /// Through a team radio's narrow band, with a click before it
    bool radio = true;
    /// From now (s)
    double delay = 0.0;
};

class SpotterVoice {
public:
    /// Builds its nodes into `graph`, before that starts
    SpotterVoice(SoundGraph& graph, SoundNode& destination, const SpotterClips& clips, std::uint32_t seed);
    /// On the sound thread, between quanta
    void take(const SpotterOrder& order) noexcept;

private:
    SoundGraph& graph_;
    SpotterClips clips_;
    SoundRandom random_;
    std::shared_ptr<SoundBuffer> click_;
    BufferSourceNode* clip_ = nullptr;
    /// The clip's ways out: through the radio and beside it
    GainNode* throughRadio_ = nullptr;
    GainNode* straight_ = nullptr;
    BufferSourceNode* squelch_ = nullptr;
    GainNode* squelchLevel_ = nullptr;
};

} // namespace lcd
