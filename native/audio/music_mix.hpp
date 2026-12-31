#pragma once

// The music's sound: the two decks through what fades them, evens the race's out and dulls all of it in a
// pause. On the sound thread once the graph has started.

#include "audio/music.hpp"
#include "audio/nodes.hpp"
#include "audio/sound_graph.hpp"

#include <array>

namespace lcd {

/// A deck's file as it is heard, frame after frame
class MusicSource {
public:
    virtual ~MusicSource() = default;
    /// The next frames of each side, all of them: silence where there is nothing
    /// @return false if all is silent
    virtual bool read(std::span<float> left, std::span<float> right) noexcept = 0;
};

class MusicMix {
public:
    /// Before the graph starts
    MusicMix(SoundGraph& graph, SoundNode& to);

    // Between quanta

    /// @param source none: silent. It has to last until another is set
    void set(int deck, MusicSource* source);
    void move(MusicDial dial, int deck, double to, double seconds, MusicMove::Shape shape);

private:
    class DeckNode;
    struct Deck {
        DeckNode* source = nullptr;
        GainNode* trim = nullptr;
        GainNode* dry = nullptr;
        GainNode* pressed = nullptr;
        GainNode* fade = nullptr;
    };
    Param& paramOf(MusicDial dial, int deck);

    SoundGraph& graph_;
    std::array<Deck, kMusicDecks> decks_;
    BiquadNode* carve_ = nullptr;
    BiquadNode* lowpass_ = nullptr;
    GainNode* duck_ = nullptr;
    GainNode* load_ = nullptr;
    GainNode* master_ = nullptr;
    std::array<std::array<MusicMove, kMusicDecks>, kMusicDials> moves_;
};

} // namespace lcd
