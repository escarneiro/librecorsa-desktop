#include "sim/show_timeline.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

constexpr double kForever = std::numeric_limits<double>::infinity();

// A test day's scenes (s)
constexpr double kTestCircuit = 9.0;
constexpr double kTestAerial = 8.0;
constexpr double kCar = 8.0;
// Who takes part: so long for each row of four
constexpr double kFieldRow = 2.5;
constexpr double kShortestField = 10.0;
constexpr double kLongestField = 20.0;
constexpr double kAerialCut = 6.5;
/// No frame counts for more (s)
constexpr double kLongestStep = 0.25;

double within(double x, double low, double high) {
    return js::min(high, js::max(low, x));
}

/// A music's marks that make no sense give way to the show's own
ShowMarks checked(const ShowMarks& marks) {
    const ShowMarks own;
    ShowMarks out;
    out.tyres =
        std::isfinite(marks.tyres) && marks.tyres > ShowTimeline::kTitle + 8.0 ? marks.tyres : own.tyres;
    out.grid = std::isfinite(marks.grid) && marks.grid > out.tyres + 4.0 ? marks.grid : out.tyres + 9.0;
    out.climax = std::isfinite(marks.climax) &&
                         marks.climax > out.grid + ShowTimeline::kGridIntro + ShowTimeline::kShortestPair
                     ? marks.climax
                     : out.grid + 36.0;
    return out;
}

} // namespace

ShowTimeline showTimeline(ShowKind kind, int cars, const ShowMarks& marks) {
    using enum ShowSceneId;
    const ShowMarks m = checked(marks);
    ShowTimeline out;
    out.kind = kind;
    const auto add = [&](ShowSceneId id, double start, double end, std::optional<int> pair = std::nullopt) {
        if (end > start)
            out.scenes.push_back({id, start, end, pair});
    };
    const auto card = [&](double from) {
        out.ready = from;
        out.scenes.push_back({Ready, from, kForever});
    };
    constexpr double kTitle = ShowTimeline::kTitle;
    if (kind == ShowKind::Test) {
        const double circuit = kTitle + kTestCircuit;
        const double tyres = circuit + kTestAerial;
        const double car = tyres + (m.grid - m.tyres);
        add(Title, 0.0, kTitle);
        add(Circuit, kTitle, circuit);
        add(Aerial, circuit, tyres);
        add(Tyres, tyres, car);
        add(Car, car, car + kCar);
        card(car + kCar);
        // Late enough for the tyres to come on their part
        out.musicFrom = js::max(0.0, m.tyres - tyres);
        return out;
    }

    const int entered = std::max(0, cars);
    const int pairs = (entered + 1) / 2;
    double t = 0.0;
    if (kind != ShowKind::Grid) {
        // A short piece's opening keeps half of it for the flight
        const double circuit = kTitle + js::min(ShowTimeline::kCircuit, (m.tyres - kTitle) * 0.5);
        add(Title, 0.0, kTitle);
        add(Circuit, kTitle, circuit);
        add(Aerial, circuit, m.tyres);
        add(Tyres, m.tyres, m.grid);
        t = m.grid;
    } else {
        out.musicFrom = m.grid;
    }
    if (kind == ShowKind::Qualifying) {
        const double field = within(std::ceil(entered / 4.0) * kFieldRow, kShortestField, kLongestField);
        add(Field, t, t + field);
        t += field;
    } else if (pairs > 0) {
        add(GridIntro, t, t + ShowTimeline::kGridIntro);
        t += ShowTimeline::kGridIntro;
        const double room = m.climax - m.grid - ShowTimeline::kGridIntro;
        const double length = within(room / pairs, ShowTimeline::kShortestPair, ShowTimeline::kLongestPair);
        for (int i = 0; i < pairs; ++i)
            add(GridPair, t + i * length, t + (i + 1) * length, i);
        t += pairs * length;
        out.pairLength = length;
        // Pole at the peak, however many there are
        if (kind == ShowKind::Grid)
            out.musicFrom = js::max(0.0, m.climax - t);
    }
    card(t);
    return out;
}

ShowMoment sceneAt(const ShowTimeline& timeline, double time) {
    const double t = js::max(0.0, time);
    const auto found =
        std::ranges::find_if(timeline.scenes, [&](const ShowScene& scene) { return t < scene.end; });
    const auto at = found != timeline.scenes.end() ? found : timeline.scenes.end() - 1;
    const double length = at->end - at->start;
    const double local = js::max(0.0, t - at->start);
    return {*at, static_cast<std::size_t>(at - timeline.scenes.begin()), local,
            std::isfinite(length) && length > 0.0 ? js::min(1.0, local / length) : 0.0};
}

std::vector<std::vector<std::size_t>> gridPairs(std::size_t cars) {
    std::vector<std::vector<std::size_t>> out;
    for (std::size_t i = 0; i < cars; i += 2)
        out.push_back(i + 1 < cars ? std::vector{i, i + 1} : std::vector{i});
    std::ranges::reverse(out);
    return out;
}

AerialCut aerialCut(double scene, double local) {
    const double shots = js::max(1.0, js::round(scene / kAerialCut));
    const double length = scene / shots;
    const double shot = js::min(shots - 1.0, js::max(0.0, std::floor(local / length)));
    return {static_cast<int>(shot), local - shot * length, length};
}

double nextStop(const ShowTimeline& timeline, double time, std::optional<int> playerPair) {
    const auto pole =
        static_cast<int>(std::ranges::count(timeline.scenes, ShowSceneId::GridPair, &ShowScene::id) - 1);
    for (const ShowScene& scene : timeline.scenes) {
        if (scene.start <= time + 1e-6)
            continue;
        if (scene.id == ShowSceneId::GridPair && scene.pair != pole && scene.pair != playerPair)
            continue;
        return js::min(scene.start, timeline.ready);
    }
    return timeline.ready;
}

bool ShowClock::step(double seconds) {
    if (seconds > 0.0 && std::isfinite(seconds))
        time_ += js::min(seconds, kLongestStep);
    return settle();
}

bool ShowClock::next(std::optional<int> playerPair) {
    if (onCard())
        return false;
    time_ = nextStop(timeline_, time_, playerPair);
    return settle();
}

bool ShowClock::skip() {
    if (onCard())
        return false;
    time_ = timeline_.ready;
    return settle();
}

bool ShowClock::settle() {
    const std::size_t index = at().index;
    if (index == scene_)
        return false;
    scene_ = index;
    return true;
}

} // namespace lcd
