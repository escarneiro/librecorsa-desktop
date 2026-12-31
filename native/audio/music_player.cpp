#include "audio/music_player.hpp"

#include <algorithm>
#include <exception>
#include <random>
#include <utility>

namespace lcd {

namespace {

constexpr double kRestAfter = 8.0;

} // namespace

/// The decks with real files, and the graph on the sound thread
class MusicPlayer::Decks : public MusicDecks, private SoundControl {
public:
    Decks() : mix_(graph_, graph_.destination()) { graph_.start(this); }
    ~Decks() override { output_.reset(); }
    Decks(const Decks&) = delete;
    Decks& operator=(const Decks&) = delete;

    std::vector<MusicFile> files;
    /// Why there is no device
    std::optional<std::string> trouble;

    State state(int deck) const override {
        const Deck& it = of(deck);
        State out;
        out.paused = !it.playing;
        if (it.asked) {
            out.time = it.from;
            out.busy = out.seeking = true;
            return out;
        }
        if (!it.stream)
            return out;
        out.time = it.stream->time();
        out.length = it.stream->length();
        out.failed = it.stream->failed();
        out.busy = out.seeking = !it.stream->ready() && !out.failed;
        out.ended = it.stream->ended();
        out.paused = out.paused || out.ended;
        return out;
    }
    void load(int deck, const MusicTrack& track) override {
        Deck& it = of(deck);
        const auto found =
            std::ranges::find_if(files, [&](const MusicFile& f) { return f.track.id == track.id; });
        it.file = found == files.end() ? std::filesystem::path() : found->file;
        it.playing = false;
        it.from = 0.0;
        it.asked = true;
    }
    void seek(int deck, double time) override {
        of(deck).from = time;
        of(deck).asked = true;
    }
    void play(int deck) override {
        of(deck).playing = true;
        if (!output_ && !trouble)
            try {
                output_.emplace(graph_);
            } catch (const std::exception& e) {
                trouble = e.what();
            }
        wake();
    }
    void pause(int deck) override { of(deck).playing = false; }
    void move(MusicDial dial, int deck, double to, double seconds, MusicMove::Shape shape) override {
        // While the device rests nobody takes it: only where it ends counts
        if (resting() ||
            !orders_.push({.dial = dial, .deck = deck, .to = to, .seconds = seconds, .shape = shape}))
            missed_[static_cast<std::size_t>(dial)][static_cast<std::size_t>(deck)] = to;
    }

    bool resting() const { return !output_ || resting_; }

    /// After all that was asked for in a frame
    void follow(double now) {
        bool any = false;
        for (int i = 0; i < kMusicDecks; i++) {
            Deck& it = of(i);
            if (std::exchange(it.asked, false)) {
                if (it.stream)
                    old_.push_back({std::move(it.stream), 0});
                it.stream = reader_.open(it.file, it.from);
            }
            MusicSource* const heard = it.playing ? it.stream.get() : nullptr;
            if (heard != it.heard && !resting() && orders_.push({.deck = i, .source = heard, .sets = true})) {
                it.heard = heard;
                sent_++;
            }
            any = any || it.playing;
        }
        // A stream the sound thread might still be reading stays until its last order has been taken
        for (Old& it : old_)
            if (it.after == 0 &&
                std::ranges::none_of(decks_, [&](const Deck& d) { return d.heard == it.stream.get(); }))
                it.after = sent_;
        const bool still = resting();
        const unsigned taken = taken_.load(std::memory_order_acquire);
        std::erase_if(old_, [&](const Old& it) { return !output_ || (it.after != 0 && it.after <= taken); });
        if (any || !busyAt_)
            busyAt_ = now;
        if (!still && now - *busyAt_ > kRestAfter) {
            resting_ = true;
            output_->setPaused(true);
        }
    }

private:
    struct Deck {
        std::filesystem::path file;
        double from = 0.0;
        /// Its file is to be opened anew, from there
        bool asked = false;
        bool playing = false;
        std::shared_ptr<MusicStream> stream;
        /// What the sound thread was last told to play
        MusicSource* heard = nullptr;
    };
    struct Old {
        std::shared_ptr<MusicStream> stream;
        unsigned after = 0;
    };
    struct Order {
        MusicDial dial = MusicDial::Fade;
        int deck = 0;
        double to = 0.0;
        double seconds = 0.0;
        MusicMove::Shape shape = MusicMove::Shape::Even;
        MusicSource* source = nullptr;
        bool sets = false;
    };

    Deck& of(int deck) { return decks_[static_cast<std::size_t>(deck)]; }
    const Deck& of(int deck) const { return decks_[static_cast<std::size_t>(deck)]; }

    void wake() {
        busyAt_.reset();
        if (!output_)
            return;
        // What was turned meanwhile, before it sounds again
        for (std::size_t dial = 0; dial < missed_.size(); dial++)
            for (std::size_t deck = 0; deck < missed_[dial].size(); deck++)
                if (const std::optional<double> to = std::exchange(missed_[dial][deck], std::nullopt))
                    orders_.push(
                        {.dial = static_cast<MusicDial>(dial), .deck = static_cast<int>(deck), .to = *to});
        if (std::exchange(resting_, false))
            output_->setPaused(false);
    }

    void beforeQuantum(double) noexcept override {
        while (const std::optional<Order> order = orders_.pop()) {
            if (!order->sets) {
                mix_.move(order->dial, order->deck, order->to, order->seconds, order->shape);
                continue;
            }
            mix_.set(order->deck, order->source);
            taken_.fetch_add(1, std::memory_order_release);
        }
    }

    MusicReader reader_;
    SoundGraph graph_{kSampleRate};
    MusicMix mix_;
    std::array<Deck, kMusicDecks> decks_;
    std::vector<Old> old_;
    Queue<Order, 256> orders_;
    std::array<std::array<std::optional<double>, kMusicDecks>, kMusicDials> missed_;
    unsigned sent_ = 0;
    std::atomic<unsigned> taken_ = 0;
    bool resting_ = false;
    std::optional<double> busyAt_;
    /// Last, so that it stops before the rest goes
    std::optional<AudioOutput> output_;
};

MusicPlayer::MusicPlayer(std::function<void(const std::string&)> problem)
    : problem_(std::move(problem)), decks_(std::make_unique<Decks>()) {
    music_ = std::make_unique<Music>(*decks_, std::vector<MusicTrack>(),
                                     [engine = std::mt19937(std::random_device{}())]() mutable {
                                         return std::uniform_real_distribution<double>(0.0, 1.0)(engine);
                                     });
}

MusicPlayer::~MusicPlayer() = default;

void MusicPlayer::setFiles(std::vector<MusicFile> files) {
    if (files == decks_->files)
        return;
    decks_->files = std::move(files);
    std::vector<MusicTrack> tracks;
    for (const MusicFile& it : decks_->files)
        tracks.push_back(it.track);
    music_->setTracks(std::move(tracks));
}

const std::vector<MusicFile>& MusicPlayer::files() const {
    return decks_->files;
}

void MusicPlayer::setLevels(const MusicLevels& levels) {
    levels_ = levels;
    MusicLevels now = levels;
    now.off = now.off || decks_->trouble.has_value();
    music_->setLevels(now);
}

void MusicPlayer::update(double now) {
    decks_->follow(now);
    music_->update(now);
    // It may have come with the last cue, too
    if (decks_->trouble && !std::exchange(told_, true)) {
        problem_(*decks_->trouble);
        setLevels(levels_);
    }
}

bool MusicPlayer::resting() const {
    return decks_->resting();
}

} // namespace lcd
