#include "audio/sound_file.hpp"
#include "audio/ui_sound.hpp"
#include "core/queue.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// The menus' sounds next to the web version's own (tools/ui-sound-reference.ts), and the rules for what is
// heard

namespace {

using Json = nlohmann::json;
using lcd::UiCue;
using lcd::UiCueGatherer;

const std::filesystem::path kNative = std::filesystem::path(LCD_REPOSITORY) / "native";

std::vector<std::byte> bytesOf(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<char> read{std::istreambuf_iterator<char>(file), {}};
    std::vector<std::byte> bytes(read.size());
    std::ranges::transform(read, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
    return bytes;
}

const lcd::UiSoundTakes& takes() {
    static const lcd::UiSoundTakes read =
        lcd::readUiSounds([](const std::string& name) { return bytesOf(kNative / "audio/ui" / name); });
    return read;
}

/// The menus' sounds in a graph of their own, heard as it goes on
struct Menus : lcd::SoundControl {
    lcd::SoundGraph graph;
    lcd::UiSound sound{graph, graph.destination(), takes(), lcd::UiSoundSet::Felt, 1.0, 5};

    Menus() { graph.start(this); }
    void beforeQuantum(double) noexcept override { sound.tidy(); }
    /// The loudest sample of the next `seconds`
    float loudest(double seconds) {
        std::vector<float> out(static_cast<std::size_t>(seconds * lcd::kSampleRate) * 2);
        graph.render(out);
        float most = 0.0f;
        for (const float v : out)
            most = std::max(most, std::abs(v));
        return most;
    }
};

std::optional<UiCue> heard(UiCueGatherer& gatherer, const std::vector<UiCueGatherer::Candidate>& candidates,
                           double nowMs) {
    for (const auto& c : candidates)
        gatherer.add(c);
    const auto result = gatherer.take(nowMs);
    if (!result.played)
        return std::nullopt;
    return candidates[*result.played].cue;
}

} // namespace

TEST_CASE("the menus' sounds are the web version's" * doctest::skip(!lcd::readsOpus())) {
    // LCD_UI_SOUND_REFERENCE=folder: another recording, for a trial
    const char* other = std::getenv("LCD_UI_SOUND_REFERENCE");
    const std::filesystem::path folder = other ? std::filesystem::path(other) : kNative / "tests";
    std::ifstream file(folder / "ui_sound_scenarios.json");
    REQUIRE(file);
    const Json all = Json::parse(file);
    const std::vector<std::byte> raw = bytesOf(folder / "ui_sound_reference.f32");
    const auto* samples = reinterpret_cast<const float*>(raw.data());
    const auto step = all.at("step").get<std::size_t>();
    const auto kept = all.at("kept").get<std::size_t>();
    std::size_t at = 0;
    for (const Json& run : all.at("runs")) {
        const auto name = run.at("name").get<std::string>();
        CAPTURE(name);
        lcd::SoundGraph graph;
        lcd::UiSound sound(graph, graph.destination(), takes(),
                           lcd::uiSoundSetNamed(run.at("set").get<std::string>()).value(), run.at("level"),
                           run.at("seed"));
        for (const Json& s : run.at("steps")) {
            lcd::UiPlay how;
            if (s.contains("value"))
                how.value = s.at("value").get<double>();
            how.pan = s.value("pan", 0.0);
            how.force = !run.at("limit").get<bool>();
            sound.place(lcd::uiCueNamed(s.at("event").get<std::string>()).value(),
                        0.01 + s.at("at").get<double>(), how);
        }
        graph.start();
        const auto count = run.at("samples").get<std::size_t>();
        std::vector<float> heard(step * 2);
        double worst = 0.0;
        std::size_t worstAt = 0;
        float loudest = 0.0f;
        for (std::size_t k = 0; k < count / (2 * kept); k++) {
            graph.render(heard);
            for (std::size_t side = 0; side < 2; side++)
                for (std::size_t i = 0; i < kept; i++, at++) {
                    const double off =
                        std::abs(static_cast<double>(heard[2 * i + side]) - static_cast<double>(samples[at]));
                    loudest = std::max(loudest, std::abs(samples[at]));
                    if (off > worst) {
                        worst = off;
                        worstAt = k;
                    }
                }
        }
        CAPTURE(worstAt);
        // Under a ten-thousandth of the loudest was measured, with either version's Opus decoder
        CHECK(worst < 1.5e-4 * static_cast<double>(loudest));
    }
    CHECK(at * sizeof(float) == raw.size());
}

TEST_CASE("the menus' sound files" * doctest::skip(!lcd::readsOpus())) {
    for (std::size_t s = 0; s < lcd::kUiSoundSets; s++)
        for (std::size_t c = 0; c < lcd::kUiCues; c++) {
            const auto cue = static_cast<UiCue>(c);
            CAPTURE(lcd::nameOf(cue));
            CHECK(takes().takes[s][c].size() == (cue == UiCue::Move || cue == UiCue::Tick ? 4 : 1));
            CHECK(lcd::uiCueNamed(lcd::nameOf(cue)) == cue);
        }
    CHECK_FALSE(lcd::uiCueNamed("nothing"));
    CHECK_FALSE(lcd::uiSoundSetNamed("synth"));

    // A file missing or broken silences its own take only; a set with none is refused
    const auto without = [](const std::string& gone, bool broken) {
        return lcd::readUiSounds([&](const std::string& name) -> std::vector<std::byte> {
            if (name.find(gone) != std::string::npos)
                return broken ? std::vector<std::byte>(100) : std::vector<std::byte>{};
            return bytesOf(kNative / "audio/ui" / name);
        });
    };
    CHECK(without("felt/move-2.ogg", false).takes[0][0].size() == 3);
    CHECK(without("felt/move-2.ogg", true).takes[0][0].size() == 3);
    CHECK(without("felt/back.ogg", true).takes[0][static_cast<std::size_t>(UiCue::Back)].empty());
    CHECK_THROWS(without("desk/", false));
    CHECK_THROWS(without("manifest.json", true));
    // Cut short at every length, and with bytes changed: refused or read, never a crash
    const std::vector<std::byte> whole = bytesOf(kNative / "audio/ui/felt/move-1.ogg");
    REQUIRE(whole.size() > 500);
    for (std::size_t i = 0; i < whole.size(); i += 7) {
        std::vector<std::byte> bad(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(i));
        try {
            lcd::decodeSound(bad);
        } catch (const std::runtime_error&) {
        }
        bad = whole;
        bad[i] ^= std::byte{0x55};
        try {
            lcd::decodeSound(bad);
        } catch (const std::runtime_error&) {
        }
    }
}

TEST_CASE("how often the menus may sound" * doctest::skip(!lcd::readsOpus())) {
    Menus menus;
    CHECK_FALSE(menus.sound.sounding());
    CHECK(menus.sound.play(UiCue::Move, {}));
    CHECK(menus.sound.sounding());
    // Too soon, unless it has to be heard
    CHECK_FALSE(menus.sound.play(UiCue::Move, {}));
    CHECK(menus.sound.play(UiCue::Move, {.force = true}));
    menus.loudest(0.09);
    // Following the mouse at most ten times a second
    CHECK_FALSE(menus.sound.play(UiCue::Move, {.gapMs = 100.0}));
    CHECK(menus.sound.play(UiCue::Move, {}));
    // All of it rings out, and the graph falls silent
    menus.loudest(4.0);
    CHECK_FALSE(menus.sound.sounding());
    CHECK(menus.loudest(0.5) == 0.0f);

    // Many at once: the older give way, and none is refused for want of room
    int played = 0;
    for (int i = 0; i < 200; i++) {
        played += menus.sound.play(i % 2 == 0 ? UiCue::Start : UiCue::Confirm, {.force = true}) ? 1 : 0;
        CHECK(menus.loudest(0.02) < 0.95f);
    }
    CHECK(played == 200);
    menus.loudest(4.0);

    // The same with every cue in turn
    played = 0;
    for (std::size_t i = 0; i < 280; i++) {
        played += menus.sound.play(static_cast<UiCue>(i % lcd::kUiCues), {.force = true}) ? 1 : 0;
        menus.loudest(0.01);
    }
    CHECK(played == 280);
    menus.loudest(4.0);

    // A move that turned out to be a press is cut short
    const auto after = [&](bool stolen) {
        menus.sound.play(UiCue::Open, {.force = true});
        menus.loudest(0.03);
        if (stolen)
            menus.sound.steal(UiCue::Open, 0.04);
        menus.loudest(0.05);
        const float left = menus.loudest(0.02);
        menus.loudest(4.0);
        return left;
    };
    const float whole = after(false);
    CHECK(whole > 0.001f);
    CHECK(after(true) < 0.2f * whole);
    // But not one that began longer ago
    menus.sound.play(UiCue::Open, {.force = true});
    menus.loudest(0.2);
    menus.sound.steal(UiCue::Open, 0.04);
    menus.loudest(0.1);
    CHECK(menus.sound.sounding());

    // The level, eased
    menus.loudest(4.0);
    menus.sound.apply(lcd::UiSoundSet::Desk, 0.0);
    menus.loudest(0.6);
    menus.sound.play(UiCue::Start, {});
    CHECK(menus.loudest(0.5) < 1e-4f);
}

TEST_CASE("one cue for one gesture") {
    using C = UiCueGatherer::Candidate;
    UiCueGatherer g;
    CHECK(heard(g, {}, 0) == std::nullopt);
    // The strongest of what a press brings about; of equals the first
    CHECK(heard(g, {C{UiCue::Move}, C{UiCue::Confirm}, C{UiCue::Tick}}, 1000) == UiCue::Confirm);
    CHECK(heard(g, {C{UiCue::Tab}, C{UiCue::Move}}, 2000) == UiCue::Tab);
    CHECK(heard(g, {C{UiCue::Refuse}, C{UiCue::Open}, C{UiCue::Back}}, 3000) == UiCue::Refuse);
    CHECK(heard(g, {C{UiCue::Start}, C{UiCue::Refuse}, C{UiCue::Close}}, 4000) == UiCue::Start);

    CHECK(heard(g, {C{UiCue::ToggleOff}, C{UiCue::ToggleOn}}, 4500) == UiCue::ToggleOff);
    CHECK(heard(g, {C{UiCue::ToggleOn}}, 4550) == std::nullopt);

    // Within 80 ms of another: a weaker one gives way, a stronger takes its place
    CHECK(heard(g, {C{UiCue::Confirm}}, 5000) == UiCue::Confirm);
    CHECK(heard(g, {C{UiCue::Move}}, 5079) == std::nullopt);
    CHECK(heard(g, {C{UiCue::Move}}, 5080) == UiCue::Move);
    g.add(C{UiCue::Confirm});
    g.take(6000);
    g.add(C{UiCue::Open});
    const auto taken = g.take(6050);
    CHECK(taken.played.has_value());
    REQUIRE(taken.steals.size() == 2);
    CHECK(taken.steals[0].cue == UiCue::Confirm);
    CHECK(taken.steals[0].within == 0.08);
    CHECK(taken.steals[1].cue == UiCue::Move);
    CHECK(taken.steals[1].within == 0.04);
    // The same again isn't another
    CHECK(heard(g, {C{UiCue::Tick}}, 7000) == UiCue::Tick);
    CHECK(heard(g, {C{UiCue::Tick}}, 7010) == UiCue::Tick);

    // The mouse: quieter; a value goes along; a message after the press that brought it
    g.add(C{.cue = UiCue::Move, .hover = true});
    const auto hover = g.take(8000);
    CHECK(hover.how.db == -6.0);
    CHECK(hover.how.gapMs == 100.0);
    CHECK(hover.steals.empty());
    g.add(C{.cue = UiCue::Tick, .value = 0.25});
    CHECK(g.take(9000).how.value == 0.25);
    g.add(C{UiCue::Notify});
    const auto alone = g.take(10'000);
    CHECK_FALSE(alone.played);
    REQUIRE(alone.notify);
    CHECK(alone.notify->delay == 0.0);
    g.add(C{UiCue::Notify});
    g.add(C{UiCue::Confirm});
    const auto both = g.take(11'000);
    CHECK(both.played == 1);
    REQUIRE(both.notify);
    CHECK(both.notify->delay == 0.09);
}

TEST_CASE("a queue between two threads") {
    lcd::Queue<int, 8> queue;
    CHECK(queue.empty());
    CHECK_FALSE(queue.pop());
    for (int i = 0; i < 8; i++)
        CHECK(queue.push(i));
    CHECK_FALSE(queue.push(8));
    for (int i = 0; i < 8; i++)
        CHECK(queue.pop() == i);
    CHECK(queue.empty());

    constexpr int kCount = 100'000;
    std::thread writer([&] {
        for (int i = 0; i < kCount;)
            if (queue.push(i))
                i++;
            else
                std::this_thread::yield();
    });
    int wrong = 0;
    for (int i = 0; i < kCount;)
        if (const auto got = queue.pop()) {
            wrong += *got == i ? 0 : 1;
            i++;
        } else {
            std::this_thread::yield();
        }
    writer.join();
    CHECK(wrong == 0);
}
