#pragma once

// The player's car as it sounds (the web's `CarAudio.ts`, `CarAudioEngine`): its engine from the car's sound
// bank, or else the bundled engine loops with synthesised voices under them (or those voices alone), and the
// wind, the tyres' squeal and scrub, the kerbs' roar and rumble, the grass and gravel and what `ContactRig`
// has, through the same compressor and levels as the web's.
//
// Not here yet (milestone 10): a bank's granular engine (its loops play instead).

#include "audio/bundled_loops.hpp"
#include "audio/contact_rig.hpp"
#include "audio/nodes.hpp"
#include "audio/sound_bank.hpp"
#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"
#include "audio/sound_random.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

/// What the car's sound hears of a frame (the web's telemetry fields it reads)
struct CarSoundInputs {
    /// The web's `surface`: kerb when any wheel is on one, else what the front wheels are on
    enum class Surface : std::uint8_t { Asphalt, Kerb, Grass, Runoff };

    double speedKmh = 0.0;
    double rpm = 0.0;
    /// The pedals, 0 to 1
    double throttle = 0.0;
    double brake = 0.0;
    /// 0 neutral, -1 reverse
    int gear = 0;
    /// How much of the throttle the traction control takes, 0 to 1
    double tcCut = 0.0;
    /// The traction control is cutting the engine: a bank's own sound for it plays
    bool tcActive = false;
    /// The driven wheels': their mean speed (rad/s; NaN if nobody knows), and the torque of both (Nm,
    /// negative on the overrun)
    double shaftSpeed = 0.0;
    double shaftTorque = 0.0;
    bool stalled = false;
    /// Absolute: 1 with no boost
    double boostBar = 1.0;
    /// Front left, front right, rear left, rear right
    std::array<double, 4> slipRatios{};
    std::array<double, 4> slipAnglesDeg{};
    /// Both together: 1 where the tyre gives the most force
    std::array<double, 4> combinedSlips{};
    std::array<double, 4> loadsN{3200.0, 3200.0, 3800.0, 3800.0};
    /// How fast the suspension moves (m/s)
    std::array<double, 4> suspensionMs{};
    /// Where the front wheels are
    Surface surface = Surface::Asphalt;
    /// What each wheel is on
    std::array<Surface, 4> wheelSurfaces{};
    /// How far apart the circuit's kerbs have their ridges (m)
    double kerbRidgeM = 0.65;
    /// The discs' (°C), and the front's share of the braking (percent)
    std::array<double, 4> brakeTempsC{};
    double brakeBiasPct = 56.0;
    /// How much of the ground each tyre carries, 0 to 1
    std::array<double, 4> tyreDirt{};
    /// Where on the lap it is (m)
    double along = 0.0;
    /// Heard from the cockpit
    bool inside = false;
    bool paused = false;
    bool muted = false;
    /// The player's volume, 0 to 1
    double volume = 1.0;
    /// The kerbs' own level, 0 to 1.5
    double kerbVolume = 1.0;
};

/// The sound files a car plays, decoded
struct CarSoundFiles {
    /// Its bank, if it has one, and the bank's files by name
    std::optional<SoundBankManifest> bank;
    std::map<std::string, std::shared_ptr<const SoundBuffer>> bankFiles;
    /// The bundled engine loops (public/audio/f1_real_*.wav: low, mid, high, top, overrun); null for one missing
    std::array<std::shared_ptr<const SoundBuffer>, 5> loops;
};

/// The car's rev limiter, and its physics' when the bank was recorded for another (see `CarSoundSource`)
struct CarSoundSource {
    double limiterRpm = 7000.0;
    std::optional<double> physicsLimiterRpm;
    /// Closed wheels, a shell around the driver and steel discs (the web's `GT_MODELS`): all of ours so far
    bool closed = true;
};

/// Tones over the engine: as a rolling start comes near, at its green flag, for a blue one, and to change up;
/// and the GT-Like HUD's: a sector or a lap that is the player's best or anybody's, each step of the start's
/// countdown and its end
enum class RaceCue {
    Count,
    Green,
    Blue,
    Shift,
    SectorGain,
    SectorBest,
    LapGain,
    LapBest,
    StartStep,
    StartGo
};

class CarSound {
public:
    /// Builds its nodes into `graph` (before the graph starts) and plays into `destination`
    /// @throws std::runtime_error from the bank, a file missing
    CarSound(SoundGraph& graph, SoundNode& destination, const CarSoundFiles& files, CarSoundSource source,
             std::uint32_t seed);
    ~CarSound();
    CarSound(const CarSound&) = delete;
    CarSound& operator=(const CarSound&) = delete;

    /// One frame (on the sound thread, between quanta): what the web does each frame with the camera, pause,
    /// mute and `update`. `seconds` since the last one
    void frame(const CarSoundInputs& in, double seconds) noexcept;

    /// After a seek, a restart or a car put back: the next frame takes the gear and pedal as they are
    void resync() noexcept;

    /// Heard at once, but not while paused or muted (on the sound thread, between quanta)
    void play(RaceCue cue) noexcept;

    /// Where other sounds join it, so that the pause, the mute and the volume count for them too. Before the
    /// graph starts
    SoundNode& output() { return *master_; }

    /// The bank plays the engine (else the bundled loops, or the synthesised voices)
    bool usesBank() const { return voice_ == Voice::Bank; }

private:
    enum class Voice { Loading, Bank, Samples, Synth };
    struct Squeal {
        double amp = 0.0;
        double pitch = 0.85;
    };
    struct SampleLayer {
        BundledLoop loop;
        BufferSourceNode* source;
        GainNode* gain;
    };

    void setVoice(Voice voice);
    void setPaused(bool paused);
    void setMuted(bool muted);
    /// 0 to 1; as the web, only a change is heard as one
    void setVolume(double volume);
    void update(const CarSoundInputs& in, double seconds);
    /// How far each side is on the kerbs, 0 to 1
    static std::array<double, 2> kerbSides(const CarSoundInputs& in);
    /// One frame of their roar; gives the ridges crossed a second
    double updateKerbRoar(const CarSoundInputs& in, const std::array<double, 2>& sides, double speedMs,
                          double dt);
    void resetKerbRoar();
    Squeal tyreSqueal(const CarSoundInputs& in) const;
    double bodyworkLevel(const CarSoundInputs& in, double dt);

    SoundGraph& graph_;
    CarSoundSource source_;
    SoundRandom random_;
    CompressorNode* compressor_ = nullptr;
    GainNode* master_ = nullptr;
    GainNode* user_ = nullptr;
    BiquadNode* exhaustFilter_ = nullptr;
    GainNode* sampleBus_ = nullptr;
    OscillatorNode* subOsc_ = nullptr;
    BiquadNode* subFilter_ = nullptr;
    GainNode* subGain_ = nullptr;
    OscillatorNode* turboOsc_ = nullptr;
    GainNode* turboGain_ = nullptr;
    OscillatorNode* axleOsc_ = nullptr;
    GainNode* axleGain_ = nullptr;
    std::shared_ptr<SoundBuffer> noise_;
    OscillatorNode* squealOsc_ = nullptr;
    BiquadNode* squealFilter_ = nullptr;
    GainNode* squealGain_ = nullptr;
    BiquadNode* scrubFilter_ = nullptr;
    GainNode* scrubGain_ = nullptr;
    OscillatorNode* kerbOsc_ = nullptr;
    BiquadNode* kerbFilter_ = nullptr;
    GainNode* kerbGain_ = nullptr;
    BiquadNode* kerbRoarLow_ = nullptr;
    BiquadNode* kerbRoarRattle_ = nullptr;
    /// The roar on each side, left and right: how long it has been on the kerbs, and off them (s)
    struct KerbSide {
        OscillatorNode* ridges = nullptr;
        GainNode* swell = nullptr;
        GainNode* depth = nullptr;
        GainNode* level = nullptr;
        double on = 0.0;
        double off = std::numeric_limits<double>::infinity();
    };
    std::array<KerbSide, 2> kerbSides_;
    BiquadNode* gravelFilter_ = nullptr;
    GainNode* gravelGain_ = nullptr;
    BiquadNode* windFilter_ = nullptr;
    GainNode* windGain_ = nullptr;
    std::array<std::shared_ptr<const SoundBuffer>, 10> cues_;
    BufferSourceNode* cue_ = nullptr;
    std::vector<SampleLayer> samples_;
    std::unique_ptr<SoundBank> bank_;
    std::unique_ptr<ContactRig> rig_;
    Voice voice_ = Voice::Loading;

    bool inside_ = false;
    bool muted_ = false;
    double volume_ = 1.0;
    bool paused_ = false;
    double bodyworkSmoothed_ = 0.0;
    double smoothAccel_ = 0.01;
    double turboLag_ = 0.25;
    int prevGear_ = 0;
    double shiftCutTimer_ = 0.0;
    double smoothedRpm_ = 4200.0;
    bool edgesStale_ = true;
};

} // namespace lcd
