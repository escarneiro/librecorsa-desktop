#include "app/show_model.hpp"

#include "app/career_pages.hpp"
#include "career/ladder.hpp"
#include "core/jsmath.hpp"
#include "hud/pit_sheets.hpp"
#include "hud/tyre_card.hpp"
#include "sim/track.hpp"

#include <QHash>
#include <QLocale>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

constexpr std::array<const char*, 9> kScenes{"title",    "circuit", "aerial", "tyres", "gridIntro",
                                             "gridPair", "field",   "car",    "ready"};

QString text(std::string_view of) {
    return QString::fromUtf8(of.data(), static_cast<qsizetype>(of.size()));
}

QString counted(int n, const char* one, const char* more) {
    return QString::number(n) + ' ' + QLatin1String(n == 1 ? one : more);
}

/// Without the empty ones
QString joined(const QStringList& parts, const char* between) {
    QStringList some = parts;
    some.removeAll(QString());
    return some.join(QString::fromUtf8(between));
}

QVariantMap item(const QString& words, const char* tone = "", const QString& dot = {}) {
    return {{"text", words}, {"tone", QLatin1String(tone)}, {"dot", dot}};
}

QVariantMap driverMap(const career::ShowDriver& driver) {
    const career::ShownName name = career::ShownName::of(driver);
    QVariantMap out{{"first", text(name.first)},
                    {"last", text(name.last)},
                    {"code", text(driver.code)},
                    {"colour", text(driver.colour)},
                    {"player", driver.player}};
    if (driver.number)
        out["number"] = *driver.number;
    return out;
}

/// From where it blows in the world, one of eight
QString compass(const Vector3& wind) {
    constexpr std::array<const char*, 8> kWays{"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const double degrees = std::atan2(wind.x, wind.z) * 180.0 / std::numbers::pi;
    const auto way = static_cast<std::size_t>(std::lround(std::fmod(degrees + 360.0, 360.0) / 45.0));
    return QLatin1String(kWays[way % kWays.size()]);
}

QString classTitle(const QString& id) {
    static const QHash<QString, QString> kTitles{
        {"f1", "Open-wheel"},   {"gt3", "GT"},          {"hypercar", "Hypercar"}, {"proto", "Proto"},
        {"stock", "Stock Car"}, {"classic", "Classic"}, {"road", "Road"},         {"fs", "Formula Student"}};
    return kTitles.value(id);
}

} // namespace

void ShowModel::setCircuit(Place place) {
    place_ = std::move(place);
    show_.setCircuit(place_.track);
    show_.takeEnd();
    follow();
}

void ShowModel::arm(std::optional<career::ShowContext> of, std::optional<Car> car) {
    context_ = std::move(of);
    car_ = std::move(car);
    show_.arm(context_ ? std::optional(PreRaceShow::Round{context_->series, context_->round, context_->test,
                                                          static_cast<int>(context_->drivers.size())})
                       : std::nullopt);
    // What the scene says may be another now
    shown_ = -1;
    follow();
}

void ShowModel::update(const PreRaceShow::Frame& frame, const Drive& drive) {
    drive_ = drive;
    const bool played = playing();
    show_.update(frame);
    follow();
    if (played || playing())
        emit timeChanged();
}

void ShowModel::next() {
    show_.next();
    follow();
}

void ShowModel::skip() {
    show_.skip();
    follow();
}

void ShowModel::start() {
    show_.start();
    follow();
}

void ShowModel::press(double now) {
    show_.press(now);
    follow();
}

double ShowModel::share() const {
    if (!show_.clock())
        return 0.0;
    return std::min(1.0, show_.clock()->time() / std::max(1.0, show_.clock()->timeline().ready));
}

void ShowModel::follow() {
    const std::optional<ShowMoment> now = show_.clock() ? std::optional(show_.clock()->at()) : std::nullopt;
    const int index = now ? static_cast<int>(now->index) : -1;
    if (index == shown_ && count_ == show_.count() && now.has_value() == !scene_.isEmpty())
        return;
    const auto nameOf = [](const ShowScene& scene) {
        return QString(QLatin1String(kScenes[static_cast<std::size_t>(scene.id)]));
    };
    // Only its words are new
    const bool same = now && shown_ == -1 && count_ == show_.count() && scene_ == nameOf(now->scene);
    shown_ = index;
    count_ = show_.count();
    if (!now && scene_.isEmpty())
        return;
    scene_ = now ? nameOf(now->scene) : QString();
    before_ = now && now->index > 0 ? nameOf(show_.clock()->timeline().scenes[now->index - 1]) : QString();
    const double length = now ? now->scene.end - now->scene.start : 0.0;
    length_ = std::isfinite(length) ? static_cast<int>(std::lround(length * 1000.0)) : 0;
    card_ = now && context_ ? cardOf(*now) : QVariantMap();
    number_ += same ? 0 : 1;
    emit sceneChanged();
}

QVariantMap ShowModel::cardOf(const ShowMoment& moment) const {
    switch (moment.scene.id) {
    case ShowSceneId::Title: {
        const bool test = context_->test;
        return {{"heading", test ? QStringLiteral("Test day") : place_.name},
                {"ribbon", test ? seriesTitle(context_->series) : roundLine()},
                {"subtitle", test ? joined({car_ ? car_->title : QString(), place_.name}, " \u00b7 ")
                                  : joined({place_.layout, placeLine()}, " \u00b7 ")}};
    }
    case ShowSceneId::Circuit:
        return circuitCard();
    case ShowSceneId::Aerial:
        return aerialCard();
    case ShowSceneId::Tyres:
        return tyresCard();
    case ShowSceneId::GridIntro: {
        QVariantList items{item(place_.city.isEmpty() ? place_.name : place_.city)};
        for (const QString& it : terms())
            items.append(item(it));
        return {{"items", items}};
    }
    case ShowSceneId::GridPair:
        return gridCard(moment.scene.pair.value_or(0));
    case ShowSceneId::Field: {
        QVariantList drivers;
        for (const career::ShowDriver& it : context_->field())
            drivers.append(driverMap(it));
        return {{"drivers", drivers}};
    }
    case ShowSceneId::Car:
        return carCard();
    case ShowSceneId::Ready:
        return readyCard();
    }
    return {};
}

QString ShowModel::roundLine() const {
    if (!context_)
        return {};
    return joined({seriesTitle(context_->series),
                   context_->test
                       ? QStringLiteral("Test day")
                       : QStringLiteral("Round %1 of %2").arg(context_->round + 1).arg(context_->rounds)},
                  " \u00b7 ");
}

QStringList ShowModel::terms() const {
    if (context_->test)
        return car_ && car_->aim ? QStringList{"Target " + text(hud::formatLapTime(car_->aim))}
                                 : QStringList();
    return {counted(context_->laps, "lap", "laps"),
            context_->stops > 0 ? counted(context_->stops, "pit stop", "pit stops")
                                : QStringLiteral("No pit stop"),
            context_->qualifying > 0 ? QStringLiteral("%1 min qualifying").arg(context_->qualifying)
                                     : QStringLiteral("Grid set by pace")};
}

QString ShowModel::placeLine() const {
    return joined({place_.city, place_.country}, ", ");
}

QVariantMap ShowModel::circuitCard() const {
    const TrackData& data = place_.track->data();
    const bool miles = drive_.speedUnit == hud::SpeedUnit::Mph;
    int turns = 0;
    double low = data.samples.empty() ? 0.0 : place_.track->samples().front().position.y;
    double high = low;
    for (const TrackSample& it : place_.track->samples()) {
        turns = std::max(turns, it.turn);
        low = std::min(low, it.position.y);
        high = std::max(high, it.position.y);
    }
    QStringList specs{miles ? QString::number(data.length / 1609.344, 'f', 2) + " mi"
                            : QString::number(data.length / 1000.0, 'f', 2) + " km",
                      counted(turns, "turn", "turns")};
    if (const double rise = high - low; rise >= 2.0)
        specs.append(miles ? QString::number(js::round(rise * 3.28084)) + " ft climb"
                           : QString::number(js::round(rise)) + " m climb");
    specs += terms();
    return {{"name", place_.name}, {"place", placeLine()}, {"round", roundLine()}, {"specs", specs}};
}

QVariantMap ShowModel::aerialCard() const {
    const auto degrees = [&](double celsius) {
        return text(hud::formatTemperature(celsius, drive_.temperatureUnit, true));
    };
    const bool wet = drive_.rain > 0.05 || drive_.water > 0.3;
    const double wind = std::hypot(drive_.wind.x, drive_.wind.z) * 3.6;
    const QVariantList items{
        item(joined({weatherTitle(context_->conditions.weather), timeTitle(context_->conditions.time)},
                    " \u00b7 ")),
        item("Air " + degrees(js::round(drive_.air))),
        item("Track " + degrees(js::round(drive_.road))),
        item("Wind " + text(hud::formatSpeed(wind, drive_.speedUnit)) + ' ' +
             QLatin1String(hud::speedUnit(drive_.speedUnit)) + ' ' + compass(drive_.wind)),
        item(QStringLiteral("Humidity %1%").arg(js::round(drive_.humidity))),
        item(wet ? QStringLiteral("Wet track") : QStringLiteral("Dry track"), wet ? "info" : "chalk",
             wet ? QStringLiteral("info") : QStringLiteral("volt"))};
    QVariantList standings;
    if (context_->hasStandings())
        for (std::size_t i = 0; i < context_->standings.size(); ++i) {
            const career::ShowContext::Standing& it = context_->standings[i];
            if (i >= 5 && !it.player)
                continue;
            const career::ShowDriver* known = context_->driver(it.code);
            QVariantMap row = driverMap(
                known != nullptr
                    ? *known
                    : career::ShowDriver{
                          .code = it.code, .first = {}, .last = it.code, .number = {}, .colour = "#8e96aa"});
            row["player"] = it.player;
            row["place"] = it.place;
            row["points"] = counted(it.points, "pt", "pts");
            standings.append(row);
        }
    return {{"name", place_.name}, {"place", placeLine()}, {"items", items}, {"standings", standings}};
}

QVariantMap ShowModel::tyresCard() const {
    const auto tyre = [&](CompoundSlot slot) {
        return QVariantMap{{"compound", text(kCompoundSlotNames[static_cast<std::size_t>(slot)])},
                           {"name", QLatin1String(hud::compoundName(slot))},
                           {"fitted", slot == drive_.compound}};
    };
    using enum CompoundSlot;
    return {{"dry", QVariantList{tyre(Soft), tyre(Medium), tyre(Hard)}},
            {"wet", QVariantList{tyre(Intermediate), tyre(Wet)}}};
}

QVariantMap ShowModel::gridCard(int pair) const {
    const std::vector<PreRaceShow::GridRow>& grid = show_.grid();
    const std::vector<std::vector<std::size_t>> pairs = gridPairs(grid.size());
    QVariantList cards;
    for (const std::size_t place : pairs[static_cast<std::size_t>(pair)]) {
        const PreRaceShow::GridRow& row = grid[place];
        QVariantMap card =
            row.car < context_->drivers.size() ? driverMap(context_->drivers[row.car]) : QVariantMap();
        card["player"] = row.player;
        card["place"] = static_cast<int>(place) + 1;
        if (row.lap)
            card["lap"] = text(hud::formatLapTime(row.lap));
        cards.append(card);
    }
    return {{"cards", cards}};
}

QVariantMap ShowModel::carCard() const {
    if (!car_)
        return {};
    const bool pounds = drive_.speedUnit == hud::SpeedUnit::Mph;
    const auto whole = [](double n) {
        return QLocale(QLocale::English, QLocale::UnitedStates).toString(js::round(n), 'f', 0);
    };
    QStringList specs;
    if (car_->mass > 0.0)
        specs.append(pounds ? whole(js::round(car_->mass) * 2.20462) + " lb" : whole(car_->mass) + " kg");
    if (car_->front > 0.0)
        specs.append(figure(js::round(car_->front * 1000.0) / 10.0, 1) + "% front");
    specs.append(car_->allWheels     ? QStringLiteral("All-wheel drive")
                 : car_->frontWheels ? QStringLiteral("Front-wheel drive")
                                     : QStringLiteral("Rear-wheel drive"));
    if (car_->limiter > 0.0)
        specs.append(whole(car_->limiter) + " rpm limit");
    return {
        {"name", place_.name},
        {"round", roundLine()},
        {"title", car_->title},
        {"sub", joined({classTitle(car_->classId), car_->year > 0 ? QString::number(car_->year) : QString()},
                       " \u00b7 ")},
        {"specs", specs},
        {"target", terms().value(0)}};
}

QVariantMap ShowModel::readyCard() const {
    const ShowKind kind = show_.clock()->timeline().kind;
    QVariantList items{item(roundLine())};
    if (kind == ShowKind::Qualifying)
        items.append(item(QStringLiteral("%1 min qualifying").arg(context_->qualifying)));
    else
        for (const QString& it : terms().first(std::min<qsizetype>(2, terms().size())))
            items.append(item(it));
    if (!drive_.oneTyre)
        items.append(item(QLatin1String(hud::compoundName(drive_.compound)), "chalk",
                          text(kCompoundSlotNames[static_cast<std::size_t>(drive_.compound)])));
    return {{"name", place_.name},
            {"items", items},
            {"button", kind == ShowKind::Qualifying ? QStringLiteral("Start qualifying")
                       : kind == ShowKind::Test     ? QStringLiteral("Go")
                                                    : QStringLiteral("Start race")}};
}

} // namespace lcd
