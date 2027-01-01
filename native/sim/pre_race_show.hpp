#pragma once

#include "sim/aerial_tour.hpp"
#include "sim/show_cameras.hpp"
#include "sim/show_timeline.hpp"
#include "sim/track.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

/// The show before a career's round, and its cameras: it plays while the round's qualifying, its grid or a
/// test day's car stands ready, and the drive waits under it (the web's `pre-race-show.ts`). Only a picture:
/// the cars stand where the drive put them.
namespace lcd {

class PreRaceShow {
public:
    /// The tyres' scene ends with the camera going into the wheel for so long (s)
    static constexpr double kDive = 1.1;
    /// Two presses within this pass over all of it (s)
    static constexpr double kDoublePress = 0.6;

    /// What there is to show. The same round, told again, keeps what it has seen: a race begun again has no
    /// second show
    struct Round {
        std::string series;
        int round = 0;
        bool test = false;
        /// How many take part
        int drivers = 0;
    };
    struct GridRow {
        /// As `RaceState::Standing::car`
        std::size_t car = 0;
        bool player = false;
        /// Its qualifying lap (ms)
        std::optional<double> lap{};
    };

    struct Frame {
        /// Since the last one (s), 0 in a pause
        double seconds = 0.0;
        /// It may play now
        bool allowed = false;
        /// The player doesn't want it: what begins meanwhile counts as shown, or it would come in the middle
        bool suppressed = false;
        /// The round's qualifying has just begun
        bool qualifying = false;
        /// The grid waits for its lights
        bool atLights = false;
        /// Outside a race: the player's car stands, or is under way
        enum class Practice { None, Standing, Moving };
        Practice practice = Practice::None;
        /// Pole first; needed only while `wantsGrid`
        std::vector<GridRow> grid{};
        /// Along the lap (m)
        double playerS = 0.0;
        /// Where its music is on the show's clock (s), none while it doesn't sound
        std::optional<double> music{};
        /// It is about to: the show waits a moment for it
        bool musicExpected = false;
    };

    /// Another circuit, which has to last as long
    void setCircuit(const Track* track);
    /// @param round none ends it
    void arm(std::optional<Round> round, std::optional<ShowMarks> marks = std::nullopt);
    void update(const Frame& frame);

    bool playing() const { return clock_.has_value(); }
    /// Nothing while it doesn't play
    const std::optional<ShowClock>& clock() const { return clock_; }
    const std::vector<GridRow>& grid() const { return grid_; }
    /// How many have begun
    int count() const { return count_; }
    /// The grid's show is still to come, and needs the grid
    bool wantsGrid() const { return round_ && !round_->test && !raceSeen_; }
    /// The qualifying's was, the race's wasn't: the grid needs no other showing
    bool gridShowNext() const { return round_ && qualifyingSeen_ && !raceSeen_; }

    /// To the next scene, and from the last to the drive
    void next();
    /// To the last, and from there to the drive
    void skip();
    /// To the drive
    void start();
    /// A key or a button: the next scene, or soon after another press the last. There it starts, unless that
    /// press only just led there
    /// @param now on any clock (s)
    void press(double now);
    /// It moved to another place in its music (on the show's clock), told once
    std::optional<double> takeJump();
    /// It ended, told once: the drive's camera starts anew
    bool takeEnd();

    /// Where the cameras find what they film
    struct Cars {
        struct Car {
            Vector3 at;
            Quaternion turn;
        };
        std::optional<Car> player{};
        std::optional<Vector3> frontWheel{};
        /// By `GridRow::car`; none where it isn't
        std::function<std::optional<Vector3>(std::size_t)> placeOf{};
        double haze = 0.0;
    };
    /// None while it doesn't play, or has nothing to film
    std::optional<ShowView> view(double aspect, const Cars& cars);

private:
    void updateTest(const Frame& frame);
    void begin(ShowKind kind, const Frame& frame);
    void end();
    double stepFor(const Frame& frame);
    std::optional<int> playerPair() const;

    std::optional<ShowView> sceneView(const ShowMoment& moment, double aspect, const Cars& cars);
    std::optional<ShowView> wheel(double local, double length, const Cars& cars) const;
    std::optional<ShowView> wholeGrid(double progress, const Cars& cars) const;
    std::optional<ShowView> pair(int pair, double progress, const Cars& cars) const;
    static std::optional<ShowView> player(double local, ShowSceneId scene, const Cars& cars);
    std::optional<Vector3> placeOf(std::size_t place, const Cars& cars) const;
    Vector3 gridForward() const;

    const Track* track_ = nullptr;
    std::optional<AerialTour> tour_;
    std::optional<Round> round_;
    ShowMarks marks_;
    // Of this round
    bool qualifyingSeen_ = false;
    bool raceSeen_ = false;
    bool testSeen_ = false;
    /// How long a test day's car has moved before its show (s)
    double moved_ = 0.0;
    std::optional<ShowClock> clock_;
    double waited_ = 0.0;
    std::vector<GridRow> grid_;
    int count_ = 0;
    std::optional<double> pressed_;
    std::optional<double> jump_;
    bool ended_ = false;
};

} // namespace lcd
