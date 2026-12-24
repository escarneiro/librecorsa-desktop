#include "audio/ui_sound_player.hpp"

#include <chrono>
#include <exception>
#include <random>
#include <utility>

namespace lcd {

namespace {

/// The web's IDLE_SUSPEND_MS, ENGINE_WAIT_MS and BANK_RETRY_MS
constexpr double kRestAfterMs = 8'000.0;
constexpr double kWaitMs = 1'200.0;
constexpr double kRetryMs = 30'000.0;

} // namespace

/// The graph on the sound thread
class UiSoundPlayer::Live : private SoundControl {
public:
    Live(UiSoundTakes takes, UiSoundSet set, double level)
        : takes_(std::move(takes)), graph_(kSampleRate),
          sound_(graph_, graph_.destination(), takes_, set, level, std::random_device{}()) {
        tone_.next() = {set, level};
        tone_.publish();
        graph_.start(this);
        output_.emplace(graph_);
    }
    ~Live() override { output_.reset(); }
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;

    void set(UiSoundSet set, double level) {
        tone_.next() = {set, level};
        tone_.publish();
    }
    void send(UiCue cue, const UiPlay& how) { give({cue, how, 0.0}); }
    void steal(UiCue cue, double within) {
        if (!resting_)
            give({cue, {}, within});
    }
    void update(double nowMs) {
        if (!asked_.empty() || sounding_.load(std::memory_order_acquire))
            busyAt_ = nowMs;
        else if (!busyAt_)
            busyAt_ = nowMs;
        if (!resting_ && nowMs - *busyAt_ > kRestAfterMs) {
            resting_ = true;
            output_->setPaused(true);
        }
    }

private:
    struct Asked {
        UiCue cue = UiCue::Move;
        UiPlay how;
        /// More than 0: such cues begun within this time are to give way
        double steal = 0.0;
    };
    struct Tone {
        UiSoundSet set = UiSoundSet::Felt;
        double level = 0.0;
    };

    void give(const Asked& asked) {
        asked_.push(asked);
        if (std::exchange(resting_, false)) {
            busyAt_.reset();
            output_->setPaused(false);
        }
    }
    void beforeQuantum(double) noexcept override {
        sound_.tidy();
        const Tone& tone = tone_.read();
        sound_.apply(tone.set, tone.level);
        while (const auto asked = asked_.pop()) {
            if (asked->steal > 0.0)
                sound_.steal(asked->cue, asked->steal);
            else
                sound_.play(asked->cue, asked->how);
        }
        sounding_.store(sound_.sounding(), std::memory_order_release);
    }

    const UiSoundTakes takes_;
    SoundGraph graph_;
    UiSound sound_;
    Latest<Tone> tone_;
    Queue<Asked, 64> asked_;
    std::atomic<bool> sounding_ = false;
    bool resting_ = false;
    std::optional<double> busyAt_;
    /// Last, so that it stops before the rest goes
    std::optional<AudioOutput> output_;
};

UiSoundPlayer::UiSoundPlayer(UiSoundFiles files, std::function<void(const std::string&)> problem)
    : files_(std::move(files)), problem_(std::move(problem)) {}

UiSoundPlayer::~UiSoundPlayer() = default;

void UiSoundPlayer::set(bool on, UiSoundSet set, double level) {
    set_ = set;
    level_ = level;
    if (on != on_) {
        on_ = on;
        failedAt_.reset();
        if (!on) {
            live_.reset();
            waiting_.reset();
        }
    }
    if (live_)
        live_->set(set, level);
}

void UiSoundPlayer::play(UiCue cue, const UiPlay& how, double nowMs) {
    if (!on_)
        return;
    if (live_)
        live_->send(cue, how);
    else
        waiting_ = Waiting{cue, how, nowMs};
}

void UiSoundPlayer::steal(UiCue cue, double within) {
    if (live_)
        live_->steal(cue, within);
}

void UiSoundPlayer::failed(const std::string& why, double nowMs) {
    failedAt_ = nowMs;
    waiting_.reset();
    if (!std::exchange(told_, true))
        problem_(why);
}

void UiSoundPlayer::update(double nowMs) {
    if (live_) {
        live_->update(nowMs);
        return;
    }
    if (reading_.valid()) {
        if (reading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try {
            UiSoundTakes takes = reading_.get();
            // Turned off meanwhile
            if (!on_)
                return;
            live_ = std::make_unique<Live>(std::move(takes), set_, level_);
        } catch (const std::exception& e) {
            failed(e.what(), nowMs);
            return;
        }
        if (waiting_ && nowMs - waiting_->at <= kWaitMs)
            live_->send(waiting_->cue, waiting_->how);
        waiting_.reset();
        return;
    }
    if (on_ && (!failedAt_ || nowMs - *failedAt_ > kRetryMs))
        reading_ = std::async(std::launch::async, [files = files_] { return readUiSounds(files); });
}

} // namespace lcd
