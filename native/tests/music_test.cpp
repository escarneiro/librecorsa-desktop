#include "audio/music.hpp"
#include "audio/music_file.hpp"
#include "audio/music_folder.hpp"
#include "audio/music_mix.hpp"
#include "audio/music_player.hpp"
#include "made_up_sound.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <SDL3/SDL_init.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

using Json = nlohmann::json;
using lcd::MusicDecks;
using lcd::MusicDial;
using lcd::MusicPool;

namespace {

std::vector<char> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in, path);
    return {std::istreambuf_iterator<char>(in), {}};
}

const Json& reference() {
    static const Json json = [] {
        const char* folder = std::getenv("LCD_MUSIC_REFERENCE");
        const std::vector<char> text =
            readFile(std::string(folder != nullptr ? folder : LCD_REPOSITORY "/native/tests") +
                     "/music_reference.json");
        return Json::parse(text.begin(), text.end());
    }();
    return json;
}

/// The tool's chance
std::function<double()> dice(std::uint32_t seed) {
    return [a = seed]() mutable {
        a += 0x6d2b79f5u;
        std::uint32_t t = (a ^ (a >> 15)) * (1u | a);
        t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    };
}

constexpr std::size_t kTone = 7680;

/// A piece's sound: two tones of its own
struct Tone : lcd::MusicSource {
    explicit Tone(std::size_t index) {
        for (std::size_t side = 0; side < 2; side++)
            for (std::size_t f = 0; f < kTone; f++)
                data[side][f] = static_cast<float>(
                    0.4 * std::sin(2.0 * std::numbers::pi * static_cast<double>(f) *
                                   static_cast<double>(20 + 7 * index + 31 * side) / kTone));
    }
    bool read(std::span<float> left, std::span<float> right) noexcept override {
        for (std::size_t i = 0; i < left.size(); i++) {
            left[i] = data[0][at];
            right[i] = data[1][at];
            at = (at + 1) % kTone;
        }
        return true;
    }
    std::array<std::array<float, kTone>, 2> data{};
    std::size_t at = 0;
};

/// The tool's stand-ins for the files: they take a while to load and to seek, some can't be played
class PretendDecks : public MusicDecks {
public:
    PretendDecks(const std::vector<lcd::MusicTrack>& tracks, std::vector<double> lengths,
                 std::vector<std::string> broken, std::vector<double> waits)
        : tracks_(tracks), lengths_(std::move(lengths)), broken_(std::move(broken)),
          waits_(std::move(waits)) {}

    struct Deck {
        State state;
        double busyUntil = -1.0;
        int index = -1;
    };

    State state(int deck) const override { return of(deck).state; }
    void load(int deck, const lcd::MusicTrack& track) override {
        Deck& it = of(deck);
        it = {};
        for (std::size_t i = 0; i < tracks_.size(); i++)
            if (tracks_[i].id == track.id)
                it.index = static_cast<int>(i);
        it.state.length = lengths_[static_cast<std::size_t>(it.index)];
        wait(it);
    }
    void seek(int deck, double time) override {
        of(deck).state.time = time;
        of(deck).state.seeking = true;
        wait(of(deck));
    }
    void play(int deck) override { of(deck).state.paused = false; }
    void pause(int deck) override { of(deck).state.paused = true; }
    void move(MusicDial dial, int deck, double to, double seconds, lcd::MusicMove::Shape shape) override {
        if (mix != nullptr)
            mix->move(dial, deck, to, seconds, shape);
    }

    void pass(double now, double seconds) {
        now_ = now;
        for (Deck& it : decks) {
            it.state.ended = false;
            if (it.state.paused || it.state.busy || it.index < 0)
                continue;
            it.state.time += seconds;
            if (it.state.time >= *it.state.length) {
                it.state.time = *it.state.length;
                it.state.paused = true;
                it.state.ended = true;
            }
        }
        for (Deck& it : decks) {
            if (!it.state.busy || it.busyUntil > now)
                continue;
            it.state.busy = it.state.seeking = false;
            it.state.failed =
                std::ranges::find(broken_, tracks_[static_cast<std::size_t>(it.index)].id) != broken_.end();
        }
    }
    void doneTelling() {
        for (Deck& it : decks)
            it.state.ended = false;
    }

    std::array<Deck, lcd::kMusicDecks> decks;
    lcd::MusicMix* mix = nullptr;

private:
    Deck& of(int deck) { return decks[static_cast<std::size_t>(deck)]; }
    const Deck& of(int deck) const { return decks[static_cast<std::size_t>(deck)]; }
    void wait(Deck& it) {
        it.busyUntil = std::max(it.busyUntil, now_ + waits_[asked_++ % waits_.size()]);
        it.state.busy = true;
    }

    const std::vector<lcd::MusicTrack>& tracks_;
    std::vector<double> lengths_;
    std::vector<std::string> broken_;
    std::vector<double> waits_;
    std::size_t asked_ = 0;
    double now_ = 0.0;
};

lcd::MusicInputs inputsOf(const Json& frame) {
    using In = lcd::MusicInputs;
    In in;
    const std::string phase = frame.at("phase");
    in.phase = phase == "loading" ? In::Phase::Loading
               : phase == "title" ? In::Phase::Menus
                                  : In::Phase::Driving;
    const std::string race = frame.value("race", "");
    in.race = race == "lights"     ? In::Race::Lights
              : race == "racing"   ? In::Race::Racing
              : race == "finished" ? In::Race::Finished
                                   : In::Race::None;
    in.replaying = frame.at("replaying");
    in.frozen = frame.at("frozen");
    in.speed = frame.at("speed");
    in.load = frame.at("load");
    in.show = frame.at("show");
    in.showFrom = frame.at("showFrom");
    return in;
}

lcd::MusicLevels levelsOf(const Json& json) {
    return {json.at("volume"), json.at("muted"), json.at("musicMuted"),
            json.at("menu"),   json.at("race"),  json.at("results")};
}

} // namespace

TEST_CASE("the soundtrack is the web version's") {
    const std::vector<lcd::MusicTrack>& tracks = lcd::musicCatalog();
    const Json& theirs = reference().at("tracks");
    REQUIRE(tracks.size() == theirs.size());
    for (std::size_t i = 0; i < tracks.size(); i++) {
        const lcd::MusicTrack& it = tracks[i];
        const Json& other = theirs[i];
        CAPTURE(it.id);
        CHECK(it.id == other.at("id").get<std::string>());
        CHECK(it.title == other.at("title").get<std::string>());
        CHECK(it.composer == other.at("composer").get<std::string>());
        CHECK(it.performer == other.at("performer").get<std::string>());
        CHECK(it.licence == other.at("licence").get<std::string>());
        CHECK(it.source == other.at("source").get<std::string>());
        CHECK(std::array<std::string, 4>{"menu", "race", "results", "show"}.at(
                  static_cast<std::size_t>(it.pool)) == other.at("pool").get<std::string>());
        CHECK(it.gainDb == other.at("gainDb").get<double>());
        CHECK(it.start == other.value("startS", 0.0));
        CHECK(it.end.value_or(-1.0) == other.value("endS", -1.0));
        CHECK(it.opener == other.value("opener", false));
    }
}

TEST_CASE("the music plays as the web version's does in Chromium") {
    const Json& all = reference();
    const char* folder = std::getenv("LCD_MUSIC_REFERENCE");
    const std::vector<char> raw = readFile(
        std::string(folder != nullptr ? folder : LCD_REPOSITORY "/native/tests") + "/music_reference.f32");
    std::vector<float> samples(raw.size() / sizeof(float));
    std::memcpy(samples.data(), raw.data(), samples.size() * sizeof(float));
    const double rate = all.at("sampleRate");
    const std::size_t step = all.at("step");
    const std::size_t kept = all.at("kept");
    const std::vector<lcd::MusicTrack>& tracks = lcd::musicCatalog();
    const auto indexOf = [&](const std::string& id) {
        return static_cast<int>(std::ranges::find(tracks, id, &lcd::MusicTrack::id) - tracks.begin());
    };
    std::size_t first = 0;
    for (const Json& scene : all.at("scenes")) {
        const std::string name = scene.at("name");
        CAPTURE(name);
        lcd::SoundGraph graph(rate);
        lcd::MusicMix mix(graph, graph.destination());
        graph.start();
        PretendDecks decks(tracks, all.at("lengths").get<std::vector<double>>(),
                           all.at("broken").get<std::vector<std::string>>(),
                           scene.at("waits").get<std::vector<double>>());
        decks.mix = &mix;
        lcd::Music music(decks, tracks, dice(all.at("seed")));
        lcd::MusicDirector director;
        std::array<std::optional<Tone>, lcd::kMusicDecks> tones;
        std::array<int, lcd::kMusicDecks> toneOf{-1, -1};
        std::vector<float> heard(2 * step);
        /// Steps in which it isn't the web's to the last digits
        std::set<std::size_t> apart;
        double worst = 0.0;
        double loudest = 0.0;
        std::size_t worstAt = 0;
        std::size_t state = 0;
        std::size_t place = 0;
        const Json& frames = scene.at("frames");
        for (std::size_t k = 0; k < frames.size(); k++) {
            const Json& frame = frames[k];
            const double now = static_cast<double>(k * step) / rate;
            decks.pass(now, k > 0 ? static_cast<double>(step) / rate : 0.0);
            music.update(now);
            decks.doneTelling();
            if (frame.contains("levels"))
                music.setLevels(levelsOf(frame.at("levels")));
            if (frame.contains("off"))
                music.setOff(frame.at("off").get<std::set<std::string>>());
            if (frame.contains("next"))
                music.next();
            if (frame.contains("jump"))
                music.jumpShow(frame.at("jump"));
            music.setCue(director.cue(inputsOf(frame)));
            if (frame.contains("left")) {
                PretendDecks::Deck& on = decks.decks[static_cast<std::size_t>(music.active())];
                if (on.index >= 0 && !on.state.busy)
                    on.state.time =
                        tracks[static_cast<std::size_t>(on.index)].end.value_or(*on.state.length) -
                        frame.at("left").get<double>();
            }
            for (int i = 0; i < lcd::kMusicDecks; i++) {
                const auto at = static_cast<std::size_t>(i);
                const PretendDecks::Deck& it = decks.decks[at];
                const int sounds = !it.state.paused && !it.state.busy ? it.index : -1;
                if (sounds == toneOf[at])
                    continue;
                toneOf[at] = sounds;
                if (sounds >= 0)
                    tones[at].emplace(static_cast<std::size_t>(sounds));
                mix.set(i, sounds >= 0 ? &*tones[at] : nullptr);
            }

            Json is =
                Json::array({music.playing() ? static_cast<int>(*music.playing()) : -1, music.active(),
                             music.current() ? indexOf(music.current()->id) : -1,
                             music.current() ? music.current()->number : 0, music.showAt().has_value()});
            for (int pool = 0; pool < lcd::kMusicPools; pool++)
                is.push_back(music.canPlay(static_cast<MusicPool>(pool)));
            for (int i = 0; i < lcd::kMusicDecks; i++) {
                const lcd::Music::Deck& it = music.deck(i);
                const MusicDecks::State file = decks.state(i);
                is.push_back(Json::array({it.track ? indexOf(it.track->id) : -1, file.paused, file.busy,
                                          it.leaving, it.armed.has_value(), it.ready, it.started}));
            }
            const Json& states = scene.at("states");
            if (state + 1 < states.size() && states[state + 1][0] == k)
                state++;
            CAPTURE(k);
            REQUIRE(is == states[state][1]);
            if (place < scene.at("places").size() && scene.at("places")[place][0] == k) {
                const Json& there = scene.at("places")[place++];
                for (std::size_t i = 0; i < 2; i++) {
                    CHECK(decks.decks[i].state.time ==
                          doctest::Approx(there[1 + i].get<double>()).epsilon(1e-9));
                    CHECK(std::abs(music.fadeOf(static_cast<int>(i)) - there[3 + i].get<double>()) < 2e-9);
                }
            }
            graph.render(heard);
            for (std::size_t i = 0; i < 2 * kept; i++) {
                const double theirs = samples.at(first + 2 * kept * k + i);
                const double off = std::abs(static_cast<double>(heard[i]) - theirs);
                loudest = std::max(loudest, std::abs(theirs));
                if (off > 2e-6)
                    apart.insert(k);
                if (off > worst) {
                    worst = off;
                    worstAt = k;
                }
            }
        }
        first += 2 * kept * frames.size();
        MESSAGE(name << ": worst " << worst << " in step " << worstAt << ", loudest " << loudest);
        // Where a fade cuts another short, a quantum now and then is a little off (3 of these 8442 steps)
        CHECK(apart.size() <= 2);
        CHECK(worst < 3e-4);
    }
    CHECK(first == samples.size());
}

namespace {

/// A sound file of one tone, 24 kHz, one channel
void writeTone(const std::filesystem::path& file, double seconds, double hertz, double level) {
    const auto frames = static_cast<std::uint32_t>(seconds * 24000.0);
    std::ofstream out(file, std::ios::binary);
    const auto number = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++)
            out.put(static_cast<char>(value >> (8 * i)));
    };
    out << "RIFF";
    number(36 + 2 * frames, 4);
    out << "WAVEfmt ";
    number(16, 4);
    number(1, 2);
    number(1, 2);
    number(24000, 4);
    number(48000, 4);
    number(2, 2);
    number(16, 2);
    out << "data";
    number(2 * frames, 4);
    for (std::uint32_t i = 0; i < frames; i++)
        number(static_cast<std::uint32_t>(static_cast<std::int32_t>(
                   32767.0 * level * std::sin(2.0 * std::numbers::pi * hertz * i / 24000.0))) &
                   0xffff,
               2);
}

struct TrialFolder {
    TrialFolder()
        : path(std::filesystem::temp_directory_path() /
               ("lcd-music-" + std::to_string(std::random_device{}()))) {
        REQUIRE(lcd::makeMusicFolder(path));
    }
    ~TrialFolder() { std::filesystem::remove_all(path); }
    std::filesystem::path path;
};

} // namespace

TEST_CASE("the player's music is found in its folder") {
    CHECK(lcd::musicIn("/no/such/folder").empty());
    const TrialFolder folder;
    CHECK(lcd::musicIn(folder.path).empty());
    for (const char* name : {"william-tell.mp3", "air.OGG", "unknown.mp3", "canon-in-d.txt", "race/Zebra.mp3",
                             "race/Alpha.flac", "race/Alpha.mp3", "menu/air.wav", "results/notes.txt"})
        std::ofstream(folder.path / name) << "x";
    std::filesystem::create_directories(folder.path / "race/folder.mp3");
    std::vector<std::string> ids;
    for (const lcd::MusicFile& it : lcd::musicIn(folder.path)) {
        ids.push_back(it.track.id);
        CHECK(std::filesystem::exists(it.file));
    }
    CHECK(ids == std::vector<std::string>{"air", "william-tell", "menu/air", "race/Alpha", "race/Zebra"});
    const lcd::MusicFile own = lcd::musicIn(folder.path)[3];
    CHECK(own.track.title == "Alpha");
    CHECK(own.track.pool == MusicPool::Race);
    CHECK(own.file.extension() == ".flac");
    CHECK(lcd::musicIn(folder.path)[0].track == lcd::musicCatalog()[0]);
}

TEST_CASE("a piece of music is read as it plays") {
    if (!lcd::readsMusic())
        return;
    const TrialFolder folder;
    const lcd::test::HeardInFile instead(folder.path / "heard");
    writeTone(folder.path / "tone.wav", 12.0, 440.0, 0.5);
    std::ofstream(folder.path / "broken.mp3") << "not music";
    const auto waitFor = [](const auto& what) {
        for (int i = 0; i < 1000; i++) {
            if (what())
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    lcd::MusicReader reader;
    const auto broken = reader.open(folder.path / "broken.mp3", 0.0);
    CHECK(waitFor([&] { return broken->failed(); }));
    CHECK(!broken->ready());
    const auto missing = reader.open(folder.path / "missing.mp3", 0.0);
    CHECK(waitFor([&] { return missing->failed(); }));

    for (const double from : {0.0, 3.253, 11.501}) {
        CAPTURE(from);
        const auto stream = reader.open(folder.path / "tone.wav", from);
        REQUIRE(waitFor([&] { return stream->ready(); }));
        CHECK(stream->time() == from);
        CHECK(stream->length().value_or(0.0) == doctest::Approx(12.0));
        CHECK(!stream->ended());
        std::array<float, 128> left{};
        std::array<float, 128> right{};
        left.fill(1.0f);
        right.fill(1.0f);
        std::size_t frames = 0;
        double worst = 0.0;
        while (!stream->ended()) {
            // Slower than it is read, as a device is
            bool got = false;
            REQUIRE(waitFor([&] {
                got = stream->read(left, right);
                return got || stream->ended();
            }));
            if (!got)
                break;
            for (std::size_t i = 0; i < left.size(); i++, frames++) {
                const double at = from + static_cast<double>(frames) / 48000.0;
                if (at > 11.9 || frames < 200)
                    continue;
                worst =
                    std::max(worst, std::abs(left[i] - 0.5 * std::sin(2.0 * std::numbers::pi * 440.0 * at)));
                worst = std::max(worst, static_cast<double>(std::abs(left[i] - right[i])));
            }
        }
        CHECK(std::abs(static_cast<double>(frames) - (12.0 - from) * 48000.0) < 129.0);
        CHECK(stream->time() == doctest::Approx(12.0).epsilon(0.001));
        CHECK(worst < 0.01);
        CHECK(!stream->read(left, right));
    }
    // Its last stretch is shorter than what is asked for: silence after it
    writeTone(folder.path / "short.wav", 0.5, 440.0, 0.5);
    const auto brief = reader.open(folder.path / "short.wav", 0.0);
    REQUIRE(waitFor([&] { return brief->ready(); }));
    std::array<float, 40'000> one{};
    std::array<float, 40'000> two{};
    one.fill(1.0f);
    two.fill(1.0f);
    REQUIRE(waitFor([&] { return brief->read(one, two); }));
    CHECK(brief->ended());
    CHECK(std::ranges::all_of(one.begin() + 24'200, one.end(), [](float v) { return v == 0.0f; }));
    CHECK(std::ranges::all_of(two.begin() + 24'200, two.end(), [](float v) { return v == 0.0f; }));
    CHECK(std::ranges::max(one) > 0.49f);
    // Nothing in it
    writeTone(folder.path / "empty.wav", 0.0, 440.0, 0.5);
    const auto empty = reader.open(folder.path / "empty.wav", 0.0);
    CHECK(waitFor([&] { return empty->failed(); }));
    CHECK(!empty->ready());
    // What nobody has any more isn't read
    const std::weak_ptr<lcd::MusicStream> left = reader.open(folder.path / "tone.wav", 0.0);
    CHECK(waitFor([&] { return left.expired(); }));
}

TEST_CASE("the music is heard on the device, and the device rests without it") {
    if (!lcd::readsMusic())
        return;
    const TrialFolder folder;
    writeTone(folder.path / "menu/one.wav", 30.0, 440.0, 0.5);
    writeTone(folder.path / "race/two.wav", 30.0, 1760.0, 0.5);
    const std::filesystem::path sound = folder.path / "heard";
    const lcd::test::HeardInFile instead(sound);
    std::vector<std::string> problems;
    std::vector<double> marks;
    {
        lcd::MusicPlayer player([&](const std::string& why) { problems.push_back(why); });
        double now = 100.0;
        lcd::MusicCue cue;
        // The picture's time may run faster than the sound's
        const auto play = [&](double seconds, double haste = 1.0) {
            for (double t = 0.0; t < seconds; t += 0.01) {
                now += 0.01 * haste;
                player.update(now);
                player.music().setCue(cue);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            marks.push_back(std::filesystem::exists(sound)
                                ? static_cast<double>(std::filesystem::file_size(sound)) / 8.0 / 48000.0
                                : 0.0);
        };
        player.setFiles(lcd::musicIn(folder.path));
        player.setLevels({});
        cue.pool = MusicPool::Menu;
        CHECK(player.resting());
        play(1.0);
        CHECK(!player.resting());
        REQUIRE(player.music().current());
        CHECK(player.music().current()->id == "menu/one");
        cue.pool = MusicPool::Race;
        play(1.6);
        CHECK(player.music().current()->id == "race/two");
        cue.pool.reset();
        play(1.5);
        CHECK(!player.music().current());
        play(0.5, 20.0);
        CHECK(player.resting());
        // The menus' goes on where it was
        cue.pool = MusicPool::Menu;
        play(1.0);
        CHECK(!player.resting());
        CHECK(player.music().current()->id == "menu/one");
    }
    CHECK(problems.empty());
    const std::vector<char> raw = readFile(sound.string());
    std::vector<float> samples(raw.size() / sizeof(float));
    std::memcpy(samples.data(), raw.data(), samples.size() * sizeof(float));
    // How much of a tone there is in the 0.2 s before a moment
    const auto tone = [&](double until, double hertz) {
        const auto end = static_cast<std::size_t>(until * 48000.0);
        REQUIRE(2 * end <= samples.size());
        double a = 0.0;
        double b = 0.0;
        for (std::size_t i = end - 9600; i < end; i++) {
            const double turn = 2.0 * std::numbers::pi * hertz * static_cast<double>(i) / 48000.0;
            a += static_cast<double>(samples[2 * i]) * std::cos(turn);
            b += static_cast<double>(samples[2 * i]) * std::sin(turn);
        }
        return std::hypot(a, b) / 4800.0;
    };
    CHECK(tone(marks[0], 440.0) == doctest::Approx(0.25).epsilon(0.05));
    CHECK(tone(marks[0], 1760.0) < 0.001);
    CHECK(tone(marks[1], 440.0) < 0.001);
    CHECK(tone(marks[1], 1760.0) > 0.1);
    CHECK(tone(marks[2], 1760.0) < 0.001);
    CHECK(tone(marks.back(), 440.0) > 0.1);
}

TEST_CASE("the music goes on to the next piece, past one that can't be played") {
    if (!lcd::readsMusic())
        return;
    const TrialFolder folder;
    std::ofstream(folder.path / "menu/broken.wav") << "not music";
    writeTone(folder.path / "menu/one.wav", 2.5, 440.0, 0.5);
    writeTone(folder.path / "menu/two.wav", 2.5, 880.0, 0.5);
    writeTone(folder.path / "race/long.wav", 60.0, 440.0, 0.5);
    const lcd::test::HeardInFile instead(folder.path / "heard");
    lcd::MusicPlayer player([](const std::string&) {});
    double now = 0.0;
    lcd::MusicCue cue;
    // Those that began, in their order
    std::vector<std::string> began;
    const auto play = [&](double seconds, const auto& until) {
        for (double t = 0.0; t < seconds && !until(); t += 0.01) {
            now += 0.01;
            player.update(now);
            player.music().setCue(cue);
            if (const auto& it = player.music().current(); it && (began.empty() || began.back() != it->id))
                began.push_back(it->id);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return until();
    };
    player.setFiles(lcd::musicIn(folder.path));
    player.setLevels({});
    cue.pool = MusicPool::Menu;
    CHECK(play(12.0, [&] {
        return std::ranges::count(began, "menu/one") > 0 && std::ranges::count(began, "menu/two") > 0;
    }));
    // The broken one isn't what plays now
    REQUIRE(player.music().current());
    CHECK(player.music().current()->id != "menu/broken");
    began.clear();
    CHECK(play(12.0, [&] { return began.size() >= 3; }));
    CHECK(std::ranges::count(began, "menu/broken") == 0);
}

TEST_CASE("the show's piece goes where the show does") {
    if (!lcd::readsMusic())
        return;
    const TrialFolder folder;
    writeTone(folder.path / "show-new-world.wav", 60.0, 440.0, 0.5);
    const lcd::test::HeardInFile instead(folder.path / "heard");
    lcd::MusicPlayer player([](const std::string&) {});
    player.setFiles(lcd::musicIn(folder.path));
    player.setLevels({});
    double now = 0.0;
    lcd::MusicCue cue;
    cue.pool = MusicPool::Show;
    cue.from = 4.0;
    const auto play = [&](double seconds) {
        for (double t = 0.0; t < seconds; t += 0.01) {
            now += 0.01;
            player.update(now);
            player.music().setCue(cue);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };
    play(1.0);
    CHECK(std::abs(player.music().showAt().value_or(0.0) - 5.0) < 0.5);
    player.music().jumpShow(21.0);
    play(1.0);
    CHECK(std::abs(player.music().showAt().value_or(0.0) - 22.0) < 0.5);
    // And back
    player.music().jumpShow(2.0);
    play(1.0);
    CHECK(std::abs(player.music().showAt().value_or(0.0) - 3.0) < 0.5);
}

TEST_CASE("without a device the music says so once, and is off") {
    if (!lcd::readsMusic())
        return;
    const TrialFolder folder;
    writeTone(folder.path / "menu/one.wav", 5.0, 440.0, 0.5);
    // What other tests began keeps its device
    while (SDL_WasInit(SDL_INIT_AUDIO) != 0)
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "none such");
    std::vector<std::string> problems;
    {
        lcd::MusicPlayer player([&](const std::string& why) { problems.push_back(why); });
        player.setFiles(lcd::musicIn(folder.path));
        player.setLevels({});
        lcd::MusicCue cue;
        cue.pool = MusicPool::Menu;
        for (int i = 0; i < 200; i++) {
            player.update(0.01 * i);
            player.music().setCue(cue);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK(player.resting());
        CHECK(!player.music().current());
        // It stays off
        player.setLevels({.volume = 0.5});
        player.update(3.0);
        player.music().setCue(cue);
        CHECK(!player.music().current());
    }
    SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    CHECK(problems.size() == 1);
}
