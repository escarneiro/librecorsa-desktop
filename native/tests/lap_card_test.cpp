// What the HUD tells of a lap, of the car's suspension and of its tyres against what the web version makes of
// the same made-up drives (tests/lap_card_reference.inc, from tools/lap-card-reference.ts)
#include "core/js_text.hpp"
#include "fingerprint.hpp"
#include "hud/lap_card.hpp"
#include "hud/suspension_card.hpp"
#include "hud/tyre_advice.hpp"
#include "sim/lap_recorder.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace lcd;
using namespace lcd::hud;

namespace {

#include "lap_card_reference.inc"

class Made {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    int pick(double n) { return static_cast<int>(in.within(0.0, n)); }
    Inputs in;
};

void addText(Fingerprint& print, const std::vector<std::string>& words) {
    std::string text;
    for (const std::string& word : words)
        text += (text.empty() ? "" : "|") + word;
    print.add(static_cast<double>(text.size()));
    for (const char c : text)
        print.add(static_cast<unsigned char>(c));
}

/// The web's name of a colour
std::string colour(Tone tone, const std::string& plain) {
    switch (tone) {
    case Tone::Gain:
        return "gain";
    case Tone::Loss:
        return "loss";
    case Tone::Best:
        return "best";
    case Tone::Caution:
        return "caution";
    default:
        return plain;
    }
}

void addNumbers(Fingerprint& print, const LapSummary& lap) {
    print.add(lap.lap);
    print.add(lap.time);
    print.add(lap.toBest.value_or(-1e9));
    for (const double sector : lap.sectors)
        print.add(sector);
    for (const std::optional<double>& sector : lap.bestSectors)
        print.add(sector.value_or(-1.0));
    for (const double v : {lap.theoretical.value_or(-1.0), lap.topSpeed, lap.meanSpeed, lap.fullThrottle,
                           lap.braking, static_cast<double>(lap.corners.size())})
        print.add(v);
    for (const LapSummary::Corner& corner : lap.corners)
        for (const double v : {static_cast<double>(corner.number), corner.speed, corner.best.value_or(-1.0)})
            print.add(v);
}

std::string badge(const LapCard::Status& status) {
    return status.words.empty() ? "none" : colour(status.tone, "slate");
}

void addCard(Fingerprint& print, const LapCard& card) {
    std::vector<std::string> line{badge(card.line), card.title, card.time};
    if (!card.line.words.empty())
        line.push_back(card.line.words);
    for (const LapCard::Sector& sector : card.sectors) {
        const std::string is = colour(sector.tone, "slate");
        line.push_back(sector.tone == Tone::Caution ? "box-shadow:inset 0 0 0 1.5px " + is
                                                    : "background-color:" + is);
    }
    addText(print, line);

    std::vector<std::string> words{badge(card.card), card.title};
    if (!card.card.words.empty())
        words.push_back(card.card.words);
    words.push_back(card.time);
    std::vector<std::string> looks;
    for (const LapCard::Sector& sector : card.sectors) {
        words.push_back(sector.time);
        words.push_back(sector.words);
        looks.push_back("color:" + colour(sector.tone, "slate"));
    }
    for (const LapCard::Figure& figure : card.figures) {
        words.push_back(figure.value);
        words.push_back(figure.words);
    }
    for (const char* word : {"Theoretical best", card.theoretical.c_str(), "Minimum speed per corner"})
        words.emplace_back(word);
    if (card.corners.empty()) {
        words.emplace_back("No corner data for this lap.");
    } else {
        const LapCard::Corner& picked = card.corners[card.picked];
        for (const std::string& word :
             {"T" + std::to_string(picked.number), picked.name, picked.speed, picked.change})
            words.push_back(word);
        looks.push_back("color:" + colour(picked.tone, "slate"));
        for (const LapCard::Corner& corner : card.corners) {
            words.push_back(std::to_string(corner.number));
            looks.push_back("height:" + js::text(corner.height) +
                            "%;background:" + colour(corner.tone, "keyline"));
        }
        for (const char* word : {"Faster", "Slower", "Same"})
            words.emplace_back(word);
        for (const char* look : {"background:gain", "background:caution", "background:keyline"})
            looks.emplace_back(look);
    }
    words.emplace_back("Close");
    words.insert(words.end(), looks.begin(), looks.end());
    addText(print, words);
}

} // namespace

TEST_CASE("a lap is summed up as the web version does it") {
    Made made;
    Fingerprint print;
    std::optional<LapRecorder> recorder;
    LapRecorder::Frame frame;
    LapTimes& times = frame.times;
    double length = 0.0;
    int told = 0;
    int walls = 0;
    int corners = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 25 == 0) {
            length = made.in.within(1500.0, 7000.0);
            std::vector<Turn> turns(static_cast<std::size_t>(made.pick(9.0)));
            for (std::size_t n = 0; n < turns.size(); n++) {
                const int kind = made.pick(3.0);
                const std::string turn = "Turn " + std::to_string(n + 1);
                turns[n].number = static_cast<int>(n) + 1;
                turns[n].name = kind == 0   ? turn + " - La Source"
                                : kind == 1 ? turn + " \u2014 Les Combes"
                                            : "Pouhon";
                turns[n].s = made.in.within(0.0, length);
            }
            recorder.emplace(length, turns);
            times.lap = 1 + made.pick(3.0);
            times.now = made.chance(0.5) ? 0.0 : made.in.within(0.0, 500.0);
            times.last.reset();
        }
        const double time =
            made.chance(0.05) ? made.in.within(5000.0, 25000.0) : made.in.within(24000.0, 60000.0);
        const bool same = times.last && made.chance(0.03);
        const double lapTime = same ? *times.last : made.chance(0.2) ? std::floor(time) : time;
        const double pace = made.in.within(80.0, 300.0);
        frame.autopilot = made.chance(0.08);
        const bool cut = made.chance(0.12);
        const auto step = [&] {
            frame.s = (times.now / lapTime) * length;
            frame.speed = pace * made.in.within(0.3, 1.0);
            frame.throttle = made.chance(0.4) ? 1.0 : made.in.within(0.0, 1.0);
            frame.brake = made.chance(0.7) ? 0.0 : made.in.within(0.0, 1.0);
        };
        const auto look = [&] {
            const std::optional<LapRecorder::Lap> done = recorder->update(frame);
            if (!done)
                return;
            const LapSummary* lap = &done->summary;
            told++;
            walls += lap->touchedWall ? 1 : 0;
            corners += static_cast<int>(lap->corners.size());
            addNumbers(print, *lap);
            addCard(print,
                    lapCard(*lap, lap->lap, lap->lap % 3 == 0 ? SpeedUnit::Mph : SpeedUnit::Kmh, false));
        };
        if (cut && made.chance(0.5))
            recorder->touchedWall(times.lap);
        times.lastCounts = true;
        times.sectors = {};
        while (times.now < lapTime) {
            times.counts = !(cut && times.now > lapTime / 2.0);
            step();
            look();
            times.now += made.in.within(20.0, 600.0);
        }
        times.counts = true;
        const int odd = made.chance(0.12) ? 1 + made.pick(5.0) : 0;
        const double first = made.in.within(0.2, 0.4);
        const double second = made.in.within(0.2, 0.4);
        times.sectors = {lapTime * first, lapTime * second, lapTime * (1.0 - first - second)};
        if (odd == 5)
            times.sectors[static_cast<std::size_t>(made.pick(3.0))] = 0.0;
        times.now = odd == 1 ? made.in.within(0.0, 400.0) : times.now - lapTime;
        if (odd == 2)
            frame.runId++;
        if (odd != 1)
            times.lap += odd == 3 ? 2 : 1;
        if (odd != 4)
            times.last = lapTime;
        times.lastCounts = !made.chance(0.05);
        step();
        look();
        times.now += made.in.within(20.0, 80.0);
    }
    CHECK(print.matches(kReferences[0]));
    CHECK(told > 4000);
    CHECK(walls > 100);
    CHECK(corners > 10000);
}

TEST_CASE("the suspension's card reads as the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 4 != 0)
            continue;
        DriveState car;
        for (WheelSlip& slip : car.slips)
            slip.ratio = made.in.within(-0.3, 0.3);
        for (double& gap : car.chassis.stopGaps)
            gap = made.in.within(-0.004, 0.02);
        for (double& used : car.chassis.gripUsed)
            used = made.in.within(0.0, 1.2);
        if (made.chance(0.1)) {
            const auto which = static_cast<std::size_t>(made.pick(4.0));
            car.chassis.gripUsed[which] = made.in.within(1.4, 1.7);
        }
        car.chassis.height = made.in.within(0.01, 0.2);
        car.chassis.balance = made.in.within(0.0, 100.0);
        car.chassis.locking = made.in.within(0.0, 900.0);
        car.chassis.wall = made.chance(0.3);
        car.traction = made.chance(0.5) ? 0.5 : 1.0;
        car.brakes = made.chance(0.5) ? 0.5 : 1.0;

        const SuspensionCard card = suspensionCard(car);
        std::vector<std::string> words{"Suspension &amp; aero", "GT", "RAC", "Suspension &amp; grip",
                                       "Slip · Bumpstop"};
        std::vector<std::string> looks;
        constexpr std::array kNames{"LF", "RF", "LR", "RR"};
        for (std::size_t w = 0; w < kWheels; w++) {
            const SuspensionCard::Wheel& wheel = card.wheels[w];
            for (const std::string& word : {std::string(kNames[w]), wheel.slip, std::string("%SR"), wheel.gap,
                                            std::string("mm"), std::string("Grip"), wheel.grip})
                words.push_back(word);
            const std::string grip = colour(wheel.gripTone, "fog");
            looks.push_back("color:" + colour(wheel.gapTone, "slate"));
            looks.push_back("transform:translateX(" + js::text((wheel.fill - 1.0) * 100.0) +
                            "%);background-color:" + grip);
            looks.push_back("color:" + grip);
        }
        for (const std::string& word :
             {std::string("Aero &amp; differential"), std::string("Ride height"), card.height,
              std::string("Aero balance"), card.balance, std::string("Diff lock"), card.locking,
              std::string("Driver aids"), std::string("TC"), std::string("ABS")})
            words.push_back(word);
        if (card.wall)
            words.emplace_back("Wall");
        words.insert(words.end(), looks.begin(), looks.end());
        words.emplace_back(card.traction ? "TC intervening" : "TC");
        words.emplace_back(card.abs ? "ABS intervening" : "ABS");
        addText(print, words);
    }
    CHECK(print.matches(kReferences[1]));
}

TEST_CASE("other tyres are called for when the web version calls for them") {
    Made made;
    Fingerprint print;
    std::optional<TyreAdvice> advice;
    double water = 0.0;
    double now = 0.0;
    CompoundSlot on = CompoundSlot::Soft;
    int called = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 500 == 0)
            advice.emplace();
        if (made.chance(0.02))
            water = made.chance(0.1) ? 0.2 : made.chance(0.1) ? 1.15 : made.in.within(0.0, 1.6);
        if (made.chance(0.01))
            on = std::array{CompoundSlot::Soft, CompoundSlot::Hard, CompoundSlot::Intermediate,
                            CompoundSlot::Wet}[static_cast<std::size_t>(made.pick(4.0))];
        now += made.in.within(0.0, 400.0);
        const std::optional<TyreKind> call = advice->update(water, on, now);
        called += call ? 1 : 0;
        print.add(call ? static_cast<double>(*call) : -1.0);
    }
    CHECK(print.matches(kReferences[2]));
    CHECK(called > 500);
}

TEST_CASE("a hill climb's laps are runs, and a gap's arrow goes its way") {
    LapSummary lap;
    lap.time = 61234.0;
    lap.toBest = 250.0;
    LapCard card = lapCard(lap, 2, SpeedUnit::Kmh, true);
    CHECK(card.title == "Run 2");
    CHECK(card.line.words == "+0.250");
    CHECK(card.line.trend == -1);
    CHECK(card.card == card.line);
    lap.toBest = -250.0;
    CHECK(lapCard(lap, 2, SpeedUnit::Kmh, false).line.trend == 1);
    lap.toBest = 0.0;
    card = lapCard(lap, 2, SpeedUnit::Kmh, false);
    CHECK(card.line.trend == 0);
    CHECK(card.line.tone == Tone::Chalk);
    CHECK(card.line.words == "±0.000");
}

TEST_CASE("a lap deleted for touching a barrier says so") {
    LapSummary lap;
    lap.valid = false;
    CHECK(lapCard(lap, 1, SpeedUnit::Kmh, false).card.words == "Invalid: track limits");
    lap.touchedWall = true;
    CHECK(lapCard(lap, 1, SpeedUnit::Kmh, false).card.words == "Invalid: touched a barrier");
}
