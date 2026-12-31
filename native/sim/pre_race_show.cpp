#include "sim/pre_race_show.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

constexpr double kFieldOfView = 40.0;
constexpr double kInWheel = 18.0;
constexpr Vector3 kUp{0.0, 1.0, 0.0};

/// How long the show waits for its music before it begins without (s)
constexpr double kMusicWait = 2.0;
/// How fast it catches up with it (1/s)
constexpr double kMusicFollow = 2.0;
/// A test day's car that moves for so long is under way (s)
constexpr double kUnderWay = 0.5;
/// The start's card comes no nearer after this (s)
constexpr double kNears = 8.0;

double smooth(double x) {
    const double t = js::min(1.0, js::max(0.0, x));
    return t * t * (3.0 - 2.0 * t);
}

Vector3 mixed(const Vector3& a, const Vector3& b, double share) {
    return a + (b - a) * share;
}

/// Level, along the car and to its left
struct Axes {
    Vector3 forward;
    Vector3 left;

    static Axes along(const Vector3& direction) {
        Vector3 forward{direction.x, 0.0, direction.z};
        if (lengthSquared(forward) < 1e-6)
            forward = {0.0, 0.0, 1.0};
        forward = normalized(forward);
        return {forward, {forward.z, 0.0, -forward.x}};
    }
    static Axes of(const Quaternion& turn) { return along(rotated({0.0, 0.0, 1.0}, turn)); }
};

} // namespace

void PreRaceShow::setCircuit(const Track* track) {
    track_ = track;
    tour_.reset();
    if (clock_)
        end();
}

void PreRaceShow::arm(std::optional<Round> round, std::optional<ShowMarks> marks) {
    const bool same = round && round_ && round->series == round_->series && round->round == round_->round &&
                      round->test == round_->test;
    if (!same) {
        qualifyingSeen_ = raceSeen_ = testSeen_ = false;
        moved_ = 0.0;
    }
    round_ = std::move(round);
    if (marks)
        marks_ = *marks;
    if (!round_ && clock_)
        end();
}

void PreRaceShow::update(const Frame& frame) {
    if (clock_) {
        if (!frame.allowed || frame.suppressed || !round_)
            end();
        else
            clock_->step(stepFor(frame));
        return;
    }
    if (!round_ || track_ == nullptr)
        return;
    if (round_->test) {
        updateTest(frame);
        return;
    }
    const bool qualifying = frame.qualifying && !qualifyingSeen_;
    const bool race = frame.atLights && !frame.grid.empty() && !raceSeen_;
    if (frame.suppressed) {
        qualifyingSeen_ = qualifyingSeen_ || qualifying;
        raceSeen_ = raceSeen_ || race;
    } else if (frame.allowed && qualifying) {
        begin(ShowKind::Qualifying, frame);
    } else if (frame.allowed && race) {
        begin(qualifyingSeen_ ? ShowKind::Grid : ShowKind::Race, frame);
    }
}

void PreRaceShow::updateTest(const Frame& frame) {
    if (testSeen_ || frame.practice == Frame::Practice::None)
        return;
    if (frame.suppressed) {
        testSeen_ = true;
        return;
    }
    if (!frame.allowed)
        return;
    if (frame.practice == Frame::Practice::Moving) {
        moved_ += js::max(0.0, frame.seconds);
        testSeen_ = moved_ >= kUnderWay;
        return;
    }
    begin(ShowKind::Test, frame);
}

void PreRaceShow::begin(ShowKind kind, const Frame& frame) {
    const bool gridded = kind == ShowKind::Race || kind == ShowKind::Grid;
    (kind == ShowKind::Qualifying ? qualifyingSeen_ : kind == ShowKind::Test ? testSeen_ : raceSeen_) = true;
    grid_ = gridded ? frame.grid : std::vector<GridRow>();
    clock_.emplace(showTimeline(kind,
                                gridded                  ? static_cast<int>(grid_.size())
                                : kind == ShowKind::Test ? 1
                                                         : round_->drivers,
                                marks_));
    waited_ = 0.0;
    pressed_.reset();
    jump_.reset();
    if (!tour_)
        tour_.emplace(*track_);
    tour_->restart(frame.playerS);
    ++count_;
    clock_->step(0.0);
}

void PreRaceShow::end() {
    clock_.reset();
    ended_ = true;
}

double PreRaceShow::stepFor(const Frame& frame) {
    const double seconds = frame.seconds;
    if (seconds <= 0.0)
        return 0.0;
    if (!frame.music) {
        if (frame.musicExpected && clock_->time() == 0.0 && waited_ < kMusicWait) {
            waited_ += seconds;
            return 0.0;
        }
        return seconds;
    }
    // Faster or slower until they agree, and never back
    return js::max(0.0, seconds + (*frame.music - clock_->time()) * js::min(1.0, kMusicFollow * seconds));
}

void PreRaceShow::next() {
    if (!clock_)
        return;
    if (clock_->onCard())
        end();
    else if (clock_->next(playerPair()))
        jump_ = clock_->time();
}

void PreRaceShow::skip() {
    if (!clock_)
        return;
    if (clock_->onCard())
        end();
    else if (clock_->skip())
        jump_ = clock_->time();
}

void PreRaceShow::start() {
    if (clock_)
        end();
}

void PreRaceShow::press(double now) {
    if (!clock_)
        return;
    const bool twice = pressed_ && now - *pressed_ <= kDoublePress;
    pressed_ = now;
    if (clock_->onCard()) {
        if (!twice)
            end();
    } else if (twice) {
        skip();
    } else {
        next();
    }
}

std::optional<double> PreRaceShow::takeJump() {
    return std::exchange(jump_, std::nullopt);
}

bool PreRaceShow::takeEnd() {
    return std::exchange(ended_, false);
}

std::optional<int> PreRaceShow::playerPair() const {
    const auto found = std::ranges::find_if(grid_, &GridRow::player);
    if (found == grid_.end())
        return std::nullopt;
    const auto pairs = static_cast<int>((grid_.size() + 1) / 2);
    return pairs - 1 - static_cast<int>(found - grid_.begin()) / 2;
}

std::optional<ShowView> PreRaceShow::view(double aspect, const Cars& cars) {
    if (!clock_)
        return std::nullopt;
    const ShowMoment moment = clock_->at();
    if (const std::optional<ShowView> found = sceneView(moment, aspect, cars))
        return found;
    return player(moment.local, ShowSceneId::Ready, cars);
}

std::optional<ShowView> PreRaceShow::sceneView(const ShowMoment& moment, double aspect, const Cars& cars) {
    const double length = moment.scene.end - moment.scene.start;
    const auto flight = [&](int shot, double local) {
        return tour_->view(shot * AerialTour::kShot + js::min(local, AerialTour::kShot - 0.01), aspect,
                           cars.haze);
    };
    switch (moment.scene.id) {
    case ShowSceneId::Title:
    case ShowSceneId::Circuit:
        // Unseen behind the drawing: there already for when the flight begins
        return flight(0, 0.0);
    case ShowSceneId::Aerial: {
        const AerialCut cut = aerialCut(length, moment.local);
        return flight(cut.shot, cut.local);
    }
    case ShowSceneId::Tyres:
        return wheel(moment.local, length, cars);
    case ShowSceneId::GridIntro:
        return wholeGrid(moment.progress, cars);
    case ShowSceneId::GridPair:
        return pair(moment.scene.pair.value_or(0), moment.progress, cars);
    case ShowSceneId::Field:
    case ShowSceneId::Car:
        return player(moment.local, moment.scene.id, cars);
    case ShowSceneId::Ready:
        return player(js::min(moment.local, kNears), ShowSceneId::Ready, cars);
    }
    return std::nullopt;
}

/// Round the front wheel, from ahead of it to its side, and into its hub
std::optional<ShowView> PreRaceShow::wheel(double local, double length, const Cars& cars) const {
    if (!cars.player || !cars.frontWheel)
        return std::nullopt;
    const Vector3& at = *cars.frontWheel;
    const Axes axes = Axes::of(cars.player->turn);
    const double side = dot(at - cars.player->at, axes.left) >= 0.0 ? 1.0 : -1.0;
    const double sweep = js::max(0.5, length - kDive);
    const double u = smooth(local / sweep);
    const double out = 2.9 - 0.85 * u;
    const double ahead = 1.5 - 1.9 * u;
    const double lift = 0.48 - 0.16 * u;
    const Vector3 around = at + axes.left * (side * out) + axes.forward * ahead + kUp * lift;
    const double dive = js::min(1.0, js::max(0.0, (local - sweep) / kDive));
    const double in = dive * dive * dive;
    return ShowView{mixed(around, at + axes.left * (side * 0.28), in), at,
                    kFieldOfView + (kInWheel - kFieldOfView) * in};
}

/// From high behind the last, over all of them
std::optional<ShowView> PreRaceShow::wholeGrid(double progress, const Cars& cars) const {
    const std::optional<Vector3> front = placeOf(0, cars);
    const std::optional<Vector3> back = grid_.empty() ? std::nullopt : placeOf(grid_.size() - 1, cars);
    if (!front || !back)
        return std::nullopt;
    const Vector3 apart = *front - *back;
    const Vector3 level{apart.x, 0.0, apart.z};
    const double size = length(level);
    const Vector3 along = size < 1.0 ? gridForward() : level / size;
    const double e = smooth(progress);
    return ShowView{*back + along * -(22.5 - 5.5 * e) + kUp * (11.5 - 2.8 * e),
                    mixed(*front, *back, 0.45) + kUp * -1.2, kFieldOfView};
}

/// In front of two of them, from one side to the other
std::optional<ShowView> PreRaceShow::pair(int pair, double progress, const Cars& cars) const {
    const std::vector<std::vector<std::size_t>> pairs = gridPairs(grid_.size());
    if (pair < 0 || static_cast<std::size_t>(pair) >= pairs.size())
        return std::nullopt;
    const std::vector<std::size_t>& places = pairs[static_cast<std::size_t>(pair)];
    const std::optional<Vector3> a = placeOf(places[0], cars);
    const std::optional<Vector3> b = places.size() > 1 ? placeOf(places[1], cars) : std::nullopt;
    if (!a)
        return std::nullopt;
    const Vector3 middle = b ? mixed(*a, *b, 0.5) : *a;
    const Vector3 forward = gridForward();
    const Vector3 left{forward.z, 0.0, -forward.x};
    const double across = b ? js::max(3.0, distance(*a, *b)) : 3.0;
    const double e = smooth(progress);
    return ShowView{middle + forward * (8.2 + across * 0.65 - 1.4 * e) + left * ((-0.45 + 0.9 * e) * across) +
                        kUp * (2.05 + 0.35 * e),
                    // The cars between their cards
                    middle + kUp * -0.75, kFieldOfView};
}

/// Round the player's car, nearer on a test day; for the start's card in front of it, coming nearer
std::optional<ShowView> PreRaceShow::player(double local, ShowSceneId scene, const Cars& cars) {
    if (!cars.player)
        return std::nullopt;
    const Vector3& at = cars.player->at;
    const Axes axes = Axes::of(cars.player->turn);
    const auto round = [&](double angle, double away, double height) {
        return at + axes.forward * (js::cos(angle) * away) + axes.left * (js::sin(angle) * away) +
               kUp * height;
    };
    if (scene == ShowSceneId::Car)
        return ShowView{round(local * 0.16 + 0.45, 6.4, 1.35), at + kUp * 0.4, kFieldOfView};
    if (scene == ShowSceneId::Field)
        return ShowView{round(local * 0.12 + 0.6, 9.2, 3.3), at + kUp * 0.4, kFieldOfView};
    const double e = smooth(local / kNears);
    // The circuit's name is low in the picture, so the car goes above it
    return ShowView{at + axes.forward * (7.6 - 1.4 * e) + axes.left * (3.1 - 0.7 * e) +
                        kUp * (1.45 + 0.15 * e),
                    at + kUp * -0.55, kFieldOfView};
}

/// The car in a place of the grid, or else the place itself
std::optional<Vector3> PreRaceShow::placeOf(std::size_t place, const Cars& cars) const {
    if (place < grid_.size() && cars.placeOf)
        if (const std::optional<Vector3> car = cars.placeOf(grid_[place].car))
            return car;
    const std::vector<GridSlot>& slots = track_->data().grid;
    return place < slots.size() ? std::optional(slots[place].position) : std::nullopt;
}

Vector3 PreRaceShow::gridForward() const {
    const std::vector<GridSlot>& slots = track_->data().grid;
    return Axes::along(slots.empty() ? Vector3{0.0, 0.0, 1.0} : slots.front().forward).forward;
}

} // namespace lcd
