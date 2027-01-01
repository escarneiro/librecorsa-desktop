#pragma once

#include "sim/computer_drivers.hpp"
#include "sim/race.hpp"
#include "sim/room_computers.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// The computer's cars out on the circuit with the player, each with a driver. Without a race between them
/// they lap at their own pace, rolling from the start, and pass, give room and go round each other and the
/// player as in one. The player feels the air behind them, and their touch.
class Traffic {
public:
    struct Wish {
        /// Their models, which the cars take in turn
        std::vector<CarData> kinds{};
        std::size_t cars = 0;
        /// Who drives them, in turn; the regulars where nobody is named
        std::vector<DriverProfile> drivers{};
        double skill = kUsualSkill;
        /// They start in a bunch before the player, as fast as it is and so far from each other (m);
        /// otherwise all round the lap
        std::optional<double> apart{};
    };
    /// They wait for `start`. None on a hill climb, where nobody laps
    /// @param edges the player's car's
    Traffic(const Wish& wish, const Track& track, Ground* ground, const Walls* walls,
            std::shared_ptr<const AutopilotEdges> edges);

    /// From the player's car on, each on its line and as new
    /// @param player has to live as long as this, or until the next start
    /// @param seed the same one makes the same drive
    void start(DrivenCar& player, std::uint32_t seed, DamageLevel damage);
    /// From the grid, all of them and the player's car, in a race. As new, the player's car too
    /// @param seed the same one makes the same grid. The lights are never the same twice
    /// @param qualified as `Race::start`'s
    void startRace(DrivenCar& player, std::uint32_t seed, const RaceSetup& setup,
                   const std::optional<Qualified>& qualified = {});
    /// The drivers of a room's race instead, on the grid with the player's car, which stands there already
    void startRoom(DrivenCar& player, const CarData& car, const RoomComputers::Start& start);
    /// None outside such a race
    const RoomComputers* room() const { return room_ ? &*room_ : nullptr; }
    /// Instead of `drive`, there
    void driveRoom(double seconds, const RoomComputers::Now& now, std::span<const OnlineCar> others,
                   double since, std::optional<double> wall = {});
    /// Nobody drives any more
    void leaveRoom();
    /// For all of them
    void setRealism(const Realism& realism);
    /// The race, if they are in one
    Race* race() { return race_ ? &*race_ : nullptr; }
    /// The player's, for the others' touch to break. Has to live as long
    void setPlayerDamage(CarDamage& damage) { field_.playerDamage = &damage; }
    /// After the player's own step, in the weather that its car has
    /// @param wall what a barrier broke on the player's car in it (`PitCrew::wallBroke`)
    void drive(double seconds, std::optional<double> wall = {});
    /// Everybody back to an earlier moment: `Race::goBack`, in one. The player's car is there already
    void goBack(double seconds, std::span<const std::optional<DriverField::Before>> cars);
    /// What their touch did to the player's car in the last step
    std::span<const CarDamage::Hit> playerHits() const { return field_.playerHits(); }

    /// What happened on the road in it, a contact of the player's car as well
    std::span<const Incident> incidents() const { return field_.incidents(); }

    /// In the order of the cars. Those that the marshals took away stay in it (`ComputerDriver::removed`)
    const std::vector<std::unique_ptr<ComputerDriver>>& drivers() const { return field_.drivers(); }

private:
    const Track& track_;
    Ground* const ground_;
    const Walls* const walls_;
    const std::shared_ptr<const AutopilotEdges> edges_;
    std::vector<std::unique_ptr<DrivenCar>> cars_;
    DriverField field_;
    std::optional<double> apart_;
    /// None before the start
    DrivenCar* player_ = nullptr;
    std::optional<Race> race_;
    std::optional<RoomComputers> room_;
};

} // namespace lcd
