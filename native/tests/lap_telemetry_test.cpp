// Two laps compared, and what the telemetry page shows of them, against the web version's
// (tests/lap_telemetry_reference.inc, from tools/lap-telemetry-reference.ts)
#include "core/js_text.hpp"
#include "fingerprint.hpp"
#include "hud/lap_telemetry.hpp"
#include "sim/lap_analysis.hpp"
#include "sim/track_data.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

using namespace lcd;
using namespace lcd::hud;

namespace {

#include "lap_telemetry_reference.inc"

using Splits = std::optional<std::array<double, 2>>;

/// As the reference tool makes them, number for number
class Made {
public:
    bool chance(double share) { return within(0.0, 1.0) < share; }
    int pick(double n) { return static_cast<int>(within(0.0, n)); }
    double within(double low, double high) { return in_.within(low, high); }

    LapRecording lap(double length) {
        const int n = chance(0.05) ? pick(3.0) : 40 + pick(400.0);
        LapRecording out;
        out.trackId = "made_up";
        out.vehicle = "lc26";
        out.time = within(20000.0, 90000.0);
        double speed = within(60.0, 250.0);
        double brake = 0.0;
        for (int k = 0; k < n; k++) {
            const double share = n > 1 ? static_cast<double>(k) / static_cast<double>(n - 1) : 0.0;
            double s = share * length + within(-3.0, 3.0);
            if (s < 0.0)
                s += length;
            if (s >= length)
                s -= length;
            speed = std::max(30.0, std::min(320.0, speed + within(-14.0, 14.0)));
            if (chance(0.15))
                brake = chance(0.5) ? 0.0 : within(0.0, 1.0);
            const double x = within(-400.0, 400.0);
            const double z = within(-900.0, 900.0);
            const double throttle = within(0.0, 1.0);
            const double steer = within(-1.0, 1.0);
            const double gear = pick(9.0);
            out.data.insert(out.data.end(), {share * out.time / 1000.0, s, x, 0.0, z, 0.0, 0.0, 0.0, 1.0,
                                             speed, throttle, brake, steer, gear});
        }
        out.sectors[0] = chance(0.1) ? 0.0 : out.time * 0.3;
        out.sectors[1] = out.time * 0.3;
        out.sectors[2] = chance(0.1) ? 0.0 : out.time * 0.4;
        out.recordedAt = 1000 + pick(3.0);
        if (chance(0.8))
            out.trackLength = chance(0.1) ? 5.0 : length;
        return out;
    }
    LapRecording nearly(const LapRecording& lap) {
        LapRecording out = lap;
        const double by = within(-9.0, 9.0);
        for (std::size_t i = 0; i < out.data.size(); i += kLapStride) {
            out.data[i + kLapTime] *= 1.0 + within(-0.0005, 0.0005);
            out.data[i + kLapSpeed] += by;
        }
        for (double& sector : out.sectors)
            if (sector > 0.0)
                sector += within(-80.0, 80.0);
        out.time += within(-200.0, 200.0);
        out.recordedAt += 10.0;
        return out;
    }
    std::vector<Turn> turns(double length) {
        std::vector<Turn> out(static_cast<std::size_t>(pick(9.0)));
        for (std::size_t n = 0; n < out.size(); n++) {
            out[n].number = static_cast<int>(n) + 1;
            out[n].name = chance(0.5) ? "La Source" : "";
            out[n].s = within(-50.0, length + 50.0);
        }
        return out;
    }
    Splits splits(double length) {
        if (!chance(0.7))
            return std::nullopt;
        const double first = within(-0.1, 0.6) * length;
        return std::array{first, within(0.3, 1.1) * length};
    }

    struct Laps {
        std::vector<SessionLap> session;
        std::optional<LapRecording> best;
        std::optional<LapRecording> latest;

        LapChoices choices() const {
            return lapChoices(session, best ? &*best : nullptr, latest ? &*latest : nullptr);
        }
    };
    Laps laps(double length) {
        Laps out;
        const int n = pick(5.0);
        for (int i = 0; i < n; i++) {
            SessionLap& one = out.session.emplace_back();
            one.lap = lap(length);
            one.valid = chance(0.6);
            if (chance(0.8))
                one.number = 1 + pick(9.0);
        }
        const auto old = [&]() -> std::optional<LapRecording> {
            if (chance(0.3))
                return std::nullopt;
            if (n > 0 && chance(0.4))
                return out.session[static_cast<std::size_t>(pick(n))].lap;
            return lap(length);
        };
        out.best = old();
        out.latest = old();
        return out;
    }

private:
    Inputs in_;
};

void addText(Fingerprint& print, const std::string& text) {
    print.add(static_cast<double>(text.size()));
    for (const char c : text)
        print.add(static_cast<unsigned char>(c));
}

std::string ink(const std::string& name) {
    return name == "brake" || name == "throttle" ? "var(--lc-sem-" + name + ")"
                                                 : "var(--color-lc-" + name + ")";
}

std::string path(const std::string& colour, const std::vector<TelemetryPoint>& points) {
    std::string out = "path " + ink(colour);
    for (std::size_t i = 0; i < points.size(); i++)
        out += (i == 0 ? " M" : " L") + js::toFixed(points[i].x, 1) + "," + js::toFixed(points[i].y, 1);
    return out;
}

std::string line(const std::string& colour, double x1, double y1, double x2, double y2) {
    return "line " + ink(colour) + " " + js::text(x1) + " " + js::text(y1) + " " + js::text(x2) + " " +
           js::text(y2);
}

/// The page's words and lines, in the order of the web's markup
std::vector<std::string> pageOf(Made& made, int i) {
    using Channel = TelemetryChannel;
    const double length = made.within(500.0, 7000.0);
    const Made::Laps laps = made.laps(length);
    const std::vector<Turn> turns = made.turns(length);
    const Splits splits = made.splits(length);
    const LapChoices choices = laps.choices();
    const LapChoice* reference = choices.find(choices.reference);
    const LapChoice* compared = choices.find(choices.compared);
    const auto n = static_cast<double>(choices.laps.size());
    if (n > 0.0 && made.chance(0.7))
        reference = &choices.laps[static_cast<std::size_t>(made.pick(n))];
    if (n > 0.0 && made.chance(0.7))
        compared = &choices.laps[static_cast<std::size_t>(made.pick(n))];
    std::optional<std::size_t> point;
    if (made.chance(0.7))
        point = static_cast<std::size_t>(made.pick(220.0));
    if (reference == nullptr || compared == nullptr)
        return {};
    const LapAnalysis analysis = compareLaps(*reference->lap, *compared->lap, turns, splits);
    if (analysis.points.empty())
        return {};
    const SpeedUnit unit = i % 3 == 0 ? SpeedUnit::Mph : SpeedUnit::Kmh;
    const TelemetryPage page = telemetryPage(analysis, unit);
    std::optional<TelemetryCursor> cursor;
    if (point)
        cursor = telemetryCursor(analysis, *point, unit);

    std::vector<std::string> out;
    if (n > 1.0) {
        out.push_back(lapChoiceName(*reference) + " · " + page.times[0]);
        out.push_back(lapChoiceName(*compared) + " · " + page.times[1]);
    } else {
        out.push_back(lapChoiceName(*reference) + ": " + page.times[0]);
    }
    out.push_back(page.delta);
    out.push_back("Reference: " + page.times[0]);
    out.push_back("Compared: " + page.times[1]);
    if (cursor)
        out.push_back(cursor->place + " · " + cursor->delta);
    for (std::size_t k = 0; k < page.channels.size(); k++) {
        const Channel& channel = page.channels[k];
        out.push_back(channel.title);
        out.push_back("[" + channel.unit + "]");
        if (cursor) {
            out.push_back("Reference: " + cursor->values[k][0]);
            out.push_back("Compared: " + cursor->values[k][1]);
        }
        for (const Channel::Tick& tick : channel.ticks) {
            out.push_back(line("line", Channel::kLeft, tick.y, Channel::kRight, tick.y));
            out.push_back(tick.label);
        }
        for (const double x : page.splits)
            out.push_back(line("slate", x, Channel::kTop, x, Channel::kBottom));
        if (channel.zero)
            out.push_back(line("slate", Channel::kLeft, *channel.zero, Channel::kRight, *channel.zero));
        for (std::size_t lap = 0; lap < 2; lap++)
            out.push_back(path(channel.inks[lap], channel.lines[lap]));
        if (cursor)
            out.push_back(line("chalk", cursor->x, Channel::kTop, cursor->x, Channel::kBottom));
    }
    out.insert(out.end(), page.foot.begin(), page.foot.end());
    out.insert(out.end(), {"Driving line", "S/F", path("slate", page.map.lines[0])});
    const std::vector<TelemetryPoint>& driven = page.map.lines[1];
    for (std::size_t k = 1; k < driven.size(); k++)
        out.push_back(line(page.map.inks[k - 1], driven[k - 1].x, driven[k - 1].y, driven[k].x, driven[k].y));
    out.push_back("rect " + js::text(driven[0].x - 3.0) + " " + js::text(driven[0].y - 3.0));
    if (point)
        out.push_back("circle " + js::text(driven[*point].x) + " " + js::text(driven[*point].y));
    out.insert(out.end(), {"Fastest", "Faster", "Same", "Slower", "Sectors"});
    for (const TelemetryPage::Sector& sector : page.sectors)
        out.insert(out.end(), {sector.name, sector.time, sector.delta});
    out.push_back("Key observations");
    if (page.remarks.empty())
        out.push_back("Laps are closely matched, with no major differences.");
    for (const TelemetryPage::Remark& remark : page.remarks)
        out.insert(out.end(), {remark.title + ":", remark.detail});
    return out;
}

} // namespace

TEST_CASE("lap telemetry: two laps compared") {
    Made made;
    Fingerprint print;
    std::array<int, 3> remarks{};
    for (int i = 0; i < kReferenceCount; i++) {
        const double length = made.within(500.0, 7000.0);
        const LapRecording reference = made.lap(length);
        const LapRecording compared = made.chance(0.5) ? made.nearly(reference) : made.lap(length);
        const std::vector<Turn> turns = made.turns(length);
        const LapAnalysis r = compareLaps(reference, compared, turns, made.splits(length));
        for (const double v : {r.time[0], r.time[1], r.delta, r.length, r.splits[0], r.splits[1], r.shares[0],
                               r.shares[1], static_cast<double>(r.points.size())})
            print.add(v);
        for (const LapAnalysis::Point& p : r.points) {
            for (const double v : {p.s, p.progress, p.delta})
                print.add(v);
            for (const auto* both : {&p.time, &p.speed, &p.throttle, &p.brake, &p.steer, &p.gear, &p.pull})
                for (const double v : *both)
                    print.add(v);
            for (std::size_t lap = 0; lap < 2; lap++)
                for (const double v : {p.x[lap], p.z[lap]})
                    print.add(v);
        }
        for (std::size_t k = 0; k < 3; k++)
            for (const double v : {static_cast<double>(k) + 1.0, r.sectors[k].time[0], r.sectors[k].time[1],
                                   r.sectors[k].delta})
                print.add(v);
        print.add(static_cast<double>(r.remarks.size()));
        for (const LapAnalysis::Remark& remark : r.remarks) {
            const auto kind = static_cast<std::size_t>(remark.kind);
            remarks[kind]++;
            addText(print, std::array{"sector", "apex", "brake"}[kind]);
            print.add(static_cast<double>(remark.tone));
            print.add(remark.number);
            if (remark.kind == LapAnalysis::Remark::Kind::Sector) {
                print.add(remark.by);
                continue;
            }
            addText(print, remark.turn);
            print.add(remark.by);
            print.add(remark.s);
        }
    }
    CHECK(print.matches(kReferences[0]));
    for (const int n : remarks)
        CHECK(n > 50);
}

TEST_CASE("lap telemetry: where the sectors end") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double length = made.within(500.0, 7000.0);
        const int n = made.pick(60.0);
        const double first = made.within(0.0, 0.6);
        const double second = made.within(0.3, 1.1);
        std::vector<double> places;
        std::vector<int> sectors;
        for (int k = 0; k < n; k++) {
            const double s = static_cast<double>(k) / std::max(1.0, static_cast<double>(n - 1)) * length;
            places.push_back(s);
            sectors.push_back(s > second * length ? 3 : s > first * length ? 2 : 1);
        }
        const Splits found =
            sectorSplits(places, sectors, made.chance(0.8) ? length : made.within(-10.0, length));
        if (found) {
            print.add((*found)[0]);
            print.add((*found)[1]);
        } else {
            print.add(-1.0);
        }
        // The web's `resolveSectorSplits` for a circuit of that length, here part of the comparison, which
        // knows no lap under a kilometre
        const double lap = made.chance(0.05) ? 1.0 : length;
        const bool good = found && (*found)[1] < lap;
        const std::array<double, 2> at = good ? *found : std::array{lap / 3.0, lap * 2.0 / 3.0};
        for (const double v : at)
            print.add(v);
        print.add(good ? at[0] / lap : 1.0 / 3.0);
        print.add(good ? at[1] / lap : 2.0 / 3.0);
    }
    CHECK(print.matches(kReferences[1]));
}

TEST_CASE("lap telemetry: the laps to choose from") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const Made::Laps laps = made.laps(1000.0);
        const LapChoices choices = laps.choices();
        print.add(static_cast<double>(choices.laps.size()));
        addText(print, choices.reference);
        addText(print, choices.compared);
        for (const LapChoice& one : choices.laps) {
            addText(print, one.id);
            addText(print, std::array{"best", "latest", "session"}[static_cast<std::size_t>(one.kind)]);
            print.add(one.lap->time);
            print.add(one.valid ? 1.0 : 0.0);
            print.add(one.number.value_or(-1));
        }
    }
    CHECK(print.matches(kReferences[2]));
}

TEST_CASE("lap telemetry: the page's words and lines") {
    Made made;
    Fingerprint print;
    int shown = 0;
    // To find what differs: LCD_SHOW=6 here, SHOW=6 for the reference tool
    const char* show = std::getenv("LCD_SHOW");
    for (int i = 0; i < kReferenceCount; i++) {
        const std::vector<std::string> page = pageOf(made, i);
        shown += page.empty() ? 0 : 1;
        for (const std::string& word : page) {
            addText(print, word);
            if (show != nullptr && i < std::atoi(show))
                std::cout << word << '\n';
        }
    }
    CHECK(shown > 300);
    CHECK(print.matches(kReferences[3]));
}

TEST_CASE("lap telemetry: what the made-up laps don't settle") {
    // Straight on or in a square, at an even pace; the brake from one place on
    struct Driven {
        double time = 60000.0;
        double brakesFrom = 1e9;
        bool square = false;
    };
    const auto lapOf = [](double length, const Driven& driven) {
        LapRecording lap;
        lap.time = driven.time;
        lap.trackLength = length;
        lap.sectors = {driven.time * 0.3, driven.time * 0.3, driven.time * 0.4};
        constexpr int kSamples = 2000;
        for (int i = 0; i < kSamples; i++) {
            const double share = i / (kSamples - 1.0);
            const double s = share * length;
            lap.data.insert(lap.data.end(),
                            {share * driven.time / 1000.0, s, s, 0.0, driven.square ? s : 0.0, 0.0, 0.0, 0.0,
                             1.0, 100.0, 1.0, s >= driven.brakesFrom ? 1.0 : 0.0, 0.0, 3.0});
        }
        return lap;
    };
    const auto pageOf = [&](const Driven& reference, const Driven& compared) {
        return telemetryPage(compareLaps(lapOf(2000.0, reference), lapOf(2000.0, compared), {}, std::nullopt),
                             SpeedUnit::Kmh);
    };
    const TelemetryPage even = pageOf({}, {});
    CHECK(even.good);
    CHECK(even.map.height == 100.0);
    CHECK(even.map.inks.front() == "slate");
    CHECK(even.sectors[0].ink == "gain");
    CHECK(pageOf({.square = true}, {.square = true}).map.height == 200.0);
    const TelemetryPage slower = pageOf({}, {.time = 61000.0});
    CHECK_FALSE(slower.good);
    CHECK(slower.sectors[0].ink == "caution");
    CHECK(slower.map.inks.front() == "loss");
    // 219 pieces: 7.8 ms won in each isn't enough for the best, 8.3 is
    CHECK(pageOf({}, {.time = 60000.0 - 219.0 * 7.8}).map.inks.front() == "gain");
    CHECK(pageOf({}, {.time = 60000.0 - 219.0 * 8.3}).map.inks.front() == "best");

    // A braking point is told of from 6 m on: a place later on laps whose places are 6.3 or 5.7 m apart
    Turn turn;
    turn.number = 1;
    turn.s = 700.0;
    const auto told = [&](double apart) {
        const double length = 219.0 * apart;
        const double from = 100.0 * apart;
        const std::vector<Turn> turns{turn};
        const LapAnalysis laps =
            compareLaps(lapOf(length, {.brakesFrom = from - 0.4 * apart}),
                        lapOf(length, {.brakesFrom = from + 0.6 * apart}), turns, std::nullopt);
        return laps.remarks.size();
    };
    CHECK(told(6.3) == 1);
    CHECK(told(5.7) == 0);
}
