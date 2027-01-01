#include "audio/music.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

// The web's, in bgm-controller.ts
constexpr double kBase = 0.5;
constexpr double kFinishFade = 1.5;
constexpr double kEntry = 0.05;
constexpr double kSteal = 0.05;
constexpr double kEndLead = 0.3;
constexpr double kTailFade = 1.0;
constexpr double kShowJump = 0.25;
constexpr double kDuckTime = 0.15;
constexpr double kDuckGain = 0.5;
constexpr double kDuckLowpass = 600.0;
constexpr double kOpenLowpass = 20'000.0;
constexpr double kCarveDb = -3.0;
constexpr double kLoadDb = -4.0;
constexpr double kLoadAttack = 1.0;
constexpr double kLoadRelease = 4.0;
constexpr double kPressedTrimDb = -0.9;

double gainOf(double db) {
    return std::pow(10.0, db / 20.0);
}

} // namespace

double musicRest(MusicDial dial) {
    switch (dial) {
    case MusicDial::Fade:
    case MusicDial::Pressed:
    case MusicDial::Carve:
        return 0.0;
    case MusicDial::Lowpass:
        return kOpenLowpass;
    default:
        return 1.0;
    }
}

double MusicMove::at(double now) const {
    if (!(seconds > 0.0) || now >= begun + seconds)
        return to;
    const double x = std::max(0.0, (now - begun) / seconds);
    if (shape == Shape::Share)
        return from * std::pow(to / from, x);
    if (shape == Shape::Power) {
        const double a = x * std::numbers::pi / 2.0;
        return to > from ? from + (to - from) * std::sin(a) : to + (from - to) * std::cos(a);
    }
    return from + (to - from) * x;
}

Music::Music(MusicDecks& decks, std::vector<MusicTrack> tracks, std::function<double()> random)
    : io_(decks), tracks_(std::move(tracks)), random_(std::move(random)),
      bags_{MusicBag([this] { return random_(); }), MusicBag([this] { return random_(); }),
            MusicBag([this] { return random_(); }), MusicBag([this] { return random_(); })} {
    move(MusicDial::Master, 0, master(), 0.0);
}

void Music::update(double now) {
    now_ = now;
    for (int i = 0; i < kMusicDecks; i++) {
        const MusicDecks::State state = io_.state(i);
        if (state.failed) {
            failed(i);
        } else if (!state.busy && !at(i).ready) {
            at(i).ready = true;
            if (std::exchange(at(i).soundWhenThere, false))
                sound(i);
        }
    }
    runStarts();
    runTimers();
    for (int i = 0; i < kMusicDecks; i++) {
        const MusicDecks::State state = io_.state(i);
        if (state.ended)
            ended(i);
        else if (!state.busy && !state.paused)
            followEnd(i);
    }
    runStarts();
}

void Music::setCue(const MusicCue& cue) {
    const bool ducked = wanted_.duck;
    const bool carved = wanted_.carve;
    wanted_ = cue;
    if (cue.duck != ducked) {
        move(MusicDial::Duck, 0, cue.duck ? kDuckGain : 1.0, kDuckTime);
        move(MusicDial::Lowpass, 0, cue.duck ? kDuckLowpass : kOpenLowpass, kDuckTime,
             MusicMove::Shape::Share);
    }
    if (cue.carve != carved)
        move(MusicDial::Carve, 0, cue.carve ? kCarveDb : 0.0, kCrossfade);
    moveLoad(cue.load);
    reconcile();
    // The race's first, while the grid waits
    if (!playing_ && cue.arm && levelOf(*cue.arm) > 0.0)
        arm(*cue.arm);
    runStarts();
}

void Music::setLevels(const MusicLevels& levels) {
    const Deck& deck = at(active_);
    const double was = deck.pool ? levelOf(*deck.pool) : 0.0;
    levels_ = levels;
    move(MusicDial::Master, 0, master(), 0.05);
    // A fade under way goes on unless its end is another now
    if (!deck.leaving && deck.pool && deck.pool == playing_ && levelOf(*deck.pool) != was)
        move(MusicDial::Fade, active_, levelOf(*deck.pool), 0.1);
    reconcile();
    runStarts();
}

void Music::setOff(std::set<std::string> ids) {
    off_ = std::move(ids);
    std::erase_if(held_, [&](const auto& held) { return off_.contains(held.second.id); });
    for (Deck& deck : decks_)
        if (deck.armed && deck.track && off_.contains(deck.track->id))
            deck.armed.reset();
    const Deck& deck = at(active_);
    if (deck.track && !deck.leaving && off_.contains(deck.track->id) && playing_)
        playNext(*playing_);
    else if (playing_ && !current_ && anyOf(*playing_))
        playNext(*playing_);
    runStarts();
}

void Music::setTracks(std::vector<MusicTrack> tracks) {
    if (tracks == tracks_)
        return;
    tracks_ = std::move(tracks);
    broken_.clear();
    std::erase_if(held_, [&](const auto& held) { return track(held.second.id) == nullptr; });
    for (Deck& deck : decks_)
        if (deck.armed && deck.track && track(deck.track->id) == nullptr)
            deck.armed.reset();
    if (playing_ && !current_ && anyOf(*playing_))
        playNext(*playing_);
    runStarts();
}

void Music::next() {
    if (!playing_)
        return;
    held_.erase(*playing_);
    playNext(*playing_);
    runStarts();
}

bool Music::canPlay(MusicPool pool) const {
    return levelOf(pool) > 0.0 && anyOf(pool);
}

std::optional<double> Music::showAt() const {
    const Deck& of = deck(active_);
    if (!of.track || of.pool != MusicPool::Show || of.leaving || !of.started)
        return std::nullopt;
    const MusicDecks::State state = io_.state(active_);
    return state.paused ? std::nullopt : std::optional(state.time - of.track->start);
}

void Music::jumpShow(double to) {
    const Deck& deck = at(active_);
    if (playing_ != MusicPool::Show || !deck.track || deck.pool != MusicPool::Show || deck.leaving)
        return;
    const double from = deck.track->start + std::max(0.0, to);
    if (std::abs(io_.state(active_).time - from) < kShowJump)
        return;
    const MusicTrack track = *deck.track;
    play(track, MusicPool::Show, from, false, kShowJump, kShowJump, true);
    runStarts();
}

const MusicTrack* Music::track(const std::string& id) const {
    const auto found = std::ranges::find(tracks_, id, &MusicTrack::id);
    return found == tracks_.end() ? nullptr : &*found;
}

double Music::master() const {
    return levels_.muted ? 0.0 : kBase * std::clamp(levels_.volume, 0.0, 1.0);
}

double Music::levelOf(MusicPool pool) const {
    if (levels_.off)
        return 0.0;
    // The cars are silent under the show: as loud as in the menus
    const double level = pool == MusicPool::Race      ? levels_.race
                         : pool == MusicPool::Results ? levels_.results
                                                      : levels_.menu;
    return std::clamp(level, 0.0, 1.0);
}

bool Music::anyOf(MusicPool pool) const {
    return std::ranges::any_of(tracks_,
                               [&](const MusicTrack& it) { return it.pool == pool && playable(it.id); });
}

double Music::fadeOf(int index) const {
    const std::optional<MusicMove>& move = fades_[static_cast<std::size_t>(index)];
    return move ? move->at(now_) : 0.0;
}

bool Music::sounding(int index) const {
    return !io_.state(index).paused && fadeOf(index) > 1e-3;
}

std::optional<int> Music::armedFor(MusicPool pool) const {
    for (int i = 0; i < kMusicDecks; i++)
        if (deck(i).armed && deck(i).pool == pool && deck(i).track && playable(deck(i).track->id))
            return i;
    return std::nullopt;
}

void Music::reconcile() {
    const std::optional<MusicPool> pool =
        wanted_.pool && levelOf(*wanted_.pool) > 0.0 ? wanted_.pool : std::nullopt;
    if (pool == playing_)
        return;
    const std::optional<MusicPool> from = std::exchange(playing_, pool);
    const Deck& deck = at(active_);
    if (from && deck.track && deck.pool == from && !deck.leaving) {
        // The menus go on where they were, the others only from a pause between: a race begun again. The
        // show's begins with each show
        if (from != MusicPool::Show && (!pool || from == MusicPool::Menu))
            held_[*from] = {deck.track->id, io_.state(active_).time};
        else
            held_.erase(*from);
    }
    if (!pool) {
        silence(kCrossfade);
        current_.reset();
        return;
    }
    const double out = from == MusicPool::Race && pool == MusicPool::Results ? kFinishFade : kCrossfade;
    if (pool == MusicPool::Show) {
        const std::optional<int> armed = armedFor(*pool);
        const std::optional<MusicTrack> track = armed ? at(*armed).track : pick(*pool);
        if (!track) {
            silence(out);
            current_.reset();
            return;
        }
        play(*track, *pool, track->start + std::max(0.0, wanted_.from), true, out, kEntry);
        return;
    }
    std::optional<Held> resume;
    if (const auto found = held_.find(*pool); found != held_.end()) {
        resume = found->second;
        held_.erase(found);
    }
    const MusicTrack* known = resume && playable(resume->id) ? track(resume->id) : nullptr;
    if (known != nullptr)
        play(MusicTrack(*known), *pool, resume->time, false, out, kCrossfade);
    else
        // Out of silence at once, over other music across it
        playNext(*pool, out, from ? kCrossfade : kEntry);
}

void Music::playNext(MusicPool pool, double out, double entry) {
    if (const std::optional<int> armed = armedFor(pool)) {
        const MusicTrack track = *at(*armed).track;
        play(track, pool, *at(*armed).armed, true, out, entry);
        return;
    }
    const std::optional<MusicTrack> track = pick(pool);
    if (!track) {
        silence(out);
        current_.reset();
        return;
    }
    play(*track, pool, track->start, true, out, entry);
}

std::optional<MusicTrack> Music::pick(MusicPool pool) {
    std::vector<std::string> ids;
    std::vector<std::string> openers;
    for (const MusicTrack& it : tracks_) {
        if (it.pool == pool && playable(it.id))
            ids.push_back(it.id);
        if (it.opener)
            openers.push_back(it.id);
    }
    if (pool != MusicPool::Menu || opened_)
        openers.clear();
    const std::optional<std::string> id = bags_[static_cast<std::size_t>(pool)].next(ids, openers);
    if (!id)
        return std::nullopt;
    opened_ = opened_ || pool == MusicPool::Menu;
    return *track(*id);
}

void Music::play(const MusicTrack& track, MusicPool pool, double from, bool fresh, double out, double entry,
                 bool seek) {
    if (!fresh && !seek) {
        // Taken up again on the deck that has it still
        for (int i = 0; i < kMusicDecks; i++) {
            Deck& holder = at(i);
            if (!holder.track || holder.track->id != track.id || holder.pool != pool || holder.armed ||
                !holder.ready || holder.loaded != track.id)
                continue;
            claim(i);
            active_ = i;
            holder.entry = entry;
            announce(track, pool, false);
            if (io_.state(i).paused) {
                beginHandover(i, out);
                start(i);
            } else {
                handover_.reset();
                fade(i, levelOf(pool), entry);
                fadeOthers(i, out);
            }
            return;
        }
    }
    const auto chosen = [&] {
        for (int i = 0; i < kMusicDecks; i++)
            if (deck(i).armed && deck(i).track->id == track.id && deck(i).pool == pool &&
                std::abs(*deck(i).armed - from) < 0.1)
                return i;
        const int other = 1 - active_;
        if (!sounding(other))
            return other;
        if (!sounding(active_))
            return active_;
        return fadeOf(1) < fadeOf(0) ? 1 : 0;
    }();
    active_ = chosen;
    announce(track, pool, fresh);
    if (!sounding(chosen)) {
        begin(chosen, track, pool, from, out, entry);
        return;
    }
    // Heard still: a short fade before its file goes
    claim(chosen);
    move(MusicDial::Fade, chosen, 0.0, kSteal);
    Deck& deck = at(chosen);
    deck.stopAt = now_ + (kSteal * 1000.0 + 20.0) / 1000.0;
    deck.stopOrder = ++order_;
    deck.next = Deck::Next{track, pool, from, out, entry};
}

void Music::begin(int index, const MusicTrack& track, MusicPool pool, double from, double out, double entry) {
    load(index, track, pool);
    at(index).entry = entry;
    beginHandover(index, out);
    seek(index, from, true);
    start(index);
}

int Music::load(int index, const MusicTrack& track, MusicPool pool) {
    const int work = claim(index);
    Deck& deck = at(index);
    const MusicTrack of = track;
    deck.track = of;
    deck.pool = pool;
    const bool race = pool == MusicPool::Race;
    move(MusicDial::Fade, index, 0.0, 0.0);
    move(MusicDial::Trim, index, gainOf(of.gainDb), 0.0);
    move(MusicDial::Dry, index, race ? 0.0 : 1.0, 0.0);
    move(MusicDial::Pressed, index, race ? gainOf(kPressedTrimDb) : 0.0, 0.0);
    if (deck.loaded != of.id) {
        io_.load(index, of);
        deck.loaded = of.id;
    }
    return work;
}

void Music::arm(MusicPool pool) {
    const int index = 1 - active_;
    // What was held goes on from the deck that kept it
    if (held_.contains(pool) ||
        std::ranges::any_of(decks_, [&](const Deck& it) { return it.armed && it.pool == pool; }) ||
        sounding(index))
        return;
    const std::optional<MusicTrack> track = pick(pool);
    if (!track)
        return;
    load(index, *track, pool);
    at(index).armed = track->start;
    seek(index, track->start, false);
}

void Music::seek(int index, double to, bool thenSound) {
    Deck& deck = at(index);
    const MusicDecks::State state = io_.state(index);
    deck.soundWhenThere = false;
    if (std::abs(state.time - to) < 0.05 && !state.seeking) {
        deck.ready = true;
        if (thenSound)
            sound(index);
        return;
    }
    deck.ready = false;
    deck.soundWhenThere = thenSound;
    io_.seek(index, to);
}

void Music::announce(const MusicTrack& track, MusicPool pool, bool fresh) {
    const auto known = announced_.find(track.id);
    if (fresh || known == announced_.end() || known->second.pool != pool)
        announced_[track.id] = {track.id, track.title, track.composer, track.performer, pool, ++number_};
    current_ = announced_[track.id];
}

void Music::start(int index) {
    Deck& deck = at(index);
    if (deck.leaving || index != active_ || deck.pool != playing_)
        return;
    io_.play(index);
    deck.starting = true;
}

void Music::runStarts() {
    for (int i = 0; i < kMusicDecks; i++) {
        if (!at(i).starting || io_.state(i).busy)
            continue;
        at(i).starting = false;
        at(i).started = true;
        sound(i);
    }
}

void Music::sound(int index) {
    const Deck& deck = at(index);
    if (!deck.started || !deck.ready || !deck.pool || deck.leaving || index != active_)
        return;
    fade(index, levelOf(*deck.pool), deck.entry);
    finishHandover(index);
}

void Music::beginHandover(int index, double out) {
    handover_ = Handover{index, at(index).work, out, now_ + kHandoverWait, ++order_};
}

void Music::finishHandover(int index) {
    if (!handover_ || handover_->deck != index || handover_->work != at(index).work)
        return;
    const double out = handover_->out;
    handover_.reset();
    fadeOthers(index, out);
}

void Music::fadeOthers(int keep, double seconds) {
    for (int i = 0; i < kMusicDecks; i++)
        if (i != keep)
            fadeOut(i, seconds);
}

void Music::silence(double seconds) {
    handover_.reset();
    for (int i = 0; i < kMusicDecks; i++)
        fadeOut(i, seconds);
}

int Music::claim(int index) {
    Deck& deck = at(index);
    deck.work++;
    deck.leaving = false;
    deck.armed.reset();
    deck.started = false;
    deck.starting = false;
    deck.soundWhenThere = false;
    deck.stopAt.reset();
    deck.next.reset();
    return deck.work;
}

void Music::fadeOut(int index, double seconds) {
    Deck& deck = at(index);
    if (deck.leaving)
        return;
    if (io_.state(index).paused) {
        // One loaded for later stays ready
        if (!deck.armed)
            deck.leaving = true;
        return;
    }
    deck.leaving = true;
    deck.next.reset();
    fade(index, 0.0, seconds);
    deck.stopAt = now_ + (seconds * 1000.0 + 80.0) / 1000.0;
    deck.stopOrder = ++order_;
}

void Music::followEnd(int index) {
    const Deck& deck = at(index);
    if (index != active_ || deck.leaving || !deck.track || !deck.pool || deck.pool != playing_ || handover_)
        return;
    const MusicDecks::State state = io_.state(index);
    const double end = deck.track->end ? *deck.track->end
                       : state.length  ? *state.length
                                       : std::numeric_limits<double>::infinity();
    const double left = end - state.time;
    if (deck.pool == MusicPool::Show) {
        // Once only: the start's card waits in silence
        if (left <= kEndLead)
            silence(kTailFade);
        return;
    }
    if (left <= kEndLead)
        playNext(*deck.pool, kTailFade, kEntry);
    else if (left <= kArmLead) {
        const Deck& other = at(1 - index);
        if (!(other.armed && other.pool == deck.pool) && !sounding(1 - index)) {
            const MusicPool pool = *deck.pool;
            if (const std::optional<MusicTrack> track = pick(pool)) {
                load(1 - index, *track, pool);
                at(1 - index).armed = track->start;
                seek(1 - index, track->start, false);
            }
        }
    }
}

void Music::ended(int index) {
    const Deck& deck = at(index);
    if (index != active_ || deck.leaving || !deck.pool || deck.pool != playing_)
        return;
    if (deck.pool == MusicPool::Show)
        silence(kTailFade);
    else
        playNext(*deck.pool, kTailFade, kEntry);
}

void Music::failed(int index) {
    Deck& deck = at(index);
    if (!deck.track || broken_.contains(deck.track->id))
        return;
    broken_.insert(deck.track->id);
    deck.starting = false;
    deck.loaded.clear();
    if (deck.armed) {
        deck.armed.reset();
        return;
    }
    if (index == active_ && !deck.leaving && deck.pool && deck.pool == playing_)
        playNext(*deck.pool);
}

void Music::runTimers() {
    // In the order they were set
    while (true) {
        int first = -1;
        int order = std::numeric_limits<int>::max();
        for (int i = 0; i < kMusicDecks; i++)
            if (at(i).stopAt && *at(i).stopAt <= now_ && at(i).stopOrder < order) {
                first = i;
                order = at(i).stopOrder;
            }
        if (handover_ && handover_->until <= now_ && handover_->order < order) {
            finishHandover(handover_->deck);
            continue;
        }
        if (first < 0)
            return;
        Deck& deck = at(first);
        deck.stopAt.reset();
        if (!deck.next) {
            io_.pause(first);
            deck.starting = false;
            continue;
        }
        const Deck::Next next = *deck.next;
        deck.next.reset();
        if (!deck.leaving && playing_ == next.pool)
            begin(first, next.track, next.pool, next.at, next.out, next.entry);
        runStarts();
    }
}

void Music::moveLoad(double load) {
    const double seconds = std::clamp(now_ - loadAt_, 0.0, 0.5);
    loadAt_ = now_;
    const double target = std::isfinite(load) ? std::clamp(load, 0.0, 1.0) : 0.0;
    load_ += (target - load_) * (1.0 - std::exp(-seconds / (target > load_ ? kLoadAttack : kLoadRelease)));
    if (loadSet_ && now_ - *loadSet_ < 0.1)
        return;
    loadSet_ = now_;
    move(MusicDial::Load, 0, gainOf(kLoadDb * load_), 0.1);
}

void Music::move(MusicDial dial, int index, double to, double seconds, MusicMove::Shape shape) {
    if (dial == MusicDial::Fade)
        fades_[static_cast<std::size_t>(index)] = MusicMove{fadeOf(index), to, now_, seconds, shape};
    io_.move(dial, index, to, seconds, shape);
}

void Music::fade(int index, double to, double seconds) {
    move(MusicDial::Fade, index, to, seconds, MusicMove::Shape::Power);
}

} // namespace lcd
