#pragma once

// A car's sound bank: its engine recorded as loops at a row of revs, on and off the throttle, from outside and from
// the cockpit, crossfaded as the revs and the throttle move (the web's `lc26-audio.ts`, `Lc26SoundBank`).
//
// What a bank may have here is what the banks at hand use (the Bonneville's): the engine loops with their own gain,
// throttle and pitch tables, the throttle curves and gains, a flat engine, a revs floor and the gearbox's style. A
// manifest with anything else (turbo or transmission loops, one-shots, backfires, granular sweeps, skid, wind and
// other ambient loops, tone stages, ...) is refused, naming it, rather than played without it.

#include "audio/nodes.hpp"
#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"
#include "audio/sound_random.hpp"

#include <array>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// Points [x, y], x rising: read between them in straight lines, held flat past the ends
using SoundTable = std::vector<std::array<double, 2>>;

/// The web's `lerpTable`. An empty table gives x back
double lerpTable(const SoundTable& table, double x);

/// Outside and in the cockpit
enum SoundView : std::size_t { kOutside = 0, kInside = 1 };

/// A bank's `manifest.json`, the parts of it played here
struct SoundBankManifest {
    struct Loop {
        std::string file;
        /// On the throttle (on-load), or off it (the overrun)
        bool on = true;
        /// The revs it was recorded at: it plays at its own pitch there
        double rpm = 0.0;
        /// Its gain over the revs; empty: the loops of a layer are crossfaded with their neighbours instead
        SoundTable gain;
        /// With `gain`, its own gain over the throttle
        SoundTable throttle;
        /// Its playback rate over the revs, in place of revs / `rpm`
        SoundTable rate;
    };
    struct LayerGains {
        SoundTable on;
        SoundTable off;
    };

    double sampleRate = 48'000.0;
    /// Per view
    std::array<std::vector<Loop>, 2> engine;
    std::array<SoundTable, 2> throttleCurve;
    std::array<std::optional<LayerGains>, 2> throttleGain;
    /// The engine heard as the loops have it, with no low-pass or shelf following the revs and load
    bool flatEngine = false;
    std::optional<double> rpmFloor;
    /// A road car's clutch (true) or a race car's sequential box
    bool manualShift = false;
    std::optional<double> clutchSeconds;
    std::optional<double> cutSeconds;
    /// `lift`: the revs above which a lift pops and crackles, and the chance of a pop on a down-shift's blip
    std::optional<double> popMinRpm;
    std::optional<double> crackleMinRpm;
    std::optional<double> downshiftPopChance;
};

/// Reads a manifest.
/// @throws std::runtime_error listing every problem: a value of the wrong kind, or one not played here
SoundBankManifest readBankManifest(std::string_view json);

/// One loop of a bank: its source started when it is to be heard (somewhere in it by chance) and stopped after
/// 0.4 s unheard (the web's `LoopVoice`)
class LoopVoice {
public:
    LoopVoice(SoundGraph& graph, SoundNode& destination, double key, SoundRandom& random);

    /// Where it sits on its grid's axis
    double key;
    /// Nothing plays without one
    std::shared_ptr<const SoundBuffer> buffer;

    /// @param wakeRate the pitch it starts at if it wakes now; < 0: `rate`
    void set(double target, double rate, double now, double dt, double tau, double pitchTau = 0.02,
             double wakeRate = -1.0);
    void stop();

private:
    BufferSourceNode& source_;
    GainNode& gain_;
    SoundRandom& random_;
    bool playing_ = false;
    double silentFor_ = 0.0;
    bool wasActive_ = false;
};

/// Loops along an axis (the revs), crossfaded with their neighbours or each at its own gain over it (`LoopGrid`)
class LoopGrid {
public:
    LoopGrid(SoundGraph& graph, SoundNode& destination, const std::vector<const SoundBankManifest::Loop*>& loops,
             SoundRandom& random);

    /// The voice at a key; null if none
    LoopVoice* voiceFor(double key);
    /// @param throttle where the loops' own throttle gains are read; < 0: not applied
    void update(double x, double level, bool pitched, double now, double dt, double tau, double pitchTau = 0.02,
                double rateScale = 1.0, double throttle = -1.0);

private:
    std::vector<std::unique_ptr<LoopVoice>> voices_;
    std::vector<const SoundTable*> gains_;
    std::vector<const SoundTable*> throttles_;
    std::vector<const SoundTable*> rates_;
    bool hasGains_ = false;
    bool hasThrottles_ = false;
    bool hasRates_ = false;
    double glideX_ = 0.0;
    double glideTarget_ = 0.0;
    double glideTau_ = 0.02;
    double glideT_ = -1.0;
};

/// What the bank hears each frame
struct BankInputs {
    double rpm = 0.0;
    /// The load the engine gives, 0 to 1: the pedal less the traction control's cut
    double throttle = 0.0;
    /// The driver's pedal
    double pedal = 0.0;
    int gear = 0;
    double speedKmh = 0.0;
    /// Turbo boost over the air's (bar)
    double boostBarGauge = 0.0;
    bool inside = false;
    double limiterRpm = 0.0;
    bool stalled = false;
};

/// A bank playing (`Lc26SoundBank`): built with every file it needs decoded
class SoundBank {
public:
    /// @param files the manifest's files decoded, by name: each one it names has to be there
    /// @throws std::runtime_error naming a missing file
    SoundBank(SoundGraph& graph, SoundNode& destination, const SoundBankManifest& manifest,
              const std::map<std::string, std::shared_ptr<const SoundBuffer>>& files, SoundRandom& random);

    /// One frame of the car
    void update(const BankInputs& in, double dt);
    /// After a gap: the next frame takes the gear and pedal as they are
    void resync();

private:
    void exhaustPop(double when);

    SoundGraph& graph_;
    const SoundBankManifest manifest_;
    SoundRandom& random_;
    GainNode& bus_;
    BiquadNode& engineFilter_;
    BiquadNode& engineShelf_;
    std::array<GainNode*, 2> viewBus_{};
    /// Per view: the on-load and overrun loops
    std::array<std::unique_ptr<LoopGrid>, 2> on_;
    std::array<std::unique_ptr<LoopGrid>, 2> off_;
    double rpmLow_ = 0.0;
    double rpmHigh_ = 0.0;

    double smoothThrottle_ = 0.0;
    bool primed_ = false;
    double prevThrottle_ = 0.0;
    int prevGear_ = 0;
    double audioRpm_ = 0.0;
    double upshiftTimer_ = 0.0;
    double upshiftLength_ = 0.0;
    double downshiftTimer_ = 0.0;
    double liftTimer_ = 0.0;
    double popCooldown_ = 0.0;
    /// 0 outside, 1 in the cockpit
    double viewMix_ = 0.0;
};

} // namespace lcd
