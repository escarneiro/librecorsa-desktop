#include "app/race_drivers.hpp"

#include "content/player_settings.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/race.hpp"

namespace lcd {

RaceDrivers RaceDrivers::of(const PlayerSettings& settings, std::size_t cars) {
    RaceDrivers out{.codes = raceCodes(cars > 0 ? cars - 1 : 0, settings.driverCode),
                    .playerColour = settings.driverColour};
    out.codes.push_back(settings.driverCode);
    return out;
}

RaceDrivers RaceDrivers::of(const PlayerSettings& settings, std::span<const DriverProfile> others) {
    RaceDrivers out{.codes = {}, .playerColour = settings.driverColour};
    for (const DriverProfile& driver : others) {
        out.codes.push_back(driver.code);
        out.colours.push_back(driver.colour);
    }
    out.codes.push_back(settings.driverCode);
    return out;
}

QString RaceDrivers::code(std::size_t car) const {
    return car < codes.size() ? QString::fromStdString(codes[car]) : QString();
}

QString RaceDrivers::colour(std::size_t car) const {
    if (isPlayer(car))
        return QString::fromStdString(playerColour);
    const std::uint32_t colour =
        car < colours.size() ? colours[car] : driverProfiles()[car % driverProfiles().size()].colour;
    return QStringLiteral("#%1").arg(colour, 6, 16, QLatin1Char('0'));
}

QVariantMap RaceDrivers::driver(std::size_t car) const {
    QVariantMap out{{"code", code(car)},       {"colour", colour(car)},
                    {"player", isPlayer(car)}, {"computer", car < computers.size() && computers[car]},
                    {"first", QString()},      {"last", code(car)}};
    if (car >= named.size())
        return out;
    const career::ShownName name = career::ShownName::of(named[car]);
    out["first"] = QString::fromStdString(name.first);
    out["last"] = QString::fromStdString(name.last);
    if (named[car].number)
        out["number"] = *named[car].number;
    return out;
}

} // namespace lcd
