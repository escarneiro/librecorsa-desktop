#pragma once

#include <QString>
#include <QVariantMap>

#include <cstddef>
#include <string>
#include <vector>

namespace lcd {

struct PlayerSettings;

/// Who drives in a race, as the screens name them: a code of three letters and a colour, by
/// `RaceState::Standing::car`
struct RaceDrivers {
    /// The computer's drivers, then the player
    std::vector<std::string> codes;
    std::string playerColour;

    /// @param cars with the player's
    static RaceDrivers of(const PlayerSettings& settings, std::size_t cars);

    bool isPlayer(std::size_t car) const { return car + 1 == codes.size(); }
    QString code(std::size_t car) const;
    /// "#rrggbb"
    QString colour(std::size_t car) const;
    /// {code, colour, player}
    QVariantMap driver(std::size_t car) const;

    bool operator==(const RaceDrivers&) const = default;
};

} // namespace lcd
