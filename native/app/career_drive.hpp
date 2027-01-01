#pragma once

#include "career/career.hpp"
#include "career/driven_round.hpp"
#include "career/round_tally.hpp"
#include "career/show_context.hpp"

#include <QVariantMap>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

class CareerModel;
struct PlayerSettings;

/// A career's round, or a test day for it, while it is driven (the web's `useCareerDrive.ts`): on what terms,
/// and what of it goes into the career. The drive itself is `SceneControls`'
class CareerDrive {
public:
    enum class Mode { Race, Test };
    /// By the career's own names
    struct Place {
        std::string car;
        std::string circuit;
    };
    /// Where that would be; none when there is nothing to drive
    static std::optional<Place> placeOf(const career::Career& career, Mode mode);

    /// @param careers has to live as long
    /// @param id of one that `placeOf` has a place for
    CareerDrive(CareerModel& careers, std::string id, Mode mode, const PlayerSettings& player);

    bool races() const { return mode_ == Mode::Race; }
    const std::optional<career::RacePlan>& plan() const { return plan_; }
    /// The rivals of the round
    const std::vector<DriverProfile>& drivers() const { return drivers_; }
    RaceSetup setup(const PlayerSettings& own, std::string_view carClass) const;
    /// The player's settings with the round's weather and time over them; a test day's is dry
    PlayerSettings day(PlayerSettings own) const;
    /// What the show before it tells
    const career::ShowContext& show() const { return show_; }
    /// A test day's lap to beat (ms), once it is known
    std::optional<double> aim() const { return test_.lap; }

    /// The round is under way, and kept as such
    void begin(std::string_view realism);
    /// Its race has begun again: a mulligan
    /// @returns whether there was one, and the round had no result yet
    bool restart();
    bool canRestart() const;
    int mulligansLeft() const;

    /// Each frame of the round, qualifying too
    /// @param race none before it
    /// @param codes as `career::viewOf`'s
    void see(const std::shared_ptr<const RaceState>& race, std::span<const std::string> codes,
             std::string_view realism);
    /// The player goes. A race that is over for it counts as it stands, and an unfinished one has to be
    /// settled
    void leave(const RaceState* race, std::span<const std::string> codes);
    bool recorded() const { return recorded_; }

    // A test day's

    /// A lap was driven (ms)
    /// @param own whole, clean and by the player
    void lap(double time, bool own);
    /// How long a lap at full pace takes (ms): the aim comes from it
    void usualLap(double time);

    /// For the pause menu, while the round is raced: {title, standing, badge, rows: [{label, value, warns}],
    /// aims:
    /// [{name, badge, line}]}, a badge being {text, tone}; empty otherwise
    QVariantMap panel(const RaceState* race, std::span<const std::string> codes) const;
    /// How far a test day has the others' skill: {text, tone, solid}; empty where they don't follow the
    /// player
    QVariantMap calibration() const;
    std::optional<career::Championship> championship(const RaceState& race,
                                                     std::span<const std::string> codes) const;

private:
    struct Test {
        std::string track;
        std::string car;
        /// The one to beat (ms), maybe an earlier test day's; what it was worked out from only in this drive
        std::optional<double> lap{};
        std::optional<career::TestAim> aim{};
    };
    career::Career* career() const;
    void record(const RaceState& race, std::span<const std::string> codes);
    void follow();

    CareerModel& careers_;
    std::string id_;
    Mode mode_;
    std::optional<career::RacePlan> plan_;
    std::vector<DriverProfile> drivers_;
    career::Conditions conditions_{};
    career::ShowContext show_;
    /// Before the round
    career::Season before_;
    Test test_;
    career::RoundTally tally_;
    std::shared_ptr<const RaceState> seen_;
    int realism_ = 0;
    bool recorded_ = false;
};

} // namespace lcd
