#pragma once

// PannerNode: a sound from a place around the listener, quieter with distance, as Chromium plays it. The
// listener stays at the origin, facing -Z with +Y up, as the web version keeps it: places are given in the
// camera's frame.

#include "audio/head_responses.hpp"
#include "audio/sound_graph.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <span>

namespace lcd {

class PannerNode : public SoundNode {
public:
    /// How it is told which side the sound comes from: by the loudness of each side, or as a head hears it
    /// (best with headphones, and dearer)
    enum class Model { EqualPower, Head };

    /// @param full how near it is as loud as it gets (m); past that it falls off as `full / distance`
    explicit PannerNode(SoundGraph& graph, double full = 1.0);
    /// Where the sound is (m)
    Param x;
    Param y;
    Param z;

    /// Between quanta. A head's hearing starts afresh, with nothing of what came before
    void setModel(Model model);
    Model model() const { return model_; }

private:
    /// Degrees: 0 ahead, + to the right and up
    struct Direction {
        double azimuth = 0.0;
        double elevation = 0.0;
    };

    /// FFTConvolver: folds a sound with a response, 256 frames late
    class Folder {
    public:
        void process(const Spectrum& response, std::span<const float> in, std::span<float> out);
        void reset();

    private:
        std::array<float, kFold> input_{};
        std::array<float, kFold> output_{};
        std::array<float, kFold / 2> overlap_{};
        std::size_t at_ = 0;
        Spectrum work_;
    };

    /// Delay at a k-rate, up to 2 ms
    class Lag {
    public:
        void process(double frames, std::span<const float> in, std::span<float> out);
        void reset();

    private:
        std::array<float, kQuantum + 96> ring_{};
        std::size_t at_ = 0;
    };

    void process() override;
    void processParamsOnly() override;
    double latency() const override;
    double tail() const override;
    bool moving() const;
    static Direction directionOf(float px, float py, float pz);
    float loudnessAt(float px, float py, float pz) const;
    void panByLoudness(std::size_t from, std::size_t count, double azimuth);
    void panByHead(Direction direction);

    double full_;
    Model model_ = Model::EqualPower;
    std::array<float, kQuantum> xs_{};
    std::array<float, kQuantum> ys_{};
    std::array<float, kQuantum> zs_{};
    /// Where it was last placed when still, and what that came to
    std::array<float, 3> last_{};
    bool placed_ = false;
    Direction direction_;
    float loudness_ = 1.0f;

    // Equal power: each side's share for the last azimuth
    double sideAzimuth_ = 0.0;
    int sideChannels_ = 0;
    double leftShare_ = 0.0;
    double rightShare_ = 0.0;

    // The head: two pairs of folders, one fading into the other as the direction changes
    struct Pair {
        Folder left;
        Folder right;
        /// None yet: takes the first direction as it comes
        int azimuth = -1;
        double elevation = 0.0;
    };
    std::shared_ptr<const HeadResponses> head_;
    std::array<Pair, 2> pairs_;
    bool second_ = false;
    float fade_ = 0.0f;
    float fadeStep_ = 0.0f;
    Lag leftLag_;
    Lag rightLag_;
};

} // namespace lcd
