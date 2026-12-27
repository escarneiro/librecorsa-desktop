#include "app/race_drivers.hpp"

#include "content/player_settings.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/race.hpp"

namespace lcd {

RaceDrivers RaceDrivers::of(const PlayerSettings& settings, std::size_t cars) {
    RaceDrivers out{raceCodes(cars > 0 ? cars - 1 : 0, settings.driverCode), settings.driverColour};
    out.codes.push_back(settings.driverCode);
    return out;
}

QString RaceDrivers::code(std::size_t car) const {
    return car < codes.size() ? QString::fromStdString(codes[car]) : QString();
}

QString RaceDrivers::colour(std::size_t car) const {
    if (isPlayer(car))
        return QString::fromStdString(playerColour);
    return QStringLiteral("#%1").arg(driverProfiles()[car % driverProfiles().size()].colour, 6, 16,
                                     QLatin1Char('0'));
}

QVariantMap RaceDrivers::driver(std::size_t car) const {
    return {{"code", code(car)}, {"colour", colour(car)}, {"player", isPlayer(car)}};
}

} // namespace lcd
