#pragma once

// The music: what the director asks for, played on two decks that hand over to each other. Only the
// decisions, on the interface's thread: a deck's file and its sound are somebody else's (`MusicDecks`;
// music_player.hpp). The web's `bgm-controller.ts`, without what a browser needs (a first press, a hidden
// tab).

#include "audio/music_catalog.hpp"
#include "audio/music_director.hpp"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lcd {

inline constexpr int kMusicDecks = 2;

/// What fades, for each deck or for all the music
enum class MusicDial { Fade, Trim, Dry, Pressed, Master, Duck, Lowpass, Carve, Load };
inline constexpr int kMusicDials = 9;
/// Whether each deck has its own
constexpr bool ofDeck(MusicDial dial) {
    return dial <= MusicDial::Pressed;
}
/// What each stands at before it is ever moved
double musicRest(MusicDial dial);

/// One value on its way to another
struct MusicMove {
    /// Evenly; as two sounds cross without a dip between them; by the same share each moment
    enum class Shape { Even, Power, Share };
    double from = 0.0;
    double to = 0.0;
    double begun = 0.0;
    double seconds = 0.0;
    Shape shape = Shape::Even;
    double at(double now) const;
};

/// The two decks as the music sees them
class MusicDecks {
public:
    virtual ~MusicDecks() = default;
    struct State {
        /// In its file (s); where it is being moved to, while it is
        double time = 0.0;
        /// The file's length (s), once known
        std::optional<double> length;
        bool paused = true;
        /// Its file, or its place in it, isn't there yet: it makes no sound, played or not
        bool busy = false;
        /// It is being moved to another place
        bool seeking = false;
        /// The file can't be played
        bool failed = false;
        /// It ran out, which also pauses it
        bool ended = false;
    };
    virtual State state(int deck) const = 0;
    /// Another file, at its beginning and paused
    virtual void load(int deck, const MusicTrack& track) = 0;
    virtual void seek(int deck, double time) = 0;
    virtual void play(int deck) = 0;
    virtual void pause(int deck) = 0;
    /// @param seconds 0 at once
    virtual void move(MusicDial dial, int deck, double to, double seconds, MusicMove::Shape shape) = 0;
};

struct NowPlaying {
    std::string id;
    std::string title;
    std::string composer;
    std::string performer;
    MusicPool pool = MusicPool::Menu;
    /// Another with each piece begun, the same when one is taken up again
    int number = 0;

    bool operator==(const NowPlaying&) const = default;
};

struct MusicLevels {
    /// All sound's
    double volume = 1.0;
    bool muted = false;
    /// Only the music is off: each pool goes on later where it was
    bool off = false;
    /// 0 to 1; 0: nothing of it plays
    double menu = 1.0;
    double race = 1.0;
    double results = 1.0;

    bool operator==(const MusicLevels&) const = default;
};

class Music {
public:
    static constexpr double kCrossfade = 1.0;
    /// The next piece is loaded so long before this one's end
    static constexpr double kArmLead = 20.0;
    /// What plays waits so long for the next to sound
    static constexpr double kHandoverWait = 2.5;

    /// @param random 0 up to 1
    Music(MusicDecks& decks, std::vector<MusicTrack> tracks, std::function<double()> random);
    Music(const Music&) = delete;
    Music& operator=(const Music&) = delete;

    /// Each frame, before anything else is asked
    /// @param now s, on any clock
    void update(double now);
    void setCue(const MusicCue& cue);
    void setLevels(const MusicLevels& levels);
    /// Pieces the player doesn't want
    void setOff(std::set<std::string> ids);
    /// Other files are there now
    void setTracks(std::vector<MusicTrack> tracks);
    /// Another of the same pool; nothing while the music is held
    void next();

    bool canPlay(MusicPool pool) const;
    /// Where the show's piece is (s from its start), while it sounds
    std::optional<double> showAt() const;
    /// The show went to another place in it
    void jumpShow(double to);

    /// None while nothing plays
    const std::optional<NowPlaying>& current() const { return current_; }
    const std::vector<MusicTrack>& tracks() const { return tracks_; }

    /// For the tests
    struct Deck {
        std::optional<MusicTrack> track;
        std::optional<MusicPool> pool;
        /// Another with each work it is given
        int work = 0;
        /// On its way out, or left behind
        bool leaving = false;
        /// When it is paused, or takes the piece that waits for it
        std::optional<double> stopAt;
        int stopOrder = 0;
        /// Loaded for later, from this place on (s)
        std::optional<double> armed;
        bool ready = true;
        bool started = false;
        /// It is to play as soon as it can
        bool starting = false;
        /// Once it is where it should be, it is to sound
        bool soundWhenThere = false;
        double entry = kCrossfade;
        std::string loaded;
        /// What it takes once its last piece has faded
        struct Next {
            MusicTrack track;
            MusicPool pool = MusicPool::Menu;
            double at = 0.0;
            double out = 0.0;
            double entry = 0.0;
        };
        std::optional<Next> next;
    };
    const Deck& deck(int index) const { return decks_[static_cast<std::size_t>(index)]; }
    int active() const { return active_; }
    std::optional<MusicPool> playing() const { return playing_; }
    double fadeOf(int index) const;

private:
    struct Handover {
        int deck = 0;
        int work = 0;
        double out = 0.0;
        double until = 0.0;
        int order = 0;
    };
    struct Held {
        std::string id;
        double time = 0.0;
    };

    Deck& at(int index) { return decks_[static_cast<std::size_t>(index)]; }
    const MusicTrack* track(const std::string& id) const;
    double levelOf(MusicPool pool) const;
    double master() const;
    bool playable(const std::string& id) const { return !off_.contains(id) && !broken_.contains(id); }
    bool anyOf(MusicPool pool) const;
    std::optional<int> armedFor(MusicPool pool) const;
    bool sounding(int index) const;
    void reconcile();
    void playNext(MusicPool pool, double out = kCrossfade, double entry = kCrossfade);
    std::optional<MusicTrack> pick(MusicPool pool);
    void play(const MusicTrack& track, MusicPool pool, double from, bool fresh, double out, double entry,
              bool seek = false);
    void begin(int index, const MusicTrack& track, MusicPool pool, double from, double out, double entry);
    int load(int index, const MusicTrack& track, MusicPool pool);
    /// The pool's next, on the deck that rests
    void arm(MusicPool pool);
    void seek(int index, double to, bool thenSound);
    void announce(const MusicTrack& track, MusicPool pool, bool fresh);
    void start(int index);
    void sound(int index);
    void beginHandover(int index, double out);
    void finishHandover(int index);
    void fadeOthers(int keep, double seconds);
    void silence(double seconds);
    int claim(int index);
    void fadeOut(int index, double seconds);
    void followEnd(int index);
    void ended(int index);
    void failed(int index);
    void runTimers();
    /// The decks told to play that can by now
    void runStarts();
    void moveLoad(double load);
    void move(MusicDial dial, int index, double to, double seconds,
              MusicMove::Shape shape = MusicMove::Shape::Even);
    void fade(int index, double to, double seconds);

    MusicDecks& io_;
    std::vector<MusicTrack> tracks_;
    double now_ = 0.0;
    int order_ = 0;
    std::array<Deck, kMusicDecks> decks_;
    std::array<std::optional<MusicMove>, kMusicDecks> fades_;
    int active_ = 0;
    MusicCue wanted_;
    std::optional<MusicPool> playing_;
    MusicLevels levels_;
    std::set<std::string> off_;
    /// Their files can't be played
    std::set<std::string> broken_;
    /// The same for all the bags
    std::function<double()> random_;
    std::array<MusicBag, kMusicPools> bags_;
    /// Where a pool stopped
    std::map<MusicPool, Held> held_;
    bool opened_ = false;
    int number_ = 0;
    std::optional<Handover> handover_;
    double load_ = 0.0;
    double loadAt_ = 0.0;
    std::optional<double> loadSet_;
    std::optional<NowPlaying> current_;
    std::map<std::string, NowPlaying> announced_;
};

} // namespace lcd
