#include "audio/music_mix.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

// The web's, in bgm-controller.ts
constexpr double kCarveHz = 1000.0;
constexpr CompressorNode::Settings kPress{
    .threshold = -28.0f, .knee = 12.0f, .ratio = 2.0f, .attack = 0.05f, .release = 0.5f};
/// Points of a fade's curve
constexpr int kPoints = 32;

} // namespace

class MusicMix::DeckNode : public SoundNode {
public:
    using SoundNode::SoundNode;
    MusicSource* source = nullptr;

private:
    void process() override {
        out_.channels = 2;
        out_.silent = source == nullptr || !source->read(out_.data[0], out_.data[1]);
        if (out_.silent)
            out_.zero(2);
    }
    bool silenceCarriesOn() const override { return false; }
};

MusicMix::MusicMix(SoundGraph& graph, SoundNode& to) : graph_(graph) {
    const auto gain = [&](MusicDial dial) {
        return &graph.add<GainNode>(static_cast<float>(musicRest(dial)));
    };
    carve_ = &graph.add<BiquadNode>(BiquadNode::Type::Peaking);
    carve_->frequency.set(static_cast<float>(kCarveHz));
    carve_->q.set(1.0f);
    lowpass_ = &graph.add<BiquadNode>(BiquadNode::Type::Lowpass);
    lowpass_->frequency.set(static_cast<float>(musicRest(MusicDial::Lowpass)));
    lowpass_->q.set(0.707f);
    duck_ = gain(MusicDial::Duck);
    load_ = gain(MusicDial::Load);
    master_ = gain(MusicDial::Master);
    for (Deck& deck : decks_) {
        deck.source = &graph.add<DeckNode>();
        deck.trim = gain(MusicDial::Trim);
        deck.dry = gain(MusicDial::Dry);
        deck.pressed = gain(MusicDial::Pressed);
        deck.fade = gain(MusicDial::Fade);
        auto& press = graph.add<CompressorNode>(kPress);
        deck.source->connect(*deck.trim);
        deck.trim->connect(*deck.dry);
        deck.trim->connect(press);
        press.connect(*deck.pressed);
        deck.dry->connect(*deck.fade);
        deck.pressed->connect(*deck.fade);
        deck.fade->connect(*carve_);
    }
    carve_->connect(*lowpass_);
    lowpass_->connect(*duck_);
    duck_->connect(*load_);
    load_->connect(*master_);
    master_->connect(to);
    for (int dial = 0; dial < kMusicDials; dial++)
        for (MusicMove& move : moves_[static_cast<std::size_t>(dial)])
            move.to = musicRest(static_cast<MusicDial>(dial));
}

void MusicMix::set(int deck, MusicSource* source) {
    decks_[static_cast<std::size_t>(deck)].source->source = source;
}

Param& MusicMix::paramOf(MusicDial dial, int deck) {
    Deck& of = decks_[static_cast<std::size_t>(deck)];
    switch (dial) {
    case MusicDial::Fade:
        return of.fade->gain;
    case MusicDial::Trim:
        return of.trim->gain;
    case MusicDial::Dry:
        return of.dry->gain;
    case MusicDial::Pressed:
        return of.pressed->gain;
    case MusicDial::Duck:
        return duck_->gain;
    case MusicDial::Lowpass:
        return lowpass_->frequency;
    case MusicDial::Carve:
        return carve_->gain;
    case MusicDial::Load:
        return load_->gain;
    case MusicDial::Master:
        break;
    }
    return master_->gain;
}

void MusicMix::move(MusicDial dial, int deck, double to, double seconds, MusicMove::Shape shape) {
    const double now = graph_.now();
    Param& param = paramOf(dial, deck);
    MusicMove& move =
        moves_[static_cast<std::size_t>(dial)][static_cast<std::size_t>(ofDeck(dial) ? deck : 0)];
    move = {move.at(now), to, now, seconds, shape};
    param.cancelFrom(now);
    if (!(seconds > 0.0)) {
        param.setAt(static_cast<float>(to), now);
        return;
    }
    param.setAt(static_cast<float>(move.from), now);
    if (shape == MusicMove::Shape::Share) {
        param.rampByShareTo(static_cast<float>(to), now + seconds);
        return;
    }
    if (shape == MusicMove::Shape::Power)
        for (int i = 1; i < kPoints - 1; i++) {
            const double along = seconds * i / (kPoints - 1);
            param.rampTo(static_cast<float>(move.at(now + along)), now + along);
        }
    param.rampTo(static_cast<float>(to), now + seconds);
}

} // namespace lcd
