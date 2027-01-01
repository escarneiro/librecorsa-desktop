#include "sim/traffic_plan.hpp"

#include "core/jsmath.hpp"
#include "sim/flying_start.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace lcd {

namespace {

constexpr double kNever = std::numeric_limits<double>::infinity();

/// The caution that the rules below were made for
constexpr double kUsualCaution = 0.3;
/// More room for the player, along the road; half of it across (m)
constexpr double kForPlayer = 0.4;

// Across the road (m), and how fast it goes there (m/s)
constexpr double kRoadEdge = 1.2;
constexpr double kPassSpacing = 2.5;
constexpr double kBesideSpacing = 2.9;
constexpr double kSideways = 2.2;
constexpr double kPullsOut = 3.2;
constexpr double kLetsThrough = 3.6;
constexpr double kEvades = 4.0;
constexpr double kPastStanding = 5.0;
/// To make room for the car beside, past what the corner lets it do at full speed
constexpr double kPastReach = 2.5;

// Bends (1/m): the road turns, a corner, a tight one
constexpr double kTurns = 0.004;
constexpr double kBend = 0.006;
constexpr double kTightBend = 0.012;

// How far it looks for other cars (m)
constexpr double kLooksAhead = 90.0;
constexpr double kLooksBack = 110.0;
constexpr double kFollows = 80.0;
constexpr double kCoversFrom = 55.0;
constexpr double kFeelsRival = 26.0;
/// Everyone leaves the start's lanes after this
constexpr double kStartLanes = 900.0;

// Off the start everybody is slow. Then a car counts as going once it is this fast (m/s), or after a while
// (s) in any case, and one that still stands is in the way sooner
constexpr double kStartSeconds = 10.0;
constexpr double kStartMetres = 150.0;
constexpr double kGoing = 12.0;
constexpr double kGoesBy = 40.0;
constexpr double kStands = 2.0;
constexpr double kStandsFrom = 8.0;
constexpr double kGreenSeconds = 8.0;
/// Turned farther from the road than this (rad)
constexpr double kAcross = 1.2;

// Held up by a car so far ahead (m, s of the own speed) and no faster than it by this (m/s)
constexpr double kQueueMetres = 12.0;
constexpr double kQueueSeconds = 1.0;
constexpr double kQueueFaster = 3.0;

/// Its own pace under a flag
double lifted(Yellow flag) {
    return flag == Yellow::Double ? 0.72 : flag == Yellow::Single ? 0.93 : 1.0;
}

// Ahead in time: between two moments (s), and how far around it matters (m)
constexpr double kMoment = 0.1;
constexpr double kSees = 1.5;
constexpr double kPathAhead = 60.0;
constexpr double kPathBehind = 30.0;
/// The hands take so long to bring a car onto its new way (s)
constexpr double kHandsLag = 0.35;

bool goes(double speed, double own) {
    return speed >= js::max(kGoing, 0.5 * own);
}

/// More room beside a car at an angle: both cars' corners swing out
double angled(const RoadCar& a, const RoadCar& b) {
    return (kRacerLength - kRacerWidth) * std::abs(js::sin(b.heading - a.heading));
}

/// Behind a car that still rolls nobody stops (m/s)
double leastBehind(const RoadCar& car) {
    return car.speed >= 1.0 ? 1.0 : 0.0;
}

/// To drop back behind a car that overlaps by so much, slower than it by this (m/s)
double dropsBack(double ahead) {
    return clamp(1.5 * js::max(0.0, kRacerLength + 0.5 - ahead), 1.5, 5.0);
}

} // namespace

/// One driver's look at the road, and what comes of it
struct TrafficPlan::Work {
    std::size_t index;
    const RoadCar& me;
    const RoadDriver& driver;
    Memory& memory;
    double length;
    TrackSample here;
    Course out{};

    /// 0 dry to 1
    double wet = 0.0;
    /// Times how fast it moves across on this road
    double nimble = 1.0;
    double braking = kGtClass.braking;
    FollowBrakes brakes{};
    double spacing = kPassSpacing;
    double beside = kBesideSpacing;
    double closes = -1.0;
    double followGap = 12.0;
    /// 0 to 1
    double covers = 0.0;
    /// No room for two here
    bool narrow = false;
    /// Under a flag: nobody passes, covers or is pressed into an error
    bool flagged = false;
    /// But its own trouble doesn't make it keep its place, behind the nearest that keeps its own
    bool stays = false;
    const RoadCar* before = nullptr;
    double beforeGap = kNever;
    /// No pass, but of a car that is slow, off the road, or owes this one its place
    bool waits = false;
    bool takesBack = false;

    const RoadCar* ahead = nullptr;
    double aheadGap = kNever;
    /// More room beside it (m)
    double aheadWider = 0.0;
    const RoadCar* attacker = nullptr;
    double attackerGap = kNever;
    double rivalGap = kNever;
    double rivalCloses = -kNever;
    bool anyAlongside = false;
    /// Its nose is before this one's
    const RoadCar* alongsideAhead = nullptr;
    const RoadCar* squeezedBy = nullptr;
    std::vector<const RoadCar*> standing{};
    double standingGap = kNever;
    const RoadCar* lapper = nullptr;
    double lapperGap = kNever;
    /// The one that room is made for, and where that is
    const RoadCar* roomFor = nullptr;
    double roomAt = 0.0;
    /// The nearest on each side, and where it leaves this car
    const RoadCar* left = nullptr;
    const RoadCar* right = nullptr;
    double leftRoom = 0.0;
    double rightRoom = 0.0;
    bool between = false;

    double bendHere = 0.0;
    /// The tightest within its braking distance, its inside, and how far the first corner is
    double bend = 0.0;
    double inside = 0.0;
    double corner = kNever;
    double looks = 0.0;
    /// The same farther on, to cover in time
    double coverBend = 0.0;
    double coverInside = 0.0;
    double coverCorner = kNever;
    double coverLooks = 0.0;
    bool inCorner = false;
    bool leftCorner = false;
    /// Stays out beside a car while it drops back behind it
    bool holdsOut = false;
    bool passBlocked = false;

    /// Right of the road's middle: none to stay on its line
    std::optional<double> lateral{};

    void slowTo(double speed) { out.cap = js::min(out.cap, speed); }
    void follow(const RoadCar& other, double gap) {
        slowTo(followingSpeed(other.speed, other.gaining, gap, brakes));
    }
    double room(const RoadCar& other) const { return driver.forPlayer || other.player ? kForPlayer : 0.0; }
};

struct TrafficPlan::Meeting {
    const Path& mine;
    const Path& its;
    const RoadCar& me;
    const RoadCar& other;
    double line = 0.0;
    /// Right of its line at the end
    double goal = 0.0;
    double rate = 0.0;
    /// Of the other car, now
    double ahead = 0.0;
    // How near is too near
    double along = 0.0;
    double across = 0.0;
    /// The side of the other that this car is on
    double side = 1.0;
    /// The road is dry, and others can be trusted to go where they want to
    bool predicts = true;
};

void TrafficPlan::start(std::size_t cars, bool launched) {
    cars_.assign(cars, {});
    memories_.assign(cars, {});
    for (Memory& memory : memories_) {
        memory.alongside.assign(cars, false);
        memory.launched = launched;
    }
    blocking_.assign(cars, false);
    paths_.assign(cars, {});
    order_.clear();
    rolling_.reset();
    greenAt_.reset();
    yellows_.clear();
    hold(false);
    slowFor_.assign(cars, 0.0);
    slow_.assign(cars, false);
}

void TrafficPlan::forget(std::size_t car) {
    Memory fresh;
    fresh.alongside.assign(cars_.size(), false);
    fresh.launched = memories_[car].launched;
    fresh.startLane = memories_[car].startLane;
    memories_[car] = std::move(fresh);
}

void TrafficPlan::leaveLane(std::size_t car, double now) {
    // It looks so far ahead for the first corner (m, s), and is under way by then (s)
    constexpr double kLeast = 40.0;
    constexpr double kAhead = 2.0;
    constexpr double kBy = 6.0;
    const RoadCar& is = cars_[car];
    const double there = std::fmod(is.s + js::max(kLeast, is.speed * kAhead), track_.length());
    if (std::abs(track_.curvatureAt(there)) > kBend || is.driven > kStartLanes || now > kBy)
        memories_[car].startLane.reset();
}

void TrafficPlan::moves(std::size_t car, double aside, double goal, double rate) {
    cars_[car].aside = aside;
    cars_[car].goal = goal;
    cars_[car].rate = rate;
}

double TrafficPlan::ahead(const RoadCar& from, const RoadCar& to) const {
    return wrapHalf(to.s - from.s, track_.length());
}

void TrafficPlan::look(double now) {
    now_ = now;
    for (Path& path : paths_)
        path.known = false;
    for (std::size_t i = 0; i < cars_.size(); i++)
        blocking_[i] = !rolling_ && judge(i, now);
    order_.resize(cars_.size());
    std::iota(order_.begin(), order_.end(), 0U);
    std::ranges::stable_sort(order_, std::ranges::greater{},
                             [this](std::size_t i) { return cars_[i].distance; });
}

/// Held up behind a car no faster, not slow by itself
bool TrafficPlan::queues(const RoadCar& car) const {
    if (car.speed < kStands)
        return false;
    return std::ranges::any_of(cars_, [&](const RoadCar& other) {
        if (&other == &car || !other.there)
            return false;
        const double gap = ahead(car, other);
        return gap > -kRacerLength / 2.0 && gap < kQueueMetres + kQueueSeconds * car.speed &&
               other.speed < car.speed + kQueueFaster;
    });
}

bool TrafficPlan::judge(std::size_t i, double now) {
    const RoadCar& car = cars_[i];
    if (!car.there || car.inPits)
        return false;
    if (rolling_)
        return car.retired;
    if (car.retired || car.lost)
        return true;
    if (greenAt_ && now - *greenAt_ < kGreenSeconds)
        return false;
    if (now < kStartSeconds || car.driven < kStartMetres)
        return false;
    const double own = car.own->eased(car.s) * (held_ ? kSafetyCarPace : 1.0);
    const double speed = std::abs(car.speed);
    if (!memories_[i].launched) {
        if (goes(speed, own) || now > kGoesBy)
            memories_[i].launched = true;
        else if (!(speed < kStands && now > kStandsFrom))
            return false;
    }
    return (crawls(speed, own) && !queues(car)) || std::abs(car.askew) > kAcross;
}

void TrafficPlan::raiseYellows(double seconds, double now) {
    // A car farther than this from the road needs none (m)
    constexpr double kBeside = 4.0;
    if (rolling_) {
        yellows_.clear();
        return;
    }
    std::vector<YellowZones::Danger> dangers;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        if (!judge(i, now))
            continue;
        const RoadCar& car = cars_[i];
        const double half = track_.sampleAt(car.s).width / 2.0;
        const double aside = std::abs(car.lateral);
        if (aside < half + kBeside)
            dangers.push_back({.car = i,
                               .s = car.s,
                               .grave = (std::abs(car.speed) < kStands && aside < half) ||
                                        std::abs(car.askew) > std::numbers::pi / 2.0});
    }
    yellows_.update(seconds, dangers, track_.length());
}

void TrafficPlan::forgetSlow() {
    std::ranges::fill(slowFor_, 0.0);
    slow_.assign(cars_.size(), false);
}

bool TrafficPlan::isTooSlow(std::size_t i, double now) const {
    // Of what it should do here, and so much with a car that has lost grip
    constexpr double kShare = 0.7;
    constexpr double kHurtShare = 0.8;
    constexpr double kHurt = 0.9;
    // Held up for some other reason: by a car so far ahead (s), or by what it is about to go round (m, s)
    constexpr double kHeldUp = 1.5;
    constexpr double kGoesRound = 40.0;
    constexpr double kGoesRoundIn = 3.0;
    const RoadCar& car = cars_[i];
    if (!car.there || car.inPits || car.retired || car.finished)
        return false;
    if ((greenAt_ && now - *greenAt_ < kGreenSeconds) || now < kStartSeconds || car.driven < kStartMetres ||
        !memories_[i].launched)
        return false;
    const double own = car.own->eased(car.s);
    const double should =
        held_ ? js::min(kSafetyCarFastest, kSafetyCarPace * own) : own * lifted(yellows_.at(car.s, i));
    const double speed = js::max(0.0, car.speed);
    if (speed >= (car.grip < kHurt ? kHurtShare : kShare) * should)
        return false;
    const double fast = js::max(speed, should);
    const bool crawling = crawls(speed, own * (held_ ? kSafetyCarPace : 1.0));
    if (car.player && obeyed_ && car.grip >= kHurt && !crawling)
        return false;
    for (std::size_t k = 0; k < cars_.size(); k++) {
        const RoadCar& other = cars_[k];
        // Whoever crawls along behind one that is slow itself is slow too
        if (k == i || !other.there || other.inPits || (crawling && (slow_[k] || yellows_.isOutFor(k))))
            continue;
        const double gap = ahead(car, other);
        if (gap > -kRacerLength / 2.0 && gap < kQueueMetres + kHeldUp * fast &&
            other.speed < speed + kQueueFaster)
            return false;
    }
    return crawling || std::ranges::none_of(yellows_.zones(), [&](const YellowZones::Zone& zone) {
               const double gap = ahead(car, cars_[zone.car]);
               return zone.car != i && gap > -kRacerLength / 2.0 && gap < kGoesRound + kGoesRoundIn * fast;
           });
}

void TrafficPlan::findSlow(double seconds, double now) {
    // It has to last, and to be over, for so long (s)
    constexpr double kLasts = 3.0;
    if (rolling_ || !(held_ || !yellows_.zones().empty())) {
        forgetSlow();
        return;
    }
    std::vector<bool> is(cars_.size());
    for (std::size_t i = 0; i < cars_.size(); i++)
        is[i] = isTooSlow(i, now);
    for (std::size_t i = 0; i < cars_.size(); i++) {
        double& lasts = slowFor_[i];
        lasts = is[i] ? js::min(kLasts, lasts + seconds) : js::max(0.0, lasts - seconds);
        slow_[i] = slow_[i] ? lasts > 0.0 : lasts >= kLasts;
    }
}

bool TrafficPlan::isOff(const RoadCar& car) const {
    // So far past the edge (m)
    constexpr double kOff = 1.0;
    return std::abs(car.lateral) > track_.sampleAt(car.s).width / 2.0 + kOff;
}

/// Under a flag nobody passes such a car, unless it owes them a place
bool TrafficPlan::holdsPlace(const RoadCar& car, const RoadCar& before) const {
    return !before.retired && !before.finished && !before.inPits && !slow_[indexOf(before)] &&
           !isOff(before) && !(before.player && car.owed);
}

const TrafficPlan::Path& TrafficPlan::pathOf(std::size_t i) {
    Path& path = paths_[i];
    if (path.known)
        return path;
    const RoadCar& car = cars_[i];
    path.known = true;
    path.line = lineOffset(track_.sampleAt(car.s), car.line);
    for (std::size_t k = 0; k < kMoments; k++) {
        const double way =
            travelled(js::max(0.0, car.speed), car.gaining, static_cast<double>(k + 1) * kMoment);
        const TrackSample then = track_.sampleAt(std::fmod(car.s + way, track_.length()));
        const double line = lineOffset(then, car.line);
        path.moments[k] = {.travelled = way,
                           .line = line,
                           .edge = js::max(2.0, js::max(then.width / 2.0 - 0.5, std::abs(line)))};
    }
    return path;
}

double TrafficPlan::cornerSpeed(const RoadCar& me, double corner) const {
    if (!std::isfinite(corner))
        return me.speed;
    return (track_.sampleAt(std::fmod(me.s + corner, track_.length())).plannedSpeed / 3.6) * me.pace;
}

void TrafficPlan::lookAround(Work& w) {
    const RoadCar& me = w.me;
    const double looksForStanding = 40.0 + me.speed * 3.0;
    const double farthest = js::max(kLooksAhead, looksForStanding);
    for (std::size_t i = 0; i < cars_.size(); i++) {
        const RoadCar& other = cars_[i];
        if (i == w.index || !other.there)
            continue;
        const double gap = ahead(me, other);
        const double toRight = other.lateral - me.lateral;
        const bool beside = alongside(w.memory.alongside[i], gap, toRight);
        w.memory.alongside[i] = beside;
        w.anyAlongside = w.anyAlongside || beside;
        if (gap > farthest || gap < -kLooksBack)
            continue;
        if (blocking_[i]) {
            if (gap > -kRacerLength && gap < looksForStanding) {
                w.standing.push_back(&other);
                w.standingGap = js::min(w.standingGap, gap);
            }
            continue;
        }

        if (w.stays && gap > 0.0 && gap < w.beforeGap && holdsPlace(me, other)) {
            w.before = &other;
            w.beforeGap = gap;
        }
        const double margin = w.room(other);
        const double wider = 0.5 * margin;
        if (std::abs(gap) < kRacerLength + 1.5) {
            const double keeps = w.beside + (wider + angled(me, other));
            if (std::abs(toRight) < keeps) {
                const double side = me.lateral >= other.lateral ? 1.0 : -1.0;
                w.lateral = other.lateral + side * keeps;
                if (side > 0.0 && (w.left == nullptr || other.lateral > w.left->lateral)) {
                    w.left = &other;
                    w.leftRoom = keeps;
                } else if (side < 0.0 && (w.right == nullptr || other.lateral < w.right->lateral)) {
                    w.right = &other;
                    w.rightRoom = keeps;
                }
                // No road left on that side
                if (std::abs(*w.lateral) > w.out.half && gap > -0.5 * kRacerLength)
                    w.squeezedBy = &other;
                w.roomFor = &other;
                w.roomAt = *w.lateral;
            }
        }
        if (gap > 0.5 && gap < kRacerLength * 1.1 && std::abs(toRight) < w.beside + 2.2 &&
            (beside || std::abs(toRight) >= kRacerWidth * 0.85))
            w.alongsideAhead = &other;
        const bool passes = w.memory.passing == i;
        // The one that it passes stays the one, once it is out of its tow
        if (gap > 0.0 && gap < 90.0 && gap < w.aheadGap &&
            (passes || std::abs(toRight) < kRacerWidth + 0.4 + wider)) {
            w.ahead = &other;
            w.aheadGap = gap;
            w.aheadWider = wider;
        }
        const double closing = other.speed - me.speed;
        if (gap < -kRacerLength && gap > -kCoversFrom && closing > 0.6 && -gap < w.attackerGap) {
            w.attacker = &other;
            w.attackerGap = -gap;
        }
        if (gap < 0.0 && gap > -kFeelsRival && -gap < w.rivalGap &&
            std::abs(other.distance - me.distance) < 0.5 * w.length) {
            w.rivalGap = -gap;
            w.rivalCloses = closing;
        }
        if (gap < 0.0 && gap > -kLooksBack && -gap < w.lapperGap &&
            other.distance > me.distance + 0.5 * w.length && !other.retired && !other.finished) {
            w.lapper = &other;
            w.lapperGap = -gap;
        }
        const double inWay = passes ? kRacerWidth + 0.15 : kRacerWidth + 0.35;
        if (gap > 0.0 && gap < kFollows && std::abs(toRight) < inWay + wider)
            w.follow(other, gap - kRacerLength - margin);
    }
}

void TrafficPlan::betweenTwo(Work& w) const {
    if (w.left == nullptr || w.right == nullptr)
        return;
    w.between = true;
    const double from = w.left->lateral + w.leftRoom;
    const double to = w.right->lateral - w.rightRoom;
    w.lateral = 0.5 * (from + to);
    w.roomFor = nullptr;
    if (from <= to)
        return;
    // No room for three: in behind the first of them, unless this one is clearly ahead
    const double toLeft = ahead(w.me, *w.left);
    const double toRight = ahead(w.me, *w.right);
    const double first = js::max(toLeft, toRight);
    if (first > -0.5 * kRacerLength)
        w.slowTo(js::min(w.left->speed, w.right->speed) - dropsBack(first));
}

void TrafficPlan::lookForCorners(Work& w) const {
    const RoadCar& me = w.me;
    w.bendHere = w.here.curvature;
    double bend = w.bendHere;
    double coverBend = w.bendHere;
    w.corner = std::abs(w.bendHere) > kBend ? 0.0 : kNever;
    w.coverCorner = w.corner;
    w.looks = 30.0 + (me.speed * me.speed) / 60.0;
    w.coverLooks = w.looks + 130.0;
    for (double d = 10.0; d <= w.coverLooks; d += 10.0) {
        const double there = track_.curvatureAt(std::fmod(me.s + d, w.length));
        const double sharp = std::abs(there);
        if (d <= w.looks) {
            if (sharp > kBend && !std::isfinite(w.corner))
                w.corner = d;
            if (sharp > std::abs(bend))
                bend = there;
        }
        if (sharp > kBend && !std::isfinite(w.coverCorner))
            w.coverCorner = d;
        if (sharp > std::abs(coverBend))
            coverBend = there;
    }
    w.bend = std::abs(bend);
    w.inside = js::sign(bend);
    w.coverBend = std::abs(coverBend);
    w.coverInside = js::sign(coverBend);
    w.out.reach = w.bend > kTightBend ? 1.2 : w.bend > kBend ? 2.5 : 6.0;
    w.inCorner = std::abs(w.bendHere) > kTurns;
    w.leftCorner = w.memory.wasInCorner && !w.inCorner;
    if (w.leftCorner)
        w.memory.covers = 0;
    w.memory.wasInCorner = w.inCorner;
}

/// A pass under way as a flag comes out: in behind again
void TrafficPlan::callOff(Work& w) const {
    Memory& memory = w.memory;
    if (w.waits)
        memory.committed = 0.0;
    if (!memory.passing)
        return;
    const RoadCar& other = cars_[*memory.passing];
    if (!(w.waits && &other == w.ahead) && &other != w.before)
        return;
    const double itsLine = w.out.line + other.lateral - lineOffset(track_.sampleAt(other.s), w.me.line);
    if (std::abs(w.me.lateral - itsLine) > kRacerWidth * 0.75) {
        memory.backingOff = *memory.passing;
        memory.backSide = js::sign(w.me.lateral - itsLine);
    }
    memory.passing.reset();
}

void TrafficPlan::overtake(Work& w) {
    const RoadCar& me = w.me;
    Memory& memory = w.memory;
    if (memory.committed != 0.0 && wrapHalf(me.s - memory.committedUntil, w.length) > 0.0)
        memory.committed = 0.0;
    w.takesBack = w.ahead != nullptr && w.ahead->player && me.owed;
    w.waits =
        w.flagged && !w.takesBack && !(w.ahead != nullptr && (slow_[indexOf(*w.ahead)] || isOff(*w.ahead)));
    if (w.waits || w.before != nullptr)
        callOff(w);
    if (memory.goingWide && (w.driver.forPlayer || w.waits || w.narrow || w.anyAlongside || w.roomFor != nullptr ||
                             w.ahead == nullptr || indexOf(*w.ahead) != memory.goingWide->car ||
                             wrapHalf(me.s - memory.goingWide->until, w.length) > 0.0))
        memory.goingWide.reset();
    if (w.ahead == nullptr || w.lateral)
        return;

    const RoadCar& other = *w.ahead;
    const double closing = me.speed - other.speed;
    const bool laps = other.distance < me.distance - 0.5 * w.length;
    if (laps) {
        w.closes = js::min(w.closes, -2.0);
        w.spacing *= 0.85;
    }
    // It gets ready early to take its place back (m)
    constexpr double kTakesBack = 45.0;
    if (!(w.aheadGap < 8.0 + js::max(0.0, closing) * 2.2 + me.speed * 0.42 ||
          (w.takesBack && w.aheadGap < kTakesBack)))
        return;
    const double half = w.out.half;
    const double itsLateral = other.lateral;
    const double roomRight = half - itsLateral;
    const double roomLeft = itsLateral + half;
    const double cornerAt = cornerSpeed(me, w.corner);
    const double braking = brakingDistance(me.speed, cornerAt, w.braking);
    const double insideRoom = w.inside > 0.0   ? roomRight
                              : w.inside < 0.0 ? roomLeft
                                               : js::max(roomLeft, roomRight);
    const double outsideRoom = w.inside > 0.0   ? roomLeft
                               : w.inside < 0.0 ? roomRight
                                                : js::min(roomLeft, roomRight);
    if (!w.driver.forPlayer && !w.flagged && !w.narrow && !w.anyAlongside && !laps && !memory.passing &&
        closing < 6.0 && me.laps >= 1 && w.wet < 0.5 && !memory.goingWide &&
        startsCutBack({.inside = w.inside,
                       .corner = w.corner,
                       .braking = braking,
                       .cornerSpeed = cornerAt,
                       .insideRoom = insideRoom,
                       .outsideRoom = outsideRoom,
                       .spacing = w.spacing,
                       .gap = w.aheadGap,
                       .skill = w.driver.skill,
                       .liking = w.driver.manner.cutsBack}))
        memory.goingWide = {.car = indexOf(other),
                            .wide = true,
                            .inside = w.inside,
                            .until = std::fmod(me.s + w.corner + 110.0, w.length)};
    if (!memory.goingWide) {
        // Its tow runs down its line: how far it is off that, on this car's line here
        const double itsLine = w.out.line + itsLateral - lineOffset(track_.sampleAt(other.s), me.line);
        attack(w, closing, itsLine, roomLeft, roomRight, cornerAt, braking);
        return;
    }
    const CutBack way = cutBack({.wide = memory.goingWide->wide,
                                 .inside = memory.goingWide->inside,
                                 .halfRoad = half,
                                 .ahead = itsLateral,
                                 .gap = w.aheadGap,
                                 .spacing = w.spacing,
                                 .inCorner = w.inCorner,
                                 .corner = w.corner});
    memory.goingWide->wide = way.wide;
    w.lateral = way.lateral;
    w.out.cutBack = way.pace;
    if (!way.wide && std::abs(way.lateral - itsLateral) >= w.spacing) {
        memory.passing = indexOf(other);
        memory.passSide = memory.goingWide->inside;
        w.out.rate = js::max(w.out.rate, kPullsOut * w.nimble);
    } else {
        w.follow(other, w.aheadGap - kRacerLength);
    }
}

/// @param tow where the other's air is, right of the road's middle
void TrafficPlan::attack(Work& w, double closing, double tow, double roomLeft, double roomRight,
                         double cornerSpeed, double braking) {
    const RoadCar& me = w.me;
    const RoadCar& other = *w.ahead;
    Memory& memory = w.memory;
    const bool holds = memory.passing == indexOf(other);
    double side = attackSide({.roomLeft = roomLeft,
                              .roomRight = roomRight,
                              .spacing = w.spacing,
                              .inside = w.inside,
                              .corner = w.corner,
                              .braking = braking,
                              .offset = me.lateral - other.lateral});
    if (holds && memory.passSide != 0.0)
        side = memory.passSide;
    if (memory.committed != 0.0)
        side = memory.committed;
    const double room = side > 0.0 ? roomRight : roomLeft;
    // A car with less grip brakes earlier
    const double paces = clamp(other.pace / js::max(0.5, me.pace), 0.8, 1.25);
    const double itsBraking = brakingDistance(other.speed, cornerSpeed * paces, w.braking * paces * paces);
    // Not alongside where the road turns in: the corner is the other's
    if (memory.committed != 0.0 && holds && (w.inCorner || w.corner <= 10.0) &&
        w.aheadGap > 0.5 * kRacerLength)
        memory.committed = 0.0;
    const bool works =
        w.takesBack || memory.committed != 0.0 ||
        canPass({.gap = w.aheadGap,
                 .closing = closing,
                 .speed = me.speed,
                 .corner = w.corner,
                 .braking = braking,
                 .gained = itsBraking - braking,
                 .share = clamp(0.35 + 0.3 * js::max(0.0, w.driver.aggression) + w.driver.manner.lateBraking,
                                0.15, 0.85)});
    const double out = std::abs(me.lateral - tow);
    const bool isOut = out > kRacerWidth * 0.75;
    // For its own place it needs hardly any more speed, or none so near
    const bool ready = w.takesBack && (closing > 0.5 || w.aheadGap < 25.0);
    if (!w.driver.forPlayer && !w.waits && !w.narrow && room >= w.spacing &&
        (closing > w.closes || (holds && closing > w.closes - 2.5) || ready) && works) {
        // First the tow, then out of it with the speed that it gave, in time for the way across
        const double crossing = w.spacing / kPullsOut;
        const double from =
            (3.0 + js::max(0.0, closing) * (0.9 + crossing) + (std::isfinite(w.corner) ? 6.0 : 0.0)) *
            w.driver.manner.pullOut;
        if (!w.takesBack && w.aheadGap - kRacerLength > from && !isOut && !holds) {
            w.lateral = tow;
        } else {
            const double apart =
                w.takesBack ? js::min(room, js::max(w.spacing, w.beside + w.aheadWider)) : w.spacing;
            w.lateral = other.lateral + side * apart;
            memory.passing = indexOf(other);
            memory.passSide = side;
            if (!isOut)
                w.out.rate = kPullsOut * w.nimble;
        }
        // No changing sides on the brakes
        if (memory.committed == 0.0 && std::isfinite(w.corner) && w.corner < braking + 80.0) {
            memory.committed = side;
            memory.committedUntil = std::fmod(me.s + w.corner + 120.0, w.length);
        }
        return;
    }
    if (holds && isOut) {
        memory.backingOff = indexOf(other);
        memory.backSide = js::sign(me.lateral - tow);
    }
    memory.passing.reset();
    w.slowTo(js::max(held_ ? leastBehind(other) : 0.0,
                     other.speed + js::max(-4.0, (w.aheadGap - w.followGap) * 0.5)));
}

void TrafficPlan::keepPlace(Work& w) const {
    // At least so long behind, at its own speed (s)
    constexpr double kBehind = 0.5;
    if (w.before == nullptr)
        return;
    const RoadCar& other = *w.before;
    const double keeps = js::max(w.followGap, kRacerLength + kBehind * w.me.speed);
    const double lacks = w.beforeGap - keeps;
    // Behind the safety car it drops back at once from one that slows, wherever that is across the road
    const double eases = held_ && lacks < 0.0 ? js::max(-12.0, lacks * 0.85) : js::max(-4.0, lacks * 0.5);
    const double least = leastBehind(other);
    w.slowTo(js::max(least, other.speed + eases));
    w.slowTo(
        js::max(least, followingSpeed(other.speed, other.gaining,
                                      js::max(0.0, w.beforeGap - kRacerLength - w.room(other)), w.brakes)));
}

void TrafficPlan::backOff(Work& w) {
    Memory& memory = w.memory;
    if (memory.passing && (w.ahead == nullptr || indexOf(*w.ahead) != *memory.passing))
        memory.passing.reset();
    if (!memory.backingOff)
        return;
    const RoadCar& other = cars_[*memory.backingOff];
    const double gap = other.there ? ahead(w.me, other) : -kNever;
    const double behind = gap - kRacerLength;
    if (blocking_[*memory.backingOff] || gap <= 0.0 || gap > 60.0 ||
        (behind > 4.0 && w.me.speed <= other.speed + 1.0)) {
        memory.backingOff.reset();
        return;
    }
    const double itsLine = w.out.line + other.lateral - lineOffset(track_.sampleAt(other.s), w.me.line);
    if (!w.lateral) {
        w.lateral = itsLine + memory.backSide * js::max(std::abs(w.me.lateral - itsLine), kRacerWidth + 0.5);
        w.holdsOut = true;
    }
    w.slowTo(js::max(0.0, other.speed - 1.0));
    w.follow(other, behind);
}

void TrafficPlan::leaveStart(Work& w) const {
    std::optional<double>& lane = w.memory.startLane;
    if (!lane)
        return;
    if (w.bend > kBend || w.me.driven > kStartLanes)
        lane.reset();
    else if (!w.lateral)
        w.lateral = *lane;
}

void TrafficPlan::yieldCorner(Work& w) const {
    // Not to the player, if that owes this car its place
    if (w.alongsideAhead != nullptr && w.bend > kBend && !(w.alongsideAhead->player && w.me.owed)) {
        const double gap = ahead(w.me, *w.alongsideAhead);
        if (!ownsCorner(gap, w.me.lateral, w.alongsideAhead->lateral, w.inside))
            w.slowTo(w.alongsideAhead->speed - dropsBack(gap));
    }
    if (w.squeezedBy != nullptr)
        w.slowTo(w.squeezedBy->speed - 2.0);
}

void TrafficPlan::cover(Work& w) const {
    const RoadCar& me = w.me;
    Memory& memory = w.memory;
    const double half = w.out.half;
    const bool inLane = memory.startLane && w.lateral == memory.startLane;
    const bool free = !w.lateral || inLane;
    const bool cornerAhead = w.coverBend > kBend && w.coverInside != 0.0 && w.coverCorner <= w.coverLooks;
    const double inside = cornerAhead ? w.coverInside : w.inside;

    const bool covered = memory.covering.has_value();
    const bool holds =
        covered && !w.inCorner && !w.flagged && w.lapper == nullptr && w.roomFor == nullptr && free &&
        (me.brake >= 0.05 || w.attacker != nullptr || (cornerAhead && w.coverCorner < w.looks + 40.0));
    std::optional<double> starts;
    if (!covered && w.attacker != nullptr && free && !memory.passing && w.covers > 0.0 && !w.inCorner &&
        w.lapper == nullptr && !w.flagged && !w.narrow && !(me.laps == 0 && w.wet > 0.5) && w.roomFor == nullptr &&
        !w.anyAlongside && w.alongsideAhead == nullptr && (cornerAhead || inLane) && memory.covers < 1 &&
        me.brake < 0.05 && canStillCover(w.attackerGap, js::max(0.0, w.attacker->speed - me.speed))) {
        const double to = coverAt({.line = w.out.line,
                                   .mine = me.lateral,
                                   .attacker = w.attacker->lateral,
                                   .halfRoad = half,
                                   .inside = inside,
                                   .strength = w.covers,
                                   .inStartLane = inLane});
        // There before it has to brake; off the start, once it gets going
        const double across = me.speed * (std::abs(to - me.lateral) / (kPullsOut * w.nimble) + 0.3);
        const double left =
            w.coverCorner - brakingDistance(me.speed, cornerSpeed(me, w.coverCorner), w.braking);
        if (inLane ? goes(me.speed, me.own->at(me.s)) : left > across)
            starts = to;
    }
    if (starts) {
        memory.covers++;
        memory.covering = *starts;
        if (inLane)
            memory.startLane = *starts;
    } else if (!holds) {
        memory.covering.reset();
        return;
    }
    // Straight on, once it brakes hard
    if (me.brake > 0.25 && std::abs(*memory.covering - me.lateral) > 0.35)
        memory.covering = clamp(me.lateral, -half, half);
    w.lateral = clamp(*memory.covering, -half, half);
    w.out.rate = js::max(w.out.rate, kPullsOut * w.nimble);
}

void TrafficPlan::letThrough(Work& w) const {
    // Under a flag it stays behind
    if (w.lapper == nullptr || w.lateral || w.stays)
        return;
    const GiveWay way = giveWay({.line = w.out.line,
                                 .halfRoad = w.out.half,
                                 .inside = w.inside,
                                 .mine = w.me.lateral,
                                 .lateral = w.lapper->lateral,
                                 .gap = w.lapperGap,
                                 .speed = w.lapper->speed});
    w.lateral = way.lateral;
    w.out.yields = way.pace;
    w.slowTo(way.cap);
    w.out.reach = js::max(w.out.reach, js::min(w.out.half, 3.2));
    w.out.rate = js::max(w.out.rate, kLetsThrough);
}

void TrafficPlan::goRound(Work& w) const {
    if (w.standing.empty())
        return;
    // The first of them, and those abreast of it
    const RoadCar* first = nullptr;
    std::vector<Blocked> abreast;
    bool clear = true;
    for (const RoadCar* car : w.standing) {
        const double gap = ahead(w.me, *car);
        if (first == nullptr && gap == w.standingGap)
            first = car;
        if (gap > w.standingGap + 2.0 * kRacerLength)
            continue;
        const double half = blockedHalf(car->askew);
        abreast.push_back({car->lateral, half});
        if (std::abs(w.me.lateral - car->lateral) < half + kRacerWidth / 2.0)
            clear = false;
    }
    const double gap = js::max(0.0, w.standingGap - kRacerLength);
    const auto stopsIn = [&w](double metres) {
        return std::sqrt(2.0 * 0.6 * w.braking * js::max(0.0, metres));
    };
    const std::optional<FreeRoad> way = wayPast(abreast, w.here.width / 2.0 - 0.3, w.out.line);
    if (!way) {
        w.slowTo(stopsIn(gap - 6.0));
        return;
    }
    w.lateral = way->lateral;
    w.out.reach = js::max(w.out.reach, w.here.width / 2.0);
    w.out.rate = kPastStanding;
    if (!clear)
        w.slowTo(js::max(js::max(0.0, first->speed) + clamp(gap - 1.0, 0.0, 6.0), stopsIn(gap - 4.0)));
    else if (std::abs(w.me.lateral - way->lateral) > 1.0 || way->width < kRacerWidth + 1.5)
        w.slowTo(js::max(first->speed + 6.0, stopsIn(gap - 4.0)));
}

/// From where it wants to be to where the corner and the cars beside it let it
void TrafficPlan::keepRoom(Work& w) const {
    const double line = w.out.line;
    const double half = w.out.half;
    std::optional<double> at;
    if (w.lateral)
        at = clamp(*w.lateral, -half, half);
    double most = w.out.reach;
    if (w.holdsOut)
        most = js::max(most, w.here.width / 2.0);
    if (w.between && at)
        most = js::max(most, std::abs(*at - line));
    w.out.reach = most;
    const bool retakes = w.takesBack && w.memory.passing == indexOf(*w.ahead);
    if ((w.memory.covering || retakes) && at)
        most = js::max(most, js::min(half * 2.0, std::abs(*at - line)));
    // Another driver also makes room; the player may not
    const bool careful = w.roomFor != nullptr && (w.room(*w.roomFor) > 0.0 || w.wet > 0.5);
    if (careful && w.lateral == w.roomAt)
        most = js::max(most, js::min(std::abs(at.value_or(line) - line), most + kPastReach));
    w.out.goal = at ? clamp(*at - line, -most, most) : 0.0;
    if (!careful)
        return;
    const double gap = ahead(w.me, *w.roomFor);
    const double apart = std::abs(line + w.out.goal - w.roomFor->lateral);
    if (apart < kRacerWidth + 0.4 && gap > (w.room(*w.roomFor) > 0.0 ? -0.5 * kRacerLength : 0.0))
        w.slowTo(w.roomFor->speed - dropsBack(gap));
}

std::optional<TrafficPlan::Conflict> TrafficPlan::meet(const Meeting& of) {
    static const std::array<double, kMoments> kStillOff = [] {
        std::array<double, kMoments> out{};
        for (std::size_t k = 0; k < kMoments; k++)
            out[k] = js::exp(-(static_cast<double>(k + 1) * kMoment) / kHandsLag);
        return out;
    }();
    const RoadCar& me = of.me;
    const RoadCar& other = of.other;
    // Nobody knows for sure what the player does next
    const double unsureAlong = other.player ? 1.0 : 0.0;
    const double unsureAcross = other.player ? 0.25 : 0.0;
    std::optional<Conflict> out;
    for (std::size_t k = 0; k < kMoments; k++) {
        const double t = static_cast<double>(k + 1) * kMoment;
        const Path::Moment& mine = of.mine.moments[k];
        const Path::Moment& its = of.its.moments[k];
        if (std::abs(of.ahead + its.travelled - mine.travelled) >= of.along + unsureAlong * t)
            continue;
        double there = 0.0;
        if (other.player) {
            there = other.lateral + other.across * js::min(t, 0.5);
        } else {
            const double moves =
                of.predicts ? clamp(other.goal - other.aside, -other.rate * t, other.rate * t) : 0.0;
            there = clamp(other.lateral + its.line - of.its.line + moves, js::min(-its.edge, other.lateral),
                          js::max(its.edge, other.lateral));
        }
        const double planned =
            me.lateral + (mine.line - of.line) + clamp(of.goal - me.aside, -of.rate * t, of.rate * t);
        const double here = planned + (me.lateral + me.across * t - planned) * kStillOff[k];
        const double lacks = of.across + unsureAcross * t - of.side * (here - there);
        if (lacks > 0.0) {
            if (!out)
                out = Conflict{.moment = k + 1, .lacks = 0.0};
            out->lacks = js::max(out->lacks, lacks);
        }
    }
    return out;
}

void TrafficPlan::checkPath(Work& w) {
    const RoadCar& me = w.me;
    const double line = w.out.line;
    const double farthest = kPathAhead + js::max(0.0, me.speed) * kSees;
    // The first of two ways across: the plan's, or what a car before in this list made of it
    std::optional<double> goal;
    bool evades = false;
    double cap = kNever;
    // Without what the tow takes from the brakes
    const FollowBrakes brakes{.dry = w.brakes.dry, .now = w.brakes.now, .lostToTow = 0.0};
    for (std::size_t i = 0; i < cars_.size(); i++) {
        const RoadCar& other = cars_[i];
        if (i == w.index || !other.there || blocking_[i])
            continue;
        const double gap = ahead(me, other);
        if (gap < -kPathBehind || gap > farthest)
            continue;
        const double margin = other.player ? kForPlayer : 0.0;
        const double along = kRacerLength + 0.6 + margin;
        const bool beside = std::abs(gap) < along;
        const double across = kRacerWidth + 0.2 + 0.5 * margin + (beside ? angled(me, other) : 0.0);
        // Two of the computer's drivers side by side go by the rules above
        const bool byRules = !other.player && !w.driver.forPlayer;
        if (byRules && beside && std::abs(other.lateral - me.lateral) < across)
            continue;
        const double side = orElse(js::sign(me.lateral - other.lateral), 1.0);
        Meeting meeting{.mine = pathOf(w.index),
                        .its = pathOf(i),
                        .me = me,
                        .other = other,
                        .line = line,
                        .goal = goal.value_or(w.out.goal),
                        .rate = w.out.rate,
                        .ahead = gap,
                        .along = along,
                        .across = across,
                        .side = side,
                        .predicts = w.driver.inWeather >= 0.999};
        const std::optional<Conflict> conflict = meet(meeting);
        if (!conflict)
            continue;
        if (gap >= along) {
            cap =
                js::min(cap, followingSpeed(other.speed, other.gaining, gap - kRacerLength - margin, brakes));
        } else if (gap > -along) {
            if (byRules)
                continue;
            double wanted = meeting.goal + side * (conflict->lacks + 0.1);
            // Close beside, never any nearer
            const double stays = me.lateral - line;
            if (side * (me.lateral - other.lateral) < across + 1.5 && side * (stays - wanted) > 0.0)
                wanted = stays;
            const bool inTime = std::abs(wanted - me.aside) <=
                                kEvades * static_cast<double>(conflict->moment) * kMoment + 0.3;
            const bool onRoad = std::abs(line + wanted) <= w.out.half;
            if (onRoad) {
                goal = wanted;
                evades = true;
            }
            if ((!onRoad || !inTime) && gap > -0.5 * kRacerLength)
                cap = js::min(cap, js::max(0.0, other.speed) - dropsBack(gap));
        } else {
            // Behind: it doesn't cut across its nose, unless it is in its way as it is
            meeting.goal = me.aside;
            if (!meet(meeting))
                goal = me.aside;
        }
    }
    w.slowTo(cap);
    if (goal)
        w.out.goal = *goal;
    if (evades)
        w.out.rate = js::max(w.out.rate, kEvades);
}

Course TrafficPlan::formUp(std::size_t index, const RoadDriver& driver) const {
    // Cars so near are beside it, and so near ahead count (m)
    constexpr double kBeside = kRacerLength + 1.5;
    constexpr double kLooks = 80.0;
    // Those that started before it stay so far ahead (m): the next one, and the one before that in its own
    // line
    constexpr double kNext = 10.0;
    constexpr double kOwnLine = 12.0;
    constexpr double kEases = 8.0;
    constexpr double kMostAside = 6.0;
    const RoadCar& me = cars_[index];
    const TrackSample here = track_.sampleAt(me.s);
    Course out;
    out.line = lineOffset(here, me.line);
    out.half = here.width / 2.0 - kRoadEdge;
    const double wet = clamp((1.0 - driver.inWeather) / 0.25, 0.0, 1.0);
    const double grip = clamp(js::pow(driver.inWeather, 2.0), 0.3, 1.0);
    const FollowBrakes brakes{
        .dry = driver.braking, .now = driver.braking * grip, .lostToTow = driver.lostToTow};
    out.rate = kSideways * (1.0 - 0.45 * wet);
    out.cap = *rolling_;
    double to = clamp(out.line + rollingAside(me.grid), -out.half, out.half);
    for (const RoadCar& other : cars_) {
        if (&other == &me || !other.there)
            continue;
        const double gap = ahead(me, other);
        const double right = other.lateral - me.lateral;
        const double more = other.player ? 0.5 * kForPlayer : 0.0;
        if (std::abs(gap) < kBeside && std::abs(right) < kBesideSpacing + more)
            to = clamp(other.lateral + (right <= 0.0 ? 1.0 : -1.0) * (kBesideSpacing + more), -out.half,
                       out.half);
        if (gap > 0.0 && gap < kLooks && std::abs(right) < kRacerWidth + 0.35 + more)
            out.cap = js::min(out.cap,
                              followingSpeed(other.speed, other.gaining,
                                             gap - kRacerLength - (other.player ? kForPlayer : 0.0), brakes));
        if (other.grid < me.grid && !other.retired && other.speed > 5.0 && gap > -15.0 && gap < 35.0) {
            const double least = other.grid + 1 == me.grid ? kNext : kOwnLine;
            if (gap < least + kEases)
                out.cap = js::min(out.cap, js::max(0.0, other.speed + js::min(0.0, (gap - least) * 0.5)));
        }
    }
    out.goal = clamp(to - out.line, -kMostAside, kMostAside);
    return out;
}

Course TrafficPlan::plan(std::size_t index, const RoadDriver& driver, double calm) {
    const RoadCar& me = cars_[index];
    Work w{.index = index,
           .me = me,
           .driver = driver,
           .memory = memories_[index],
           .length = track_.length(),
           .here = track_.sampleAt(me.s)};
    w.out.line = lineOffset(w.here, me.line);
    w.out.half = w.here.width / 2.0 - kRoadEdge;

    w.wet = clamp((1.0 - driver.inWeather) / 0.25, 0.0, 1.0);
    w.nimble = 1.0 - 0.45 * w.wet;
    w.out.rate = kSideways * w.nimble;
    const double grip = clamp(js::pow(driver.inWeather, 2.0), 0.3, 1.0);
    w.braking = class_->braking * grip;
    w.brakes = {.dry = driver.braking, .now = driver.braking * grip, .lostToTow = driver.lostToTow};

    const TrackSample soon = track_.sampleAt(std::fmod(me.s + js::max(12.0, me.speed * 0.6), w.length));
    const auto tight = [](const TrackSample& at) {
        return tightness(at.width / 2.0, std::abs(at.curvature), at.plannedSpeed / 3.6);
    };
    const double tightest = js::max(tight(w.here), tight(soon));
    const bool tightHere = tightest >= 0.25;
    w.narrow = tightest >= 0.35 && js::min(w.here.width, soon.width) < 2.0 * kRacerWidth + 2.2;
    const double caution = clamp(class_->caution + driver.caution - 0.25 * driver.aggression +
                                     driver.careful + (me.laps == 0 && w.wet > 0.5 ? 0.25 * w.wet : 0.0) +
                                     (tightHere ? 0.35 * tightest : 0.0) + calm,
                                 0.0, 1.0);
    const double careful = caution - kUsualCaution;
    w.spacing = js::max(kRacerWidth + 0.45, kPassSpacing * (1.0 + 0.5 * careful));
    w.closes = -1.0 + 3.0 * careful;
    w.followGap =
        js::max(12.0 + 10.0 * careful + 4.0 * w.wet, tightHere ? me.speed * (0.45 * tightest) : 0.0);
    w.beside = kBesideSpacing + 0.35 * w.wet;
    w.covers =
        driver.forPlayer
            ? 0.0
            : clamp((class_->covering * driver.covering + 0.2 * driver.aggression) * driver.manner.covers,
                    0.0, 1.0);

    const Yellow flag = yellows_.at(me.s);
    w.flagged = held_ || flag != Yellow::None;
    w.stays = (held_ || yellows_.at(me.s, index) != Yellow::None) && !me.inPits;
    w.out.lift = js::min(held_ ? kSafetyCarPace : 1.0, lifted(flag));

    lookAround(w);
    betweenTwo(w);
    lookForCorners(w);
    overtake(w);
    keepPlace(w);
    backOff(w);
    leaveStart(w);
    yieldCorner(w);
    cover(w);
    letThrough(w);
    goRound(w);
    keepRoom(w);
    if (me.racing)
        checkPath(w);

    // A pass that this corner has no room for: in behind again
    if (w.memory.passing && w.aheadGap > 0.5 * kRacerLength) {
        const double itsAside = w.ahead->lateral - lineOffset(track_.sampleAt(w.ahead->s), me.line);
        if (std::abs(w.out.goal - itsAside) < js::min(kRacerWidth + 0.35, w.spacing - 0.1)) {
            w.passBlocked = true;
            w.follow(*w.ahead, w.aheadGap - kRacerLength);
        }
    }
    if (!w.waits && w.memory.passing && w.aheadGap < kRacerLength * 1.6 && !w.passBlocked)
        w.out.push = 1.0 + 0.017 * (1.0 + js::max(0.0, driver.aggression));

    if (held_) {
        if (!driver.forPlayer)
            w.slowTo(safetyCarSpeed(w.here.plannedSpeed));
        w.slowTo(safetyCarSpeed(me.own->at(me.s) * 3.6));
    }

    // It fights for its place from the second lap on
    constexpr double kFights = 25.0;
    Memory& memory = w.memory;
    const bool passes = memory.passing || memory.goingWide || (w.ahead != nullptr && w.aheadGap < kFights);
    const bool covers = memory.covering || (w.attacker != nullptr && w.attackerGap < kFights);
    const BatteryUse use = batteryUse({.charge = me.charge,
                                       .fights = me.laps >= 1 && (passes || covers),
                                       .alone = w.ahead == nullptr && w.attacker == nullptr &&
                                                !w.anyAlongside && w.rivalGap > 2.0 * kFights,
                                       .flagged = w.flagged,
                                       .before = memory.battery,
                                       .since = now_ - memory.batterySince});
    if (use != memory.battery) {
        memory.battery = use;
        memory.batterySince = now_;
    }
    w.out.battery = use;

    w.out.mayErr = !driver.forPlayer && !w.flagged && me.laps >= 1 && me.racing && !me.finished;
    w.out.nerves = {.pressure = pressureFrom(w.rivalGap, w.rivalCloses),
                    .skill = driver.skill,
                    .speed = me.speed,
                    .inside = orElse(w.inside, js::sign(w.bendHere)),
                    .inCorner = w.inCorner,
                    .cornerNear = std::isfinite(w.corner) && w.corner < 140.0,
                    .braking = me.brake > 0.25,
                    .leavingCorner = (w.leftCorner || (w.inCorner && std::abs(w.bendHere) < 0.008)) &&
                                     me.throttle > 0.6 && me.brake < 0.05};
    w.out.alone = !w.anyAlongside && w.standing.empty() && w.roomFor == nullptr && !w.between;
    return w.out;
}

double TrafficPlan::setDown(std::size_t index, double now) {
    const RoadCar& car = cars_[index];
    const TrackSample here = track_.sampleAt(car.s);
    const double line = lineOffset(here, car.line);
    std::vector<Blocked> near;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        if (i == index || !judge(i, now))
            continue;
        const double gap = ahead(car, cars_[i]);
        if (gap > -kRacerLength && gap < 3.0 * kRacerLength)
            near.push_back({cars_[i].lateral, blockedHalf(cars_[i].askew)});
    }
    const std::optional<FreeRoad> way = wayPast(near, here.width / 2.0 - 0.3, line);
    return way ? way->lateral : line;
}

} // namespace lcd
