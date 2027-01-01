#include "content/gt3_dash.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

constexpr ScreenColour kBlack{};
constexpr ScreenColour kWhite{0xF2, 0xF4, 0xF7};
constexpr ScreenColour kDim{0x7D, 0x87, 0x94};
constexpr ScreenColour kOutline{0xE8, 0xEC, 0xF2};
constexpr ScreenColour kGreen{0x36, 0xE0, 0x7A};
constexpr ScreenColour kRed{0xFF, 0x3B, 0x3B};
constexpr ScreenColour kAmber{0xFF, 0xB0, 0x20};
constexpr ScreenColour kOrange{0xFF, 0x8C, 0x1A};
constexpr ScreenColour kCyan{0x38, 0xD9, 0xFF};
constexpr ScreenColour kBlue{0x2F, 0x7B, 0xFF};
constexpr ScreenColour kTractionLit{0xAD, 0xD8, 0xE6};
constexpr ScreenColour kAbsLit{0xFF, 0xE6, 0x00};

/// kg a litre
constexpr double kFuel = 0.74;
// How long they are shown (ms)
constexpr double kLastLap = 5000.0;
constexpr double kTurned = 2000.0;

struct Box {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

std::string upper(std::string text) {
    for (char& c : text)
        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
    return text;
}

std::string whole(double v) {
    return js::text(js::round(v));
}

/// 1:23.456
std::string lapTime(const std::optional<double>& ms) {
    if (!ms || !(*ms > 0.0))
        return "-:--.---";
    std::string seconds = js::toFixed(std::fmod(*ms, 60000.0) / 1000.0, 3);
    seconds.insert(0, seconds.size() < 6 ? 6 - seconds.size() : 0, '0');
    return js::text(std::floor(*ms / 60000.0)) + ":" + seconds;
}

std::string gearOf(int gear) {
    return gear < 0 ? "R" : gear == 0 ? "N" : std::to_string(gear);
}

std::string level(const std::optional<int>& of) {
    return !of ? "--" : *of > 0 ? std::to_string(*of) : "OFF";
}

bool flash(double milliseconds, double each) {
    return std::fmod(std::floor(milliseconds / each), 2.0) == 0.0;
}

/// Of a boxed value
struct Look {
    ScreenColour colour = kWhite;
    /// Lit, with black letters
    std::optional<ScreenColour> fill;
    /// The label is on the box's upper edge, not inside
    bool onEdge = true;
    int label = 22;
};

class Painter {
public:
    explicit Painter(const std::array<double, 2>& revLights) : revLights_(revLights) {}

    void rect(const Box& box, const ScreenColour& colour) {
        Stroke& s = page_.emplace_back();
        s.box = {box.x, box.y, box.w, box.h};
        s.colour = colour;
    }

    /// Centred
    Stroke& text(double x, double y, std::string words, double size, const ScreenColour& colour,
                 double widest = 0.0) {
        Stroke& s = page_.emplace_back();
        // Digits would stand too high
        s.box = {x, y + size * 0.06, 0.0, 0.0};
        s.words = std::move(words);
        s.size = static_cast<int>(size);
        s.align = Stroke::Align::Centre;
        s.byMiddle = true;
        s.widest = widest;
        s.colour = colour;
        return s;
    }

    void outline(const Box& box, const ScreenColour& colour, double wide) {
        const double half = wide / 2.0;
        rect({box.x - half, box.y - half, box.w + wide, wide}, colour);
        rect({box.x - half, box.y + box.h - half, box.w + wide, wide}, colour);
        rect({box.x - half, box.y + half, wide, box.h - wide}, colour);
        rect({box.x + box.w - half, box.y + half, wide, box.h - wide}, colour);
    }

    void field(const Box& box, const char* label, std::string value, double size, const Look& look = {}) {
        if (look.fill)
            rect(box, *look.fill);
        outline(box, kOutline, 3.0);
        const double middle = box.x + box.w / 2.0;
        const ScreenColour ink = look.fill ? kBlack : look.colour;
        if (look.onEdge) {
            text(middle, box.y - look.label * 0.06, label, look.label, kWhite, box.w - 8.0).plate = 14.0;
            text(middle, box.y + box.h / 2.0 + 6.0, std::move(value), size, ink, box.w - 12.0);
            return;
        }
        text(middle, box.y + look.label * 0.75, label, look.label, look.fill ? kBlack : kWhite, box.w - 8.0);
        const double top = box.y + look.label * 1.4;
        text(middle, (top + box.y + box.h) / 2.0, std::move(value), size, ink, box.w - 12.0);
    }

    void revBar(const Box& bar, double rpm, double thousands, bool numbers, double size = 30.0) {
        rect(bar, {0x14, 0x17, 0x1C});
        const double share = std::min(1.0, std::max(0.0, rpm / (thousands * 1000.0)));
        rect({bar.x, bar.y, bar.w * share, bar.h}, rpm >= revLights_[1]   ? kRed
                                                   : rpm >= revLights_[0] ? kAmber
                                                                          : kWhite);
        for (int k = 0; k <= static_cast<int>(thousands); k++) {
            const double x = bar.x + bar.w * k / thousands;
            rect({x - 1.5, bar.y, 3.0, bar.h}, kWhite);
            if (numbers)
                text(std::min(bar.x + bar.w - 10.0, std::max(bar.x + 10.0, x)), bar.y - size * 0.72,
                     std::to_string(k), size, kWhite);
        }
    }

    /// @param wear with a bar of what is left of each
    void tyres(const Box& area, const DashReadings& now, double size, bool wear = false) {
        const auto [low, high] = now.tyreWindow.value_or(std::array{80.0, 105.0});
        constexpr double kGap = 8.0;
        const double w = (area.w - kGap) / 2.0;
        const double h = (area.h - kGap) / 2.0;
        for (std::size_t i = 0; i < 4; i++) {
            const double temp = now.tyres[i];
            const Box cell{area.x + static_cast<double>(i % 2) * (w + kGap),
                           area.y + static_cast<double>(i / 2) * (h + kGap), w, h};
            const bool known = std::isfinite(temp);
            const ScreenColour back = !known        ? ScreenColour{0x30, 0x34, 0x3B}
                                      : temp < low  ? ScreenColour{0x4A, 0x9D, 0xFF}
                                      : temp > high ? kRed
                                                    : kGreen;
            rect(cell, back);
            text(cell.x + w / 2.0, cell.y + (wear ? h * 0.38 : h / 2.0), known ? whole(temp) : "--", size,
                 kBlack, w - 8.0);
            if (!wear)
                continue;
            constexpr double kBar = 10.0;
            const double gone =
                std::isfinite(now.tyreWear[i]) ? std::clamp(now.tyreWear[i], 0.0, 100.0) : 0.0;
            const double left = js::round(100.0 - gone);
            const Box bar{cell.x + 5.0, cell.y + h - kBar - 4.0, w - 10.0, kBar};
            // Black at 45 % over the tyre's colour
            ScreenColour dark{};
            std::ranges::transform(back, dark.begin(), [](std::uint8_t c) {
                return static_cast<std::uint8_t>(js::round(c * 0.55));
            });
            rect(bar, dark);
            rect({bar.x, bar.y, bar.w * left / 100.0, bar.h}, left < 35.0   ? kRed
                                                              : left < 65.0 ? kAmber
                                                                            : ScreenColour{0x0C, 0x11, 0x18});
            text(cell.x + w / 2.0, bar.y - 10.0, js::text(left) + "%", 16.0, {0x0B, 0x0D, 0x10}, w - 8.0);
        }
    }

    void turned(const Box& box, const DashMemory::Turned& what) {
        struct Style {
            ScreenColour back;
            ScreenColour letters;
            ScreenColour edge;
            const char* label;
        };
        const Style style = [&]() -> Style {
            switch (what.dial) {
            case DashMemory::Dial::Traction:
                return {kTractionLit, kBlack, kTractionLit, "TC"};
            case DashMemory::Dial::Abs:
                return {kAbsLit, kBlack, kAbsLit, "ABS"};
            case DashMemory::Dial::Map:
                return {kBlack, kWhite, kRed, "ENGINE MAP"};
            case DashMemory::Dial::Bias:
                break;
            }
            return {kBlack, kWhite, kOutline, "BRAKE BIAS"};
        }();
        rect({box.x - 6.0, box.y - 6.0, box.w + 12.0, box.h + 12.0}, style.edge);
        rect(box, style.back);
        const double middle = box.x + box.w / 2.0;
        text(middle, box.y + 30.0, style.label, 30.0, style.letters, box.w - 16.0);
        const bool aid = what.dial == DashMemory::Dial::Traction || what.dial == DashMemory::Dial::Abs;
        text(middle, box.y + box.h / 2.0 + 18.0,
             what.dial == DashMemory::Dial::Bias ? js::toFixed(what.value, 1)
             : aid && what.value <= 0.0          ? "OFF"
                                                 : js::text(what.value),
             std::min(130.0, box.h * 0.6), style.letters, box.w - 20.0);
    }

    void banner(const Box& box, const DashReadings& now) {
        const std::optional<DashBanner> what = dashBanner(now);
        if (!what)
            return;
        const bool critical = what->tone == DashBanner::Tone::Critical;
        rect(box, critical ? kRed : what->tone == DashBanner::Tone::Warning ? kOrange : kAbsLit);
        text(box.x + box.w / 2.0, box.y + box.h / 2.0, what->text, std::min(50.0, box.h * 0.55),
             critical ? kWhite : kBlack, box.w - 24.0);
    }

    /// The last lap for a moment, or the difference to the best one
    void delta(const Box& box, const DashReadings& now, bool lastLap, double lapSize, double size,
               Look look = {}) {
        if (lastLap) {
            look.colour = now.bestMs && now.lastMs && *now.lastMs <= *now.bestMs ? kGreen : kWhite;
            field(box, "LAST LAP", lapTime(now.lastMs), lapSize, look);
        } else if (!now.deltaMs || !std::isfinite(*now.deltaMs)) {
            look.colour = kDim;
            field(box, "DELTA", "--.--", size, look);
        } else {
            const double ms = *now.deltaMs;
            look.colour = ms > 0.0 ? kRed : kGreen;
            field(box, "DELTA",
                  (ms > 0.0   ? "+"
                   : ms < 0.0 ? "-"
                              : "") +
                      js::toFixed(std::abs(ms) / 1000.0, 2),
                  size, look);
        }
    }

    Page done() { return std::move(page_); }

private:
    std::array<double, 2> revLights_;
    Page page_;
};

/// Whole thousands of revs, up to past the shift point
double thousandsOf(const std::array<double, 2>& revLights) {
    return std::max(1.0, std::ceil(revLights[1] / 1000.0));
}

Page dduPage(const DashReadings& now, const std::array<double, 2>& revLights, double ms,
             const DashMemory& memory) {
    constexpr Box kBand{8.0, 4.0, 784.0, 92.0};
    constexpr Box kTyres{16.0, 260.0, 240.0, 188.0};
    Painter p(revLights);
    p.rect({0.0, 0.0, 800.0, 600.0}, kBlack);
    if (now.car.rpm >= revLights[1] && flash(ms, 60.0))
        p.rect(kBand, kBlue);
    p.revBar({24.0, 44.0, 752.0, 40.0}, now.car.rpm, thousandsOf(revLights), true);

    p.field({16.0, 116.0, 112.0, 116.0}, "LAP", std::to_string(std::max(1, now.raceLap.value_or(now.lap))),
            64.0);
    p.field({144.0, 116.0, 112.0, 116.0}, "POS", now.position ? std::to_string(*now.position) : "--", 64.0,
            {.colour = now.position ? kWhite : kDim, .fill = {}});
    p.delta({272.0, 116.0, 256.0, 116.0}, now, memory.showsLastLap(ms), 56.0, 72.0);
    p.field({544.0, 116.0, 240.0, 116.0}, "SPEED", whole(now.car.speedKmh), 84.0);

    p.field(kTyres, "TYRES °C", "", 10.0);
    p.tyres({kTyres.x + 14.0, kTyres.y + 14.0, kTyres.w - 28.0, kTyres.h - 28.0}, now, 52.0);
    p.field({272.0, 260.0, 256.0, 188.0}, "GEAR", gearOf(now.car.gear), 180.0);

    Look abs;
    if (now.absWorks)
        abs.fill = kAbsLit;
    Look traction;
    if (now.tractionWorks)
        traction.fill = kTractionLit;
    p.field({544.0, 260.0, 72.0, 100.0}, "ABS", level(now.abs), 56.0, abs);
    p.field({628.0, 260.0, 72.0, 100.0}, "TC", level(now.tractionControl), 56.0, traction);
    p.field({712.0, 260.0, 72.0, 100.0}, "MAP", now.engineMap ? js::text(*now.engineMap) : "--", 56.0);
    p.field({544.0, 384.0, 240.0, 64.0}, "BIAS", now.brakeBias ? js::toFixed(*now.brakeBias, 1) : "--", 44.0);

    p.field({16.0, 476.0, 344.0, 108.0}, "LAP TIME", lapTime(now.lapMs), 64.0);
    const std::optional<double> use = memory.fuelPerLap();
    p.field({376.0, 476.0, 192.0, 108.0}, "FUEL/LAP", use ? js::toFixed(*use, 2) : "--", 60.0,
            {.colour = use ? kWhite : kDim, .fill = {}});
    p.field({584.0, 476.0, 200.0, 108.0}, "FUEL L", js::toFixed(now.car.fuel / kFuel, 1), 60.0);

    if (const auto turned = memory.turned(ms))
        p.turned({544.0, 248.0, 240.0, 200.0}, *turned);
    p.banner(kBand, now);
    return p.done();
}

Page bmwPage(const DashReadings& now, const std::array<double, 2>& revLights, double ms,
             const DashMemory& memory) {
    constexpr Box kScreen{60.0, 78.0, 760.0, 482.0};
    constexpr Box kLapTime{304.0, 456.0, 272.0, 92.0};
    constexpr ScreenColour kUnlit{0x1A, 0x1C, 0x20};
    constexpr int kLights = 10;
    Painter p(revLights);
    p.rect({0.0, 0.0, 880.0, 600.0}, kBlack);

    // The lights in its frame: a row over the screen, and a column on each side
    const LightRow row = lightRow(now.car.rpm, revLights, kLights, ms, 62.0);
    for (int i = 0; i < kLights; i++) {
        const double along = inRow(i, kLights);
        p.rect({222.0 + i * 48.0, 34.0, 34.0, 16.0}, std::min(i, kLights - 1 - i) >= row.lit ? kUnlit
                                                     : row.shift                             ? kBlue
                                                     : along < 0.4                           ? kGreen
                                                     : along < 0.7                           ? kAmber
                                                                                             : kRed);
    }
    for (const double x : {14.0, 846.0})
        for (int i = 0; i < 5; i++)
            p.rect({x, 140.0 + i * 40.0, 20.0, 10.0}, row.shift && row.lit > 0 ? kBlue : kUnlit);

    p.rect(kScreen, {0x05, 0x07, 0x0A});
    p.outline(kScreen, {0x3A, 0x3F, 0x47}, 4.0);
    p.revBar({72.0, 90.0, 736.0, 28.0}, now.car.rpm, thousandsOf(revLights), false);

    const Look inside{.fill = {}, .onEdge = false, .label = 20};
    Look maybe = inside;
    const std::optional<double> use = memory.fuelPerLap();
    maybe.colour = use ? kWhite : kDim;
    p.field({72.0, 132.0, 220.0, 100.0}, "LAP FUEL L", use ? js::toFixed(*use, 2) : "--", 50.0, maybe);
    p.field({72.0, 244.0, 220.0, 100.0}, "FUEL L", js::toFixed(now.car.fuel / kFuel, 1), 50.0, inside);
    p.tyres({72.0, 356.0, 220.0, 192.0}, now, 46.0);

    const double middle = kLapTime.x + kLapTime.w / 2.0;
    p.text(middle, 262.0, gearOf(now.car.gear), 230.0, kGreen);
    p.text(middle, 404.0, whole(now.car.speedKmh), 76.0, kWhite);
    p.text(middle + 98.0, 420.0, "KM/H", 18.0, kDim);
    p.field(kLapTime, "LAP TIME", lapTime(now.lapMs), 46.0, inside);

    const auto block = [&](double x, const char* label, std::string value, const ScreenColour& colour,
                           const std::optional<ScreenColour>& lit) {
        const ScreenColour ink = lit ? kBlack : kWhite;
        p.rect({x, 132.0, 68.0, 100.0}, lit.value_or(colour));
        p.text(x + 34.0, 150.0, label, 20.0, ink, 62.0);
        p.text(x + 34.0, 194.0, std::move(value), 50.0, ink, 60.0);
    };
    block(588.0, "MAP", now.engineMap ? js::text(*now.engineMap) : "--", {0xC8, 0x1A, 0x1A}, std::nullopt);
    block(664.0, "TC", level(now.tractionControl), {0x1D, 0x2C, 0x8C},
          now.tractionWorks ? std::optional(kTractionLit) : std::nullopt);
    block(740.0, "ABS", level(now.abs), {0x8C, 0x1C, 0x1C},
          now.absWorks ? std::optional(kAbsLit) : std::nullopt);

    p.delta({588.0, 244.0, 220.0, 100.0}, now, memory.showsLastLap(ms), 44.0, 56.0, inside);
    p.field({588.0, 356.0, 220.0, 88.0}, "BEST LAP", lapTime(now.bestMs), 40.0, inside);
    p.field({588.0, 456.0, 104.0, 92.0}, "LAP", std::to_string(std::max(1, now.raceLap.value_or(now.lap))),
            48.0, inside);
    maybe.colour = now.position ? kWhite : kDim;
    p.field({704.0, 456.0, 104.0, 92.0}, "POS", now.position ? std::to_string(*now.position) : "--", 48.0,
            maybe);

    if (const auto turned = memory.turned(ms))
        p.turned({588.0, 132.0, 220.0, 416.0}, *turned);
    p.banner({72.0, 84.0, 736.0, 80.0}, now);
    return p.done();
}

Page lmdhPage(const DashReadings& now, const std::array<double, 2>& revLights, double ms,
              const DashMemory& memory) {
    constexpr Box kBand{8.0, 4.0, 784.0, 72.0};
    constexpr Box kTyres{16.0, 206.0, 228.0, 188.0};
    constexpr Box kCharge{328.0, 416.0, 296.0, 90.0};
    const auto look = [](int label, const ScreenColour& colour = kWhite) {
        return Look{.colour = colour, .fill = {}, .label = label};
    };
    Painter p(revLights);
    p.rect({0.0, 0.0, 800.0, 520.0}, kBlack);
    if (now.car.rpm >= revLights[1] && flash(ms, 60.0))
        p.rect(kBand, kBlue);
    p.revBar({20.0, 38.0, 760.0, 30.0}, now.car.rpm, thousandsOf(revLights), true, 24.0);

    p.field({16.0, 94.0, 108.0, 90.0}, "LAP", std::to_string(std::max(1, now.raceLap.value_or(now.lap))),
            52.0, look(18));
    p.field({136.0, 94.0, 108.0, 90.0}, "POS", now.position ? std::to_string(*now.position) : "--", 52.0,
            look(18, now.position ? kWhite : kDim));
    p.delta({256.0, 94.0, 288.0, 90.0}, now, memory.showsLastLap(ms), 48.0, 58.0, look(18));
    p.field({556.0, 94.0, 228.0, 90.0}, "KM/H", whole(now.car.speedKmh), 66.0, look(18));

    p.field(kTyres, "TYRES °C / %", "", 10.0, look(18));
    p.tyres({kTyres.x + 12.0, kTyres.y + 14.0, kTyres.w - 24.0, kTyres.h - 24.0}, now, 38.0, true);
    p.field({256.0, 206.0, 288.0, 188.0}, "GEAR", gearOf(now.car.gear), 166.0, look(18));

    Look traction = look(17);
    if (now.tractionWorks)
        traction.fill = kTractionLit;
    Look abs = look(17);
    if (now.absWorks)
        abs.fill = kAbsLit;
    p.field({556.0, 206.0, 70.0, 88.0}, "TC", level(now.tractionControl), 44.0, traction);
    p.field({635.0, 206.0, 70.0, 88.0}, "ABS", level(now.abs), 44.0, abs);
    // This car has one mode, the race's
    p.field({714.0, 206.0, 70.0, 88.0}, "ERS", "RAC", 30.0, look(17, kGreen));
    p.field({556.0, 312.0, 112.0, 82.0}, "BB %", now.brakeBias ? js::toFixed(*now.brakeBias, 1) : "--", 36.0,
            look(17));
    const double power = std::isfinite(now.motorPower) ? js::round(now.motorPower) : 0.0;
    p.field({676.0, 312.0, 108.0, 82.0}, "MGU kW", (power > 0.0 ? "+" : "") + js::text(power), 34.0,
            look(17, power > 2.0    ? kGreen
                     : power < -2.0 ? kCyan
                                    : kDim));

    p.field({16.0, 416.0, 300.0, 90.0}, "LAP TIME", lapTime(now.lapMs), 50.0, look(18));
    const double charge = std::isfinite(now.charge) ? std::clamp(now.charge, 0.0, 100.0) : 0.0;
    const ScreenColour colour = charge < 18.0 ? kRed : charge < 40.0 ? kAmber : kGreen;
    p.field(kCharge, "ERS SOC", "", 10.0, look(18));
    const Box bar{kCharge.x + 14.0, kCharge.y + 52.0, kCharge.w - 28.0, 24.0};
    p.rect(bar, {0x16, 0x1B, 0x22});
    p.rect({bar.x, bar.y, bar.w * charge / 100.0, bar.h}, colour);
    p.text(kCharge.x + kCharge.w / 2.0, kCharge.y + 30.0, whole(charge) + "%", 32.0, colour,
           kCharge.w - 24.0);
    p.field({636.0, 416.0, 148.0, 90.0}, "FUEL L", js::toFixed(now.car.fuel / kFuel, 1), 46.0, look(18));

    if (const auto turned = memory.turned(ms))
        p.turned({556.0, 200.0, 228.0, 194.0}, *turned);
    p.banner(kBand, now);
    return p.done();
}

} // namespace

std::optional<DashBanner> dashBanner(const DashReadings& now) {
    using Tone = DashBanner::Tone;
    const std::optional<DamageReading>& damage = now.damage;
    if (damage && damage->out)
        return DashBanner{"TERMINAL DAMAGE", Tone::Critical};
    if (damage && damage->anyPunctured()) {
        // The web's wheels begin at the right
        constexpr std::array<const char*, 4> kCorners{"FL", "FR", "RL", "RR"};
        std::string where;
        for (std::size_t i = 0; i < 4; i++)
            if (damage->punctured[i])
                where = where.empty() ? std::string(" ") + kCorners[i] : " ";
        return DashBanner{"PUNCTURE" + (where == " " ? std::string() : where), Tone::Critical};
    }
    if (now.call)
        return DashBanner{upper(now.call->text),
                          now.call->kind == LimitsCall::Kind::Penalty ? Tone::Critical : Tone::Yellow};
    if (now.yellow)
        return DashBanner{"YELLOW FLAG", Tone::Yellow};
    if (!damage)
        return std::nullopt;
    const double front = std::max(damage->suspension[0], damage->suspension[1]);
    const double rear = std::max(damage->suspension[2], damage->suspension[3]);
    const double body = std::max({damage->front, damage->rear, damage->left, damage->right});
    const Tone tone = std::max({damage->overall, front, rear, body}) >= 0.55 ? Tone::Critical : Tone::Warning;
    if (front >= 0.15)
        return DashBanner{"STEERING DAMAGE", tone};
    if (rear >= 0.15)
        return DashBanner{"SUSP DAMAGE", tone};
    if (body >= 0.18)
        return DashBanner{"AERO DAMAGE", tone};
    if (damage->overall >= 0.06)
        return DashBanner{"DAMAGE", tone};
    return std::nullopt;
}

void DashMemory::look(const DashReadings& now, double milliseconds) {
    if (lap_ != now.lap) {
        if (lap_ && now.lap == *lap_ + 1) {
            if (const double used = fuelAtStart_ - now.car.fuel; used > 0.0)
                fuelPerLap_ = used / kFuel;
            if (now.lastMs && *now.lastMs != 0.0)
                lastLapUntil_ = milliseconds + kLastLap;
        } else {
            // A new run
            fuelPerLap_.reset();
            lastLapUntil_ = 0.0;
        }
        lap_ = now.lap;
        fuelAtStart_ = now.car.fuel;
    }
    if (!now.tractionControl || !now.abs || !now.engineMap || !now.brakeBias)
        return;
    const std::array<double, 4> dials{static_cast<double>(*now.tractionControl),
                                      static_cast<double>(*now.abs), *now.engineMap, *now.brakeBias};
    for (std::size_t i = 0; i < dials.size() && dials_; i++)
        if (dials[i] != (*dials_)[i]) {
            turned_ = Turned{static_cast<Dial>(i), dials[i]};
            turnedUntil_ = milliseconds + kTurned;
        }
    dials_ = dials;
}

std::optional<DashMemory::Turned> DashMemory::turned(double milliseconds) const {
    return milliseconds < turnedUntil_ ? turned_ : std::nullopt;
}

DashSheet sheetOf(DashLayout layout) {
    switch (layout) {
    case DashLayout::Ddu:
        return {{800, 600}, {640, 480}};
    case DashLayout::Bmw:
        return {{880, 600}, {704, 480}};
    case DashLayout::Lmdh:
        break;
    }
    return {{800, 520}, {640, 416}};
}

Page dashPage(DashLayout layout, const DashReadings& now, const std::array<double, 2>& revLights,
              double milliseconds, const DashMemory& memory) {
    switch (layout) {
    case DashLayout::Ddu:
        return dduPage(now, revLights, milliseconds, memory);
    case DashLayout::Bmw:
        return bmwPage(now, revLights, milliseconds, memory);
    case DashLayout::Lmdh:
        break;
    }
    return lmdhPage(now, revLights, milliseconds, memory);
}

LightRow lightRow(double rpm, const std::array<double, 2>& revLights, int lights, double milliseconds,
                  double flashes) {
    const auto [first, shift] = revLights;
    const int pairs = (lights + 1) / 2;
    if (rpm >= shift)
        return {flash(milliseconds, flashes) ? pairs : 0, true};
    if (!(rpm >= first))
        return {};
    return {std::min(pairs,
                     1 + static_cast<int>(std::floor((rpm - first) / std::max(1.0, shift - first) * pairs))),
            false};
}

double inRow(int light, int lights) {
    const int pairs = (lights + 1) / 2;
    return pairs > 1 ? static_cast<double>(std::min(light, lights - 1 - light)) / (pairs - 1) : 1.0;
}

} // namespace lcd
