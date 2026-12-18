#pragma once

// A car's sound bank: its engine recorded as loops at a row of revs, on and off the throttle, from outside and from
// the cockpit, crossfaded as the revs and the throttle move (the web's `lc26-audio.ts`, `Lc26SoundBank`).
//
// All of a bank the web version plays for the player's car: the engine's loops, the turbo's and the transmission's,
// the one-shots (gears, limiter, blow-off, pops and backfires, the rpm sheet's), the skid, the traction control, the
// wind, the tyres rolling and the bodywork. Not played, as in the web version for the player's car: the engine heard
// from ahead (an opponent's), the driveline's and the electric machine's loops (no physics here gives their shafts or
// power). A `granular` bank's recorded sweeps aren't played: its loops are, as the web version does where it can't run
// them (`SoundBankManifest::notes` says so).

#include "audio/nodes.hpp"
#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"
#include "audio/sound_random.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

/// An FMOD three-band EQ (`Eq3Stage`): the low, mid and high bands' gains (dB), the two crossovers (Hz), and the
/// slope (0, 1 or 2: 12, 24 or 48 dB an octave)
struct Eq3Stage {
    std::array<double, 3> db{};
    std::array<double, 2> hz{};
    double slope = 0.0;
};

/// A bank's `manifest.json`, the parts of it played here
struct SoundBankManifest {
    /// A loop on a grid: the engine's (by the revs), the turbo's (boost) or the transmission's (road speed)
    struct Loop {
        std::string file;
        /// On the throttle (on-load), or off it (the overrun)
        bool on = true;
        /// Where it sits on its grid's axis: the revs it was recorded at, the boost, the speed. It plays at its own
        /// pitch there
        double key = 0.0;
        /// Its gain along the axis; empty: the loops of a layer are crossfaded with their neighbours instead
        SoundTable gain;
        /// With `gain`, its own gain over the throttle
        SoundTable throttle;
        /// Its playback rate along the axis, in place of x / `key`
        SoundTable rate;
        /// With `gain`, its own gain over the engine's revs (a transmission's)
        SoundTable byRpm;
        /// Its track's live EQs, after its pitch change (a transmission's)
        std::vector<Eq3Stage> eq;
    };
    struct LayerGains {
        SoundTable on;
        SoundTable off;
    };
    /// A one-shot: `role` is when it plays (gear_up, limiter, pop_ext, backfire_int, ...)
    struct Oneshot {
        std::string file;
        std::string role;
        /// Its own level and playback rate, times those it is asked for
        std::optional<double> gain;
        std::optional<double> rate;
    };
    /// A one-shot on an engine's rpm sheet: once each time the revs enter [low, high)
    struct RpmShot {
        std::string file;
        double rpm = 0.0;
        double low = 0.0;
        std::optional<double> high;
        SoundTable gain;
        SoundTable throttle;
        double delay = 0.0;
    };
    struct Skid {
        std::string file;
        /// Its level at a full skid, and its pitch: without them it plays at the level and rate it is given
        std::optional<double> gain;
        std::optional<double> rate;
    };
    struct Traction {
        std::string file;
        /// Per view: level and pitch (a view not given is 0), and its gain over the time since the cut ended
        std::optional<std::array<double, 2>> gain;
        std::optional<std::array<double, 2>> rate;
        SoundTable release;
    };
    /// The wind, the tyres rolling, the bodywork's rattle
    struct Ambient {
        std::string file;
        /// Read over the bodywork's movement (0 to 1) instead of the road speed
        bool byBodywork = false;
        /// Its event's own curves (none: the web's made-up ones)
        SoundTable gain;
        SoundTable rate;
        std::array<double, 2> view{1.0, 1.0};
    };
    /// The source's backfire: one per lift of the pedal
    struct Backfire {
        double triggerGas = 0.0;
        double maxGas = 0.0;
        double minRpm = 0.0;
        double maxRpm = 0.0;
        std::array<SoundTable, 2> throttleGain;
        std::array<std::optional<double>, 2> chance;
        std::array<std::optional<double>, 2> pitchJitter;
    };
    /// The control unit's down-shift blip: the throttle up to `level` by `rise`, held to `hold`, back to none by `end`
    struct Blip {
        double level = 0.0;
        double rise = 0.0;
        double hold = 0.0;
        double end = 0.0;
    };
    struct TransmissionMix {
        SoundTable throttleGain;
        std::array<double, 2> view{};
        std::optional<double> maxSpeed;
    };
    struct LoadFilter {
        double coastHz = 0.0;
        double loadHz = 0.0;
        std::optional<double> tau;
    };
    struct ViewTone {
        double peakHz = 0.0;
        double peakDb = 0.0;
        std::optional<double> peakQ;
        double shelfHz = 0.0;
        double shelfDb = 0.0;
    };

    double sampleRate = 48'000.0;
    /// Per view
    std::array<std::vector<Loop>, 2> engine;
    std::vector<Loop> turbo;
    std::vector<Loop> transmission;
    std::optional<TransmissionMix> transmissionMix;
    std::vector<Oneshot> oneshots;
    std::optional<Backfire> backfire;
    std::array<std::vector<RpmShot>, 2> rpmShots;
    std::array<std::optional<Skid>, 2> skid;
    std::optional<Traction> tractionControl;
    std::optional<Ambient> wind;
    std::optional<Ambient> tyreRolling;
    std::optional<Ambient> bodywork;
    std::array<SoundTable, 2> throttleCurve;
    std::array<std::optional<LayerGains>, 2> throttleGain;
    /// The engine heard as the loops have it, with no low-pass or shelf following the revs and load
    bool flatEngine = false;
    std::optional<double> rpmFloor;
    std::optional<double> limiterRetrigger;
    /// A road car's clutch (true) or a race car's sequential box
    bool manualShift = false;
    std::optional<double> clutchSeconds;
    std::optional<double> cutSeconds;
    /// The engine hears the gearbox through its throttle alone, as the source's event does
    bool throttleCut = false;
    std::optional<Blip> blip;
    std::optional<LoadFilter> loadFilter;
    std::array<std::optional<ViewTone>, 2> viewTone;
    /// `lift`: the revs above which a lift pops and crackles, and the chance of a pop on a down-shift's blip
    std::optional<double> popMinRpm;
    std::optional<double> crackleMinRpm;
    std::optional<double> downshiftPopChance;
    /// What it has that plays otherwise here than in the web version, one line each (none for the banks at hand)
    std::vector<std::string> notes;

    /// Every file it names; the engine's are needed, the others stay silent when missing (as in the web version)
    std::vector<std::string> files() const;
    std::vector<std::string> engineFiles() const;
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
    /// @param destinations per loop (in the order of `loops`), where it plays in place of `destination` (null: there)
    /// @param own the loops' own gain, throttle, rate and revs tables are played (else only their keys: a turbo's)
    LoopGrid(SoundGraph& graph, SoundNode& destination, const std::vector<const SoundBankManifest::Loop*>& loops,
             SoundRandom& random, const std::vector<SoundNode*>& destinations = {}, bool own = true);

    /// The voice at a key; null if none
    LoopVoice* voiceFor(double key);
    /// @param throttle where the loops' own throttle gains are read; < 0: not applied
    /// @param rpm where their own gains over the revs are read; < 0: not applied
    void update(double x, double level, bool pitched, double now, double dt, double tau, double pitchTau = 0.02,
                double rateScale = 1.0, double throttle = -1.0, double rpm = -1.0);
    /// The lowest key, if it has any loops
    std::optional<double> firstKey() const;

private:
    std::vector<std::unique_ptr<LoopVoice>> voices_;
    std::vector<const SoundTable*> gains_;
    std::vector<const SoundTable*> throttles_;
    std::vector<const SoundTable*> rates_;
    std::vector<const SoundTable*> byRpm_;
    bool hasGains_ = false;
    bool hasByRpm_ = false;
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
    /// The skid: its level and playback rate, and how far into it the tyres are (0 to 1)
    double skid = 0.0;
    double skidRate = 1.0;
    double skidAmount = 0.0;
    /// The traction control is cutting the engine
    bool tcActive = false;
    /// How hard the suspension works, 0 to 1
    double bodywork = 0.0;
};

/// A bank playing (`Lc26SoundBank`): built with every file it needs decoded
class SoundBank {
public:
    /// @param files the manifest's files decoded, by name: the engine's loops have to be there; any other missing
    /// stays silent
    /// @throws std::runtime_error naming a missing engine loop
    SoundBank(SoundGraph& graph, SoundNode& destination, const SoundBankManifest& manifest,
              const std::map<std::string, std::shared_ptr<const SoundBuffer>>& files, SoundRandom& random);

    /// One frame of the car
    void update(const BankInputs& in, double dt);
    /// After a gap: the next frame takes the gear and pedal as they are
    void resync();

    /// It has its own skid (the synthesised squeal and scrub are then silent), wind (the synthesised wind too)
    bool hasSkid() const;
    bool hasWind() const;

    /// One-shots that couldn't be played for want of a free voice (none, so far)
    std::size_t oneshotsDropped() const { return dropped_; }

private:
    /// A one-shot playing: its source and gain, kept from the start (the graph takes no new nodes once it plays)
    struct ShotVoice {
        BufferSourceNode* source = nullptr;
        GainNode* gain = nullptr;
        /// Counts its plays: what follows a play leaves the voice alone once it plays another
        std::uint64_t plays = 0;
    };
    struct RpmShotPlaying {
        ShotVoice* voice = nullptr;
        std::uint64_t play = 0;
        const SoundBankManifest::RpmShot* entry = nullptr;
        std::size_t view = 0;
        std::size_t index = 0;
        double endsAt = 0.0;
    };
    struct BackfirePlaying {
        ShotVoice* voice = nullptr;
        std::uint64_t play = 0;
        double level = 0.0;
        std::size_t view = 0;
        double endsAt = 0.0;
    };

    /// @return its voice, or null if none played
    ShotVoice* playOneshot(std::string_view role, double gain, double when = 0.0, double rate = 1.0);
    void exhaustPop(std::string_view role, double baseGain, double when);
    void updateRpmShots(double rpm, double throttle, double now);
    double perView(const std::array<double, 2>& levels) const;
    ShotVoice* freeVoice(std::vector<ShotVoice>& pool);
    bool ambient(const SoundBankManifest::Ambient& entry, LoopVoice* voice, const BankInputs& in, double now,
                 double dt, double tau, double scale);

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
    std::unique_ptr<LoopGrid> turboOn_;
    std::unique_ptr<LoopGrid> turboOff_;
    std::unique_ptr<LoopGrid> transOn_;
    std::unique_ptr<LoopGrid> transOff_;
    std::array<std::unique_ptr<LoopVoice>, 2> skidVoices_;
    std::unique_ptr<LoopVoice> tcVoice_;
    std::unique_ptr<LoopVoice> windVoice_;
    std::unique_ptr<LoopVoice> rollingVoice_;
    std::unique_ptr<LoopVoice> bodyworkVoice_;
    /// The one-shots by role, in the manifest's order, each with its own level and rate
    struct Shot {
        std::shared_ptr<const SoundBuffer> buffer;
        double gain = 1.0;
        double rate = 1.0;
    };
    std::map<std::string, std::vector<Shot>, std::less<>> oneshots_;
    /// The last one each role played (`kNone`: none yet), every role in from the start
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    std::map<std::string, std::size_t, std::less<>> lastOneshot_;
    std::vector<ShotVoice> shotPool_;
    /// Per view: the rpm sheet's one-shots' buffers (null for one missing), their voices, and the ones sounding
    std::array<std::vector<std::shared_ptr<const SoundBuffer>>, 2> rpmShotBuffers_;
    std::array<std::vector<ShotVoice>, 2> rpmShotPool_;
    std::vector<RpmShotPlaying> rpmShotsPlaying_;
    std::vector<BackfirePlaying> backfiresPlaying_;
    std::size_t dropped_ = 0;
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
    double limiterCooldown_ = 0.0;
    double tcLevel_ = 0.0;
    /// Since the traction control's cut ended (s)
    double tcOff_ = HUGE_VAL;
    bool backfireArmed_ = false;
    /// Into a down-shift's blip (s); < 0: none
    double blipT_ = -1.0;
    /// Since a `throttleCut` up-shift (s)
    double cutT_ = HUGE_VAL;
    double rpmShotPrev_ = -1.0;
    /// 0 outside, 1 in the cockpit
    double viewMix_ = 0.0;
};

} // namespace lcd
