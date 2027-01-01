#include "app/career_pages.hpp"

#include "app/browser_model.hpp"
#include "career/career_view.hpp"
#include "career/objectives.hpp"
#include "content/game_content.hpp"
#include "hud/hud_format.hpp"
#include "sim/lap_recording.hpp"

#include <QLocale>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace lcd {

using namespace career;

QString figure(double n, int most) {
    static const QLocale kWords(QLocale::English, QLocale::UnitedStates);
    QString out = kWords.toString(n, 'f', most);
    if (out.contains('.')) {
        while (out.endsWith('0'))
            out.chop(1);
        if (out.endsWith('.'))
            out.chop(1);
    }
    return out;
}

namespace {

QString text(std::string_view from) {
    return QString::fromUtf8(from.data(), static_cast<qsizetype>(from.size()));
}

template <typename E> std::size_t at(E value) {
    return static_cast<std::size_t>(value);
}

/// "12,450": whole thousands are set apart, as the web's English does
QString whole(double n) {
    static const QLocale kWords(QLocale::English, QLocale::UnitedStates);
    return kWords.toString(n, 'f', 0);
}

/// "1 lap", "3 laps"
QString counted(double n, const char* one, const char* more) {
    return whole(n) + ' ' + QString::fromLatin1(n == 1.0 ? one : more);
}

QString kilometres(double metres, int decimals = 2) {
    return QString::number(metres / 1000.0, 'f', decimals) + " km";
}

QVariantMap badge(const QString& words, const char* tone, const char* icon = "") {
    return {{"text", words}, {"tone", QString::fromLatin1(tone)}, {"icon", QString::fromLatin1(icon)}};
}

QVariantMap tile(const char* label, const QString& value, const QString& sub = {}) {
    return {{"label", QString::fromLatin1(label)}, {"value", value}, {"sub", sub}};
}

QVariantMap option(std::string_view id, const QString& label) {
    return {{"id", text(id)}, {"label", label}};
}

constexpr std::array<const char*, 4> kDisciplines{"Road racing", "Historic racing", "Formula", "Sports Car"};
constexpr std::array<const char*, 4> kLengths{"Short", "Medium", "Long", "Full"};
constexpr std::array<const char*, 4> kAiLevels{"Low", "Medium", "High", "Expert"};
constexpr std::array<const char*, 3> kDamages{"Off", "Reduced", "Full"};
constexpr std::array<std::string_view, 3> kDamageIds{"off", "reduced", "full"};
constexpr std::array<const char*, 5> kParts{"AI", "Race length", "Damage", "Clean driving", "Realism"};
constexpr std::array<int, 4> kQualifying{0, 5, 10, 15};

QString disciplineName(Discipline discipline) {
    return QString::fromLatin1(kDisciplines.at(at(discipline)));
}

QString familyName(std::string_view family) {
    static const std::map<std::string_view, const char*> kNames{
        {"clubCup", "Club Cup"},
        {"coupeCup", "Coupé Cup"},
        {"touringCup", "Touring Cup"},
        {"classicGt", "Classic GT"},
        {"protoCup", "Prototype Cup"},
        {"gt3", "GT3"},
        {"endurance", "Endurance Prototypes"},
        {"grandPrix", "Grand Prix"},
        {"procar", "Procar Series"},
        {"group4", "Group 4 Classic"},
        {"canAm", "Can-Am Legends"},
        {"stockCup", "Stock Cup"},
        {"formulaStudent", "Formula Student"},
        {"formulaClassic", "Formula Classic"},
        {"formula25", "Formula 25"},
        {"formula26", "Formula 26"},
        {"gt4Cup", "GT4 Cup"},
        {"protoSprint", "Prototype Sprint"},
        {"gtChallenge", "GT Challenge"},
        {"gte", "GTE"},
        {"lmp2", "LMP2"},
        {"gt1Legends", "GT1 Legends"},
        {"hypercar", "Hypercar"},
    };
    const auto found = kNames.find(family);
    return found != kNames.end() ? QString::fromUtf8(found->second) : text(family);
}

QString regionName(std::string_view region) {
    return region == "americas" ? QStringLiteral("Americas")
           : region == "europe" ? QStringLiteral("Europe")
           : region.empty()     ? QString()
                                : QStringLiteral("Asia-Pacific");
}

QString seriesTitle(const Series& series) {
    const QString family = familyName(series.family);
    return series.region.empty() ? family : family + ' ' + regionName(series.region);
}

} // namespace

QString seriesTitle(const std::string& id) {
    const Series* series = seriesOf(id);
    return series != nullptr ? seriesTitle(*series) : text(id);
}

namespace {

/// "A", "A or B", "A, B or C"
QString either(const QStringList& names) {
    if (names.size() < 2)
        return names.value(0);
    return names.first(names.size() - 1).join(", ") + " or " + names.back();
}

QString either(const SeriesList& list) {
    QStringList names;
    for (const Series* s : list)
        names.append(seriesTitle(*s));
    return either(names);
}

} // namespace

QString weatherTitle(WeatherKind kind) {
    constexpr std::array<const char*, 6> kNames{"Clear",      "Overcast", "Light rain",
                                                "Heavy rain", "Drying",   "Dynamic"};
    return QString::fromLatin1(kNames.at(at(kind)));
}

namespace {

const char* weatherIcon(WeatherKind kind) {
    constexpr std::array<const char*, 6> kIcons{"weatherClear", "weatherCloud",  "weatherDrizzle",
                                                "weatherRain",  "weatherDrying", "weatherStorm"};
    return kIcons.at(at(kind));
}

} // namespace

QString timeTitle(std::string_view time) {
    QString out = text(time).replace('_', ' ');
    if (!out.isEmpty())
        out[0] = out[0].toUpper();
    return out;
}

namespace {

/// `gap` points inside or outside the places that are promoted; "" before the first round
QString gapText(bool inside, std::optional<int> gap, int places) {
    if (!gap)
        return {};
    if (*gap == 0)
        return QStringLiteral("Level with P%1 on points").arg(places);
    return inside ? QStringLiteral("+%1 pts inside the cut").arg(*gap)
                  : QStringLiteral("%1 pts behind P%2").arg(*gap).arg(places);
}

QString attemptText(int attempt) {
    return QStringLiteral("Attempt %1 of %2").arg(attempt).arg(kMostAttempts);
}

QString mulliganText(int allowed) {
    const double bonus = mulliganBonus(allowed);
    return bonus > 0.0 ? QStringLiteral("+%1 pts bonus").arg(whole(bonus)) : QStringLiteral("No bonus");
}

const char* objectiveIcon(Objective::Kind kind) {
    constexpr std::array<const char*, 8> kIcons{"grid",        "lapTimes",  "podium", "racingLine",
                                                "trackLimits", "chequered", "drive",  "lapTimes"};
    return kIcons.at(at(kind));
}

/// @param before the season as it stood a round ago, to say what this round changed
QVariantMap objectiveRow(const Objective& objective, const Season& season, const Season* before = nullptr) {
    const ObjectiveProgress now = progressOf(objective, season);
    const ObjectiveProgress was = before != nullptr ? progressOf(objective, *before) : now;
    const bool justDone = now.done && !was.done;
    const bool justFailed = now.failed && !was.failed;
    QVariantMap out{{"title", objectiveTitle(objective)}, {"done", now.done}, {"share", -1.0}};
    out["change"] = QString::fromLatin1(justDone ? "done" : justFailed ? "failed" : "");
    out["badge"] =
        now.done
            ? badge(justDone ? QStringLiteral("Done this round") : QStringLiteral("Done"), "good", "success")
        : now.failed ? badge(justFailed ? QStringLiteral("Missed this round") : QStringLiteral("Missed"),
                             "bad", "error")
        : now.onPace ? badge(QStringLiteral("On pace"), "info", "check")
                     : badge(QStringLiteral("Open"), "neutral");
    out["tone"] = QString::fromLatin1(now.done     ? "good"
                                      : now.failed ? "bad"
                                      : now.onPace ? "info"
                                                   : "neutral");
    if (!now.value)
        return out;
    const double value = *now.value;
    const double target = objective.target;
    const double cars = season.race.grid;
    switch (objective.kind) {
    case Objective::Kind::PoleThreat:
    case Objective::Kind::PodiumThreat:
        out["detail"] = "Best P" + figure(value, 1);
        out["share"] =
            now.done ? 1.0 : std::max(0.1, (cars - value + 1.0) / std::max(1.0, cars - target + 1.0));
        break;
    case Objective::Kind::QualifyPro:
    case Objective::Kind::Consistent:
        out["detail"] = "Avg P" + figure(value, 1);
        out["share"] = value <= target ? 1.0 : std::max(0.1, target / value);
        break;
    case Objective::Kind::PutInTheWork:
        out["detail"] = figure(value, 1) + '%';
        out["share"] = std::min(1.0, value / std::max(1.0, target));
        break;
    default:
        out["detail"] = figure(value, 1) + " / " + figure(target, 1);
        out["share"] = std::min(1.0, value / std::max(1.0, target));
        break;
    }
    return out;
}

/// What a race would be multiplied by, beside its settings
QString multiplierText(const Season& season) {
    const MultiplierView view = multiplierOf(season);
    const QString base = figure(view.base, 1) + QStringLiteral("× score");
    return view.upTo > 0.0 ? base + ", up to +" + figure(view.upTo, 1) : base;
}

QVariantMap outcomeBadge(SeasonEnd::Outcome outcome) {
    switch (outcome) {
    case SeasonEnd::Outcome::Promoted:
        return badge(QStringLiteral("Promoted"), "good", "success");
    case SeasonEnd::Outcome::Complete:
        return badge(QStringLiteral("Career complete"), "best", "challenge");
    case SeasonEnd::Outcome::Retry:
        return badge(QStringLiteral("Retry season"), "warn", "restart");
    case SeasonEnd::Outcome::Over:
        break;
    }
    return badge(QStringLiteral("Career over"), "bad", "error");
}

QVariantList scoreLines(const SeasonScore& score, bool all) {
    QVariantList out;
    const auto line = [&](const char* label, double value) {
        out.append(QVariantMap{
            {"label", QString::fromLatin1(label)}, {"value", whole(value)}, {"lit", value > 0.0}});
    };
    line("Race scores", score.races);
    line("Championship place", score.championship);
    line("Championship points", score.points);
    line("Bonus objectives", score.objectives);
    if (all || score.firstClear > 0.0)
        line("First-attempt promotion", score.firstClear);
    line("Mulligan bonus", score.mulligans);
    return out;
}

/// The player's own season of a race before it, for a round's debrief
RaceSettings plainRace(const RoundResult& round) {
    RaceSettings out;
    out.grid = std::max(static_cast<int>(round.lines.size()), round.grid);
    return out;
}

} // namespace

QString objectiveTitle(const Objective& objective) {
    const QString target = figure(objective.target, 1);
    switch (objective.kind) {
    case Objective::Kind::PoleThreat:
        return QStringLiteral("Qualify P%1 or better").arg(target);
    case Objective::Kind::QualifyPro:
        return QStringLiteral("Average qualifying P%1 or better").arg(target);
    case Objective::Kind::PodiumThreat:
        return QStringLiteral("Finish P%1 or better").arg(target);
    case Objective::Kind::Consistent:
        return QStringLiteral("Average finish P%1 or better").arg(target);
    case Objective::Kind::CleanRacer:
        return "Finish " + counted(objective.target, "clean race", "clean races");
    case Objective::Kind::LeadTheCharge:
        return "Lead " + counted(objective.target, "lap", "laps");
    case Objective::Kind::PutInTheWork:
        return QStringLiteral("Complete %1% of race laps").arg(target);
    case Objective::Kind::FastestLap:
        return QStringLiteral("Set the fastest lap");
    }
    return {};
}

QVariantMap CareerPages::car(const std::string& id) const {
    const std::optional<std::string> own = here_.car(id);
    const CarFacts* facts = carFacts(id);
    const ContentCar* listed = own && content_ != nullptr ? content_->car(*own) : nullptr;
    // One of another version's save has only its id
    return {{"id", text(id)},
            {"title", facts != nullptr ? text(facts->title) : text(id)},
            {"picture", listed != nullptr ? carPicture(*listed, nullptr) : QString()},
            {"missing", !own}};
}

QVariantMap CareerPages::circuit(const std::string& id) const {
    const CircuitFacts* facts = circuitFacts(id);
    if (facts == nullptr)
        return {{"id", text(id)}, {"name", text(id)}, {"missing", true}};
    const bool layout =
        !facts->layout.empty() && text(facts->layout).compare(text(facts->name), Qt::CaseInsensitive) != 0;
    QVariantMap out{{"id", text(id)},
                    {"name", text(facts->name)},
                    {"layout", layout ? text(facts->layout) : QString()},
                    {"country", text(facts->country)},
                    {"length", kilometres(facts->length)},
                    {"missing", !here_.circuit(id)}};
    if (facts->outline)
        out["outline"] = QVariantMap{
            {"w", facts->outline->width}, {"h", facts->outline->height}, {"d", text(facts->outline->path)}};
    return out;
}

QVariantMap CareerPages::driver(const Career& career, const std::string& who) const {
    if (who == kMe)
        return {{"name", QStringLiteral("You")}, {"code", text(code_)}, {"me", true}};
    const Rival* rival = career.rival(who);
    if (rival == nullptr)
        return {{"name", text(who)}, {"code", text(who).left(3).toUpper()}, {"me", false}};
    return {{"name", text(rival->first) + ' ' + text(rival->last)},
            {"code", text(rival->codeAgainst(code_))},
            {"colour", text(rival->color)},
            {"number", rival->number},
            {"me", false}};
}

QVariantMap CareerPages::table(const Career& career, const std::vector<Standing>& now,
                               const std::vector<Standing>* before, const RoundResult* round,
                               int promoted) const {
    const auto raced = [](const std::vector<Standing>& list) {
        return std::ranges::any_of(list, [](const Standing& s) { return s.starts > 0; });
    };
    // Before the first round nobody has a place to move from
    const bool moves = before != nullptr && raced(*before);
    const bool ranked = raced(now);
    QVariantList rows;
    for (std::size_t i = 0; i < now.size(); i++) {
        const Standing& s = now[i];
        const int place = static_cast<int>(i) + 1;
        QVariantMap row = driver(career, s.who);
        row["place"] = place;
        row["unranked"] = !ranked;
        row["points"] = whole(s.points);
        row["wins"] = s.wins;
        row["podiums"] = s.podiums;
        if (moves) {
            const int was = placeOf(*before, s.who);
            row["move"] = was > 0 ? was - place : 0;
        }
        if (round != nullptr) {
            const auto line =
                std::ranges::find_if(round->lines, [&](const RoundLine& l) { return l.who == s.who; });
            row["round"] = line != round->lines.end() ? line->points : 0;
        }
        rows.append(row);
    }
    return {{"rows", rows},
            {"moves", moves},
            {"rounds", round != nullptr && !round->lines.empty()},
            {"cut", ranked && promoted < std::ssize(now) ? promoted : 0},
            {"cutText", QStringLiteral("Promotion cut · Top %1").arg(promoted)}};
}

QVariantMap CareerPages::place(const std::optional<std::pair<std::string, std::string>>& carAndTrack) const {
    if (!carAndTrack)
        return {};
    const auto& [carId, trackId] = *carAndTrack;
    const QVariantMap by = car(carId);
    const QVariantMap where = circuit(trackId);
    return {{"car", text(here_.car(carId).value_or(""))},
            {"circuit", text(here_.circuit(trackId).value_or(""))},
            {"words", by["title"].toString() + QStringLiteral(" · ") + where["name"].toString()},
            {"missing", by["missing"].toBool() || where["missing"].toBool()}};
}

QVariantMap CareerPages::seriesTile(const Series& series) const {
    // Of its cars, one that is here
    std::string shown = series.cars.front();
    bool here = false;
    for (const std::string& id : series.cars)
        if (!here && here_.car(id)) {
            shown = id;
            here = true;
        }
    return {
        {"id", text(series.id)},
        {"title", seriesTitle(series)},
        {"region", regionName(series.region)},
        {"places", QStringLiteral("Top %1").arg(series.promoteTop)},
        {"cars", counted(series.grid, "car", "cars")},
        {"tier", QStringLiteral("Tier %1").arg(series.tier + 1)},
        {"car", car(shown)},
        {"missing", !here},
        {"outline", circuit(series.calendar.front())["outline"]},
        {"meta", counted(static_cast<double>(series.calendar.size()), "circuit", "circuits") +
                     QStringLiteral(" · Top %1 promote · %2 cars").arg(series.promoteTop).arg(series.grid)}};
}

QVariantList CareerPages::starts(Discipline discipline) const {
    QVariantList out;
    for (const Series* series : startingSeries(discipline, wholeContent())) {
        QVariantMap tile = seriesTile(*series);
        QStringList names;
        for (std::size_t i = 0; i < std::min<std::size_t>(4, series->calendar.size()); i++) {
            const QString name = circuit(series->calendar[i])["name"].toString();
            if (!names.contains(name))
                names.append(name);
        }
        tile["meta"] = names.first(std::min<qsizetype>(3, names.size())).join(", ") + QStringLiteral(" · ") +
                       counted(static_cast<double>(series->calendar.size()), "circuit", "circuits");
        out.append(tile);
    }
    return out;
}

QVariantMap CareerPages::hub(const CareerSave& save) const {
    QVariantList active;
    QVariantList past;
    for (const Career& c : save.careers) {
        const Progress p = progressOf(c);
        const QString title = p.series != nullptr ? seriesTitle(*p.series) : disciplineName(c.discipline);
        QVariantMap card{{"id", text(c.id)},
                         {"title", title},
                         {"discipline", disciplineName(c.discipline)},
                         {"score", whole(c.score)}};
        if (c.status == Career::Status::Active) {
            const QString season = QStringLiteral("Season %1 · ").arg(p.season);
            card["line"] =
                p.phase == Progress::Phase::BeforeSeason ? season + "Pre-season"
                : p.phase == Progress::Phase::Choosing
                    ? season + "Choose next series"
                    : season +
                          QStringLiteral("Round %1 of %2").arg(std::min(p.rounds, p.raced + 1)).arg(p.rounds);
            const bool racing = p.phase == Progress::Phase::Racing || p.phase == Progress::Phase::SeasonDone;
            card["share"] = racing && p.rounds > 0 ? static_cast<double>(p.raced) / p.rounds : -1.0;
            card["progress"] = QStringLiteral("%1 of %2 rounds raced").arg(p.raced).arg(p.rounds);
            card["car"] = car(c.season             ? c.season->settings.car
                              : !c.history.empty() ? c.history.back().car
                                                   : std::string());
            active.append(card);
            continue;
        }
        // The whole way, not the series it ended in
        card["title"] = disciplineName(c.discipline);
        const bool complete = c.status == Career::Status::Complete;
        card["badge"] = complete ? badge(QStringLiteral("Complete"), "best", "challenge")
                                 : badge(QStringLiteral("Career over"), "bad", "error");
        card["line"] = "Last raced " + title + QStringLiteral(" · ") +
                       counted(static_cast<double>(c.history.size()), "season", "seasons");
        QVariantList seasons;
        for (std::size_t i = 0; i < c.history.size(); i++) {
            const SeasonRecord& record = c.history[i];
            seasons.append(QVariantMap{{"tag", QStringLiteral("S%1").arg(i + 1)},
                                       {"place", record.place},
                                       {"title", seriesTitle(record.series)},
                                       {"outcome", outcomeBadge(outcomeOf(record))["text"]},
                                       {"score", whole(record.score)}});
        }
        card["seasons"] = seasons;
        const std::optional<Place> last = lastPlaceOf(c);
        card["last"] = place(last ? std::optional(std::pair(last->car, last->track)) : std::nullopt);
        past.append(card);
    }
    QVariantList disciplines;
    for (std::size_t i = 0; i < kDisciplineNames.size(); i++) {
        const auto discipline = static_cast<Discipline>(i);
        const std::optional<career::Outline> outline = outlineOf(discipline, wholeContent());
        if (!outline)
            continue;
        // Several regions of one series read as the series once
        QStringList families;
        std::set<std::string> regions;
        for (const Series* s : outline->starts) {
            if (!families.contains(familyName(s->family)))
                families.append(familyName(s->family));
            if (!s->region.empty())
                regions.insert(s->region);
        }
        disciplines.append(QVariantMap{
            {"id", static_cast<int>(i)},
            {"title", disciplineName(discipline)},
            {"starts", regions.size() > 1
                           ? either(families) + QStringLiteral(" (%1 regions)").arg(regions.size())
                           : either(outline->starts)},
            {"tops", either(outline->top)},
            {"steps", counted(outline->steps, "championship", "championships") + " to the top"},
            {"first", seriesTile(*outline->starts.front())["car"]},
            {"last", seriesTile(*outline->top.front())["car"]}});
    }
    return {{"active", active}, {"disciplines", disciplines}, {"past", past}};
}

QVariantMap CareerPages::raceFields(const Season& season) const {
    const Series& series = *seriesOf(season.series);
    const RaceSettings& race = season.race;
    const auto options = [](const auto& ids, const auto& labels) {
        QVariantList out;
        for (std::size_t i = 0; i < ids.size(); i++)
            out.append(option(ids.at(i), QString::fromLatin1(labels.at(i))));
        return out;
    };
    QVariantList ai{option("adaptive", QStringLiteral("Adaptive"))};
    ai.append(options(kLevelNames, kAiLevels));
    QVariantList qualifying;
    for (const int minutes : kQualifying)
        qualifying.append(option(std::to_string(minutes), minutes == 0
                                                              ? QStringLiteral("Off")
                                                              : QStringLiteral("%1 min").arg(minutes)));
    // An objective about the grid can't be met without it
    const bool wanted = std::ranges::any_of(season.objectives, [&](const Objective& o) {
        const ObjectiveProgress p = progressOf(o, season);
        return (o.kind == Objective::Kind::PoleThreat || o.kind == Objective::Kind::QualifyPro) && !p.done &&
               !p.failed;
    });
    const int stops = series.stops.at(at(race.length));
    QString rivals = QStringLiteral("AI field");
    if (!race.following || !season.started || season.secondScoring)
        rivals += QStringLiteral(" · skill %1").arg(fieldSkill(series.skill, race, season.followingSkill));
    return {{"length", text(kLengthNames.at(at(race.length)))},
            {"lengths", options(kLengthNames, kLengths)},
            {"stops", stops > 0
                          ? counted(stops, "mandatory pit stop", "mandatory pit stops") + " at this length."
                          : QString()},
            {"rivals", rivals},
            {"ai", race.following ? QStringLiteral("adaptive") : text(kLevelNames.at(at(race.level)))},
            {"ais", ai},
            {"damage", text(kDamageIds.at(at(race.damage)))},
            {"damages", options(kDamageIds, kDamages)},
            {"grid", race.grid},
            {"mostGrid", std::min(12, series.grid)},
            {"started", season.started},
            {"qualifying", QString::number(race.qualifying)},
            {"qualifyings", qualifying},
            {"qualifyingHint",
             race.qualifying == 0 && wanted
                 ? QStringLiteral("Qualifying is off; enable it to complete qualifying objectives.")
                 : QString()},
            {"multiplier", multiplierText(season)}};
}

QVariantMap CareerPages::testDay(const Season& season) const {
    const std::optional<TestPlace> where = testPlace(season);
    if (!where)
        return {};
    QVariantMap out{{"title", "Test day · " + circuit(where->track)["name"].toString()}};
    const std::optional<Calibration> known = calibrationOf(season);
    if (known && known->following && (!season.started || season.secondScoring)) {
        out["known"] = known->known == Known::Yes ? badge(QStringLiteral("Calibrated"), "good", "success")
                       : known->known == Known::Almost
                           ? badge(QStringLiteral("Calibrating"), "info", "time")
                           : badge(QStringLiteral("Not calibrated"), "neutral", "time");
    }
    const TestDay* day = testOf(season, where->track, season.settings.car);
    if (day == nullptr)
        return out;
    const auto lap = [](std::optional<double> ms, const char* none) {
        return ms ? QString::fromStdString(hud::formatLapTime(ms)) : QString::fromLatin1(none);
    };
    out["figures"] =
        QVariantList{tile("Laps", whole(day->laps)), tile("Best lap", lap(day->best, "None yet")),
                     tile("Target", lap(day->aim, "None"))};
    if (day->best && day->aim) {
        const double gap = *day->best - *day->aim;
        const QString by = QString::number(std::abs(gap) / 1000.0, 'f', 3);
        out["gap"] = gap <= 0.0 ? badge(by + " s under target", "good", "success")
                                : badge(by + " s off target", "warn", "lapTimes");
    }
    return out;
}

QVariantMap CareerPages::missing(const Career& career) const {
    const std::optional<Missing> what = missingFor(career, here_);
    if (!what)
        return {};
    QStringList names;
    if (!what->car.empty())
        names.append(car(what->car)["title"].toString());
    if (!what->circuit.empty())
        names.append(circuit(what->circuit)["name"].toString());
    const Season& season = *career.season;
    const Series& series = *seriesOf(season.series);
    const bool another =
        !season.started && !what->car.empty() &&
        std::ranges::any_of(series.cars, [&](const std::string& id) { return here_.car(id).has_value(); });
    // What the content server has of them
    QStringList packages;
    std::uint64_t bytes = 0;
    bool all = offered_ != nullptr;
    for (const auto& [isCar, id] : {std::pair{true, what->car}, std::pair{false, what->circuit}}) {
        if (id.empty() || !offered_)
            continue;
        const std::optional<std::string> as = contentIdOf(isCar, id);
        const CataloguePackage* p = !as     ? nullptr
                                    : isCar ? offered_->packageOfCar(*as)
                                            : offered_->packageOfTrack(*as);
        if (p == nullptr) {
            all = false;
            continue;
        }
        if (!packages.contains(QString::fromStdString(p->id))) {
            packages.append(QString::fromStdString(p->id));
            bytes += p->bytes;
        }
    }
    const double mb = static_cast<double>(bytes) / 1e6;
    const QString size = mb >= 1000.0 ? QString::number(mb / 1000.0, 'f', 1) + " GB"
                                      : QString::number(std::max(1.0, std::round(mb))) + " MB";
    const bool both = names.size() > 1;
    return {
        {"title", names.join(" and ") + (both ? " aren't installed" : " isn't installed")},
        {"text", all && !packages.isEmpty()
                     ? QStringLiteral("LibreCorsa's content server has %1: download %2 to race this round.")
                           .arg(both ? "both" : "it", both ? "them" : "it")
                 : another
                     ? QStringLiteral("Pick another of the series' cars below to race this season.")
                     : QStringLiteral("This round can't be driven here yet. Your career and its history are "
                                      "kept.")},
        {"packages", packages},
        {"size", packages.isEmpty() ? QString() : size}};
}

QVariantMap CareerPages::path(const Career& career, const Season& season) const {
    const Series& current = *seriesOf(season.series);
    const Path path = pathOf(career, current, wholeContent());
    QStringList done;
    for (const Series* s : path.done)
        done.append(seriesTitle(*s));
    return {{"done", done},
            {"current", seriesTitle(current)},
            {"next", either(path.next)},
            {"between", path.between > 0 ? QStringLiteral("%1 more").arg(path.between) : QString()},
            {"top", either(path.top)}};
}

QVariantMap CareerPages::season(const Career& career, const Season& season) const {
    const Series& series = *seriesOf(season.series);
    const int places = promotionPlaces(series, season.race.grid);
    QVariantList cars;
    for (const std::string& id : series.cars) {
        QVariantMap one = car(id);
        one["chosen"] = id == season.settings.car;
        cars.append(one);
    }
    const auto circuits = static_cast<int>(contentOf(series, wholeContent()).calendar.size());
    QVariantList lengths;
    for (std::size_t i = 0; i < kLengthNames.size(); i++)
        lengths.append(option(kLengthNames.at(i), QStringLiteral("%1 (%2)")
                                                      .arg(QString::fromLatin1(kLengths.at(i)))
                                                      .arg(roundsFor(static_cast<Length>(i), circuits))));
    QVariantList calendar;
    for (const std::string& id : series.calendar)
        calendar.append(circuit(id));
    QStringList chosen;
    QStringList names;
    for (const std::string& id : season.settings.circuits) {
        chosen.append(text(id));
        names.append(circuit(id)["name"].toString());
    }
    QVariantList aims;
    for (const Objective& o : season.objectives)
        aims.append(QVariantMap{{"title", objectiveTitle(o)}, {"bonus", QStringLiteral("+2,000 pts")}});
    const auto rounds = static_cast<double>(season.settings.circuits.size());
    const int stops = series.stops.at(at(season.race.length));
    return {
        {"series", seriesTitle(series)},
        {"started", season.started},
        {"number", QStringLiteral("Season %1").arg(career.history.size() + 1)},
        {"attempt", season.attempt > 1 ? attemptText(season.attempt) : QString()},
        {"car", car(season.settings.car)},
        {"cars", cars},
        {"length", text(kLengthNames.at(at(season.settings.length)))},
        {"lengths", lengths},
        {"calendar", calendar},
        {"circuits", chosen},
        {"circuitNames", names},
        {"needed", roundsFor(season.settings.length, circuits)},
        {"mulligans", season.settings.mulligans},
        {"mostMulligans", kMostMulligans},
        {"bonus", mulliganText(season.settings.mulligans)},
        {"bonusGood", mulliganBonus(season.settings.mulligans) > 0.0},
        {"canSwitch",
         !season.started &&
             std::ranges::any_of(career.choices, [&](const std::string& id) { return id != season.series; })},
        {"rounds", counted(rounds, "round", "rounds")},
        {"places", QStringLiteral("Top %1").arg(places)},
        {"target", QStringLiteral("Finish P%1 or better").arg(places)},
        {"gridText", counted(season.race.grid, "car", "cars")},
        {"figures",
         QVariantList{tile("Rounds", whole(rounds)), tile("Promotion", QStringLiteral("Top %1").arg(places)),
                      tile("Pit stops", stops > 0 ? counted(stops, "stop", "stops") : QStringLiteral("None")),
                      tile("Grid", counted(season.race.grid, "car", "cars"))}},
        {"aims", aims},
        {"race", raceFields(season)},
        {"test", testDay(season)},
        {"path", path(career, season)}};
}

QVariantMap CareerPages::nextRace(const Career& career, const Season& season) const {
    const std::optional<Briefing> brief = briefingOf(career);
    if (!brief)
        return {};
    const RaceSettings& race = season.race;
    const QVariantMap where = circuit(brief->track);
    QVariantList badges{
        badge(QStringLiteral("Round %1 of %2").arg(brief->round + 1).arg(brief->rounds), "info"),
        badge(weatherTitle(brief->conditions.weather), "neutral", weatherIcon(brief->conditions.weather)),
        badge(timeTitle(brief->conditions.time), "neutral",
              brief->conditions.time == "night" ? "night" : "time")};
    if (season.settings.mulligans > 0) {
        const int left = std::max(0, season.settings.mulligans - season.mulligansUsed);
        badges.append(
            badge(QStringLiteral("%1 of %2 mulligans left").arg(left).arg(season.settings.mulligans),
                  left > 0 ? "neutral" : "warn"));
    }
    const QString level = QString::fromLatin1(kAiLevels.at(at(race.level)));
    const QString skill = QStringLiteral(", skill %1").arg(brief->skill);
    const QVariantList cells{
        tile("Start", QStringLiteral("Standing start from the grid")),
        tile("Race", counted(brief->laps, "lap", "laps") +
                         QStringLiteral(" · %1 km (%2)")
                             .arg(whole(brief->laps * lapLengthOf(brief->track) / 1000.0),
                                  QString::fromLatin1(kLengths.at(at(race.length))))),
        tile("Qualifying", race.qualifying == 0 ? QStringLiteral("Off: you start from the back")
                                                : QStringLiteral("%1 min").arg(race.qualifying)),
        tile("Pit stops", brief->stops > 0 ? counted(brief->stops, "mandatory stop", "mandatory stops") +
                                                 ". A stop not made costs 30 s."
                                           : QStringLiteral("None required")),
        tile("AI field",
             (race.following && season.secondScoring ? QStringLiteral("Adaptive") : level) + skill),
        tile("Damage", QString::fromLatin1(kDamages.at(at(race.damage))))};

    const Promotion p = promotionOf(season);
    const std::vector<Standing> standings = standingsOf(season);
    const int mine = placeOf(standings, kMe);
    const bool onPace = p.state == Promotion::State::OnPace;
    const bool open = p.state == Promotion::State::NotStarted;
    QVariantList objectives;
    for (const Objective& o : season.objectives)
        objectives.append(objectiveRow(o, season));
    return {
        {"circuit", where},
        {"badges", badges},
        {"button", QStringLiteral("Race round %1").arg(brief->round + 1)},
        {"brief", cells},
        {"objectives", objectives},
        {"promotion",
         QVariantMap{{"badge", open     ? badge(QStringLiteral("Not started"), "info")
                               : onPace ? badge(QStringLiteral("On pace"), "good", "success")
                                        : badge(QStringLiteral("Behind"), "warn", "warning")},
                     {"place", p.place.value_or(0)},
                     {"target", QStringLiteral("Finish P%1 or better").arg(p.places)},
                     {"note", gapText(onPace, p.gap, p.places)},
                     {"points", whole(mine > 0 ? standings[static_cast<std::size_t>(mine - 1)].points : 0)},
                     {"progress", QStringLiteral("%1 of %2 rounds raced").arg(p.raced).arg(p.rounds)},
                     {"share", p.rounds > 0 ? static_cast<double>(p.raced) / p.rounds : 0.0},
                     {"tone", QString::fromLatin1(open     ? "info"
                                                  : onPace ? "good"
                                                           : "warn")},
                     {"attempt", season.attempt},
                     {"attemptText", attemptText(season.attempt)}}}};
}

QVariantList CareerPages::schedule(const Career& career, const Season& season) const {
    const int next = season.started ? season.nextRound().value_or(-1) : 0;
    QVariantList out;
    for (int i = 0; i < std::ssize(season.settings.circuits); i++) {
        const RoundResult* result = season.started && season.rounds[static_cast<std::size_t>(i)]
                                        ? &*season.rounds[static_cast<std::size_t>(i)]
                                        : nullptr;
        QVariantMap row{{"tag", QStringLiteral("R%1").arg(i + 1)},
                        {"circuit", circuit(season.settings.circuits[static_cast<std::size_t>(i)])},
                        {"next", i == next},
                        {"raced", result != nullptr}};
        if (result != nullptr) {
            const auto winner =
                std::ranges::find_if(result->lines, [](const RoundLine& l) { return l.place == 1; });
            row["line"] = winner != result->lines.end()
                              ? "Win: " + driver(career, winner->who)["code"].toString()
                              : row["circuit"].toMap()["layout"].toString();
            row["place"] = result->place;
            row["out"] = result->out;
            row["points"] = QStringLiteral("+%1 pts").arg(result->points);
        } else {
            const Conditions c = conditionsOf(career, season, i);
            row["line"] = weatherTitle(c.weather) + QStringLiteral(" · ") + timeTitle(c.time);
        }
        out.append(row);
    }
    return out;
}

QVariantMap CareerPages::standings(const Career& career, const Season& season) const {
    const SeasonFigures f = figuresOf(season);
    const QString none = QStringLiteral("–");
    const auto mean = [&](std::optional<double> x) { return x ? "P" + figure(*x, 1) : none; };
    const QVariantList figures{
        tile("Average start", mean(f.start)),
        tile("Average finish", mean(f.finish)),
        tile("Incidents", f.incidents ? whole(*f.incidents) : none,
             f.incidents && f.counted < f.raced ? "Counted in " + counted(f.counted, "round", "rounds")
                                                : QString()),
        tile("Laps led", f.raced > 0 ? whole(f.lapsLed) : none),
        tile("Clean laps", f.cleanLaps ? whole(f.cleanLaps->first) + '/' + whole(f.cleanLaps->second) : none),
        tile("DNFs", f.raced > 0 ? whole(f.outs) : none)};
    return {{"table", table(career, standingsOf(season), nullptr, nullptr,
                            promotionPlaces(*seriesOf(season.series), season.race.grid))},
            {"figures", figures}};
}

QVariantMap CareerPages::scoring(const Season& season) const {
    const int skill = seriesOf(season.series)->skill;
    QVariantList rounds;
    for (std::size_t i = 0; i < season.rounds.size(); i++) {
        if (!season.rounds[i])
            continue;
        const RoundResult& r = *season.rounds[i];
        const ScoreView view = scoreViewOf(r, season.secondScoring, season.race, skill);
        QString how = QStringLiteral("×") + figure(view.score.multiplier, 2);
        if (view.known) {
            QStringList parts;
            for (std::size_t k = 0; k < kParts.size(); k++)
                if (view.shown.at(k))
                    parts.append(QString::fromLatin1(kParts.at(k)) + ' ' + figure(view.score.parts.at(k), 2));
            how += " = " + parts.join(" + ");
        }
        if (season.secondScoring && view.score.retries > 0)
            how += QStringLiteral(" · ") + counted(view.score.retries, "retry", "retries");
        rounds.append(
            QVariantMap{{"round", static_cast<int>(i)},
                        {"tag", QStringLiteral("R%1").arg(i + 1)},
                        {"name", circuit(r.track)["name"]},
                        {"how", how},
                        {"grid", QStringLiteral("P%1").arg(r.grid)},
                        {"finish", r.out ? QStringLiteral("DNF") : QStringLiteral("P%1").arg(r.place)},
                        {"clean", r.cleanLaps ? QStringLiteral("%1/%2").arg(*r.cleanLaps).arg(r.laps)
                                              : QStringLiteral("–")},
                        {"score", whole(r.score)}});
    }
    const SeasonScore score = scoreSoFar(season);
    return {{"rounds", rounds},
            {"lines", scoreLines(score, true)},
            {"multiplier", QStringLiteral("×") + figure(score.multiplier, 2)},
            {"score", whole(score.score)}};
}

QVariantMap CareerPages::history(const Career& career) const {
    double wins = 0.0;
    double podiums = 0.0;
    double promotions = 0.0;
    double races = 0.0;
    double running = 0.0;
    QVariantList seasons;
    for (std::size_t i = 0; i < career.history.size(); i++) {
        const SeasonRecord& r = career.history[i];
        wins += r.wins;
        podiums += r.podiums;
        promotions += r.promoted ? 1.0 : 0.0;
        races += r.rounds;
        running += r.score;
        const QVariantMap by = car(r.car);
        QVariantList alongside;
        if (r.promoted && r.archive)
            for (const std::string& who : r.archive->alongside)
                alongside.append(driver(career, who));
        // The newest first
        seasons.prepend(QVariantMap{
            {"season", static_cast<int>(i)},
            {"place", r.place},
            {"car", by},
            {"title", seriesTitle(r.series)},
            {"badge", outcomeBadge(outcomeOf(r))},
            {"line", QStringLiteral("Season %1 · ").arg(i + 1) +
                         (r.attempt > 1 ? attemptText(r.attempt) + QStringLiteral(" · ") : QString()) +
                         by["title"].toString() + QStringLiteral(" · %1W · %2P").arg(r.wins).arg(r.podiums)},
            {"score", '+' + whole(r.score)},
            {"running", "Career " + whole(running)},
            {"alongside", alongside}});
    }
    return {{"seasons", seasons},
            {"figures", QVariantList{tile("Career score", whole(career.score)),
                                     tile("Seasons", whole(static_cast<double>(career.history.size()))),
                                     tile("Races", whole(races)), tile("Promotions", whole(promotions)),
                                     tile("Wins", whole(wins)), tile("Podiums", whole(podiums))}}};
}

QVariantMap CareerPages::ladder(const Career& career) const {
    // The best result that led on, for each series
    std::map<std::string, const SeasonRecord*> promoted;
    std::vector<std::string> walked;
    for (const SeasonRecord& r : career.history) {
        if (!r.promoted)
            continue;
        walked.push_back(r.series);
        const SeasonRecord*& best = promoted[r.series];
        if (best == nullptr || r.place < best->place || r.endedAt >= best->endedAt)
            best = &r;
    }
    const std::string lastPromoted = walked.empty() ? std::string() : walked.back();
    const Season* season = career.season ? &*career.season : nullptr;
    if (season != nullptr)
        walked.push_back(season->series);
    const bool choosing = season == nullptr || !season->started;

    QString live;
    if (season != nullptr) {
        const Promotion p = promotionOf(*season);
        if (!season->started)
            live = QStringLiteral("Pre-season");
        else if (!p.place)
            live = QStringLiteral("Round 1 of %1").arg(p.rounds);
        else
            live = QStringLiteral("P%1 · %2 pts")
                       .arg(*p.place)
                       .arg(whole(standingsOf(*season)[static_cast<std::size_t>(*p.place - 1)].points));
    }

    std::map<int, std::vector<const Series*>> tiers;
    for (const Series& s : allSeries())
        if (s.discipline == career.discipline)
            tiers[s.tier].push_back(&s);
    const auto regionOrder = [](const Series* s) {
        return s->region == "americas" ? 0 : s->region == "europe" ? 1 : s->region.empty() ? 3 : 2;
    };
    QVariantList columns;
    for (auto& [tier, list] : tiers) {
        // A region's series side by side
        std::ranges::stable_sort(list, {}, regionOrder);
        QVariantList nodes;
        for (const Series* s : list) {
            const bool current = season != nullptr && season->series == s->id;
            const auto done = promoted.find(s->id);
            const bool open =
                choosing && !current && std::ranges::find(career.choices, s->id) != career.choices.end();
            QVariantMap node = seriesTile(*s);
            if (current)
                node["car"] = car(season->settings.car);
            else if (done != promoted.end())
                node["car"] = car(done->second->car);
            QStringList meta;
            if (!s->region.empty())
                meta.append(regionName(s->region));
            meta.append(node["car"].toMap()["title"].toString());
            node["title"] = familyName(s->family);
            node["meta"] = meta.join(QStringLiteral(" · "));
            node["current"] = current;
            node["open"] = open;
            node["locked"] = !current && !open && done == promoted.end();
            node["badge"] =
                current ? badge(QStringLiteral("Current"), "info")
                : done != promoted.end()
                    ? badge(
                          QStringLiteral("P%1 · %2").arg(done->second->place).arg(whole(done->second->score)),
                          "good", "success")
                : open ? badge(QStringLiteral("Open"), "info")
                       : badge(QStringLiteral("Locked"), "neutral", "locked");
            node["live"] = current ? live : QString();
            nodes.append(node);
        }
        columns.append(QVariantMap{{"title", QStringLiteral("Tier %1").arg(tier + 1)}, {"series", nodes}});
    }

    // Between the series, by what each promotion opens; locked ones first, taken ones last, drawn over them
    std::map<std::pair<std::string, std::string>, const char*> states;
    for (const Series& s : allSeries())
        if (s.discipline == career.discipline)
            for (const std::string& to : s.next)
                states[{s.id, to}] = "locked";
    if (!lastPromoted.empty() && choosing)
        for (const std::string& to : career.choices)
            states[{lastPromoted, to}] = "open";
    for (std::size_t i = 0; i + 1 < walked.size(); i++)
        if (walked[i] != walked[i + 1])
            states[{walked[i], walked[i + 1]}] = "taken";
    QVariantList edges;
    for (const char* state : {"locked", "open", "taken"})
        for (const auto& [between, is] : states)
            if (is == state)
                edges.append(
                    QVariantMap{{"from", text(between.first)},
                                {"to", text(between.second)},
                                {"skips", seriesOf(between.second)->tier > seriesOf(between.first)->tier + 1},
                                {"state", QString::fromLatin1(state)}});
    return {{"title", disciplineName(career.discipline) + " ladder"}, {"columns", columns}, {"edges", edges}};
}

QVariantMap CareerPages::career(const Career& c) const {
    const Progress p = progressOf(c);
    constexpr std::array<const char*, 5> kPhases{"preseason", "racing", "done", "choosing", "finished"};
    const QVariantMap absent = missing(c);
    QVariantMap out{{"id", text(c.id)},
                    {"title", disciplineName(c.discipline)},
                    {"score", "Score " + whole(c.score)},
                    {"phase", QString::fromLatin1(kPhases.at(at(p.phase)))},
                    {"missing", absent},
                    {"drivable", p.phase == Progress::Phase::Racing && absent.isEmpty()},
                    {"history", history(c)},
                    {"ladder", ladder(c)}};
    if (c.season) {
        const Season& s = *c.season;
        out["season"] = season(c, s);
        out["next"] = s.started ? nextRace(c, s) : QVariantMap();
        out["schedule"] = schedule(c, s);
        out["standings"] = standings(c, s);
        out["scoring"] = scoring(s);
    }
    QVariantList choices;
    for (const std::string& id : c.choices)
        if (const Series* series = seriesOf(id)) {
            QVariantMap tile = seriesTile(*series);
            tile["current"] = c.season && c.season->series == id;
            choices.append(tile);
        }
    out["choices"] = choices;
    const std::optional<Place> last = lastPlaceOf(c);
    out["last"] = !c.history.empty() && last ? place(std::pair(last->car, last->track)) : QVariantMap();
    if (p.phase == Progress::Phase::Finished) {
        const bool complete = c.status == Career::Status::Complete;
        out["end"] = QVariantMap{
            {"title", complete ? QStringLiteral("Career complete") : QStringLiteral("Career over")},
            {"badge", complete ? badge(QStringLiteral("Complete"), "best", "challenge")
                               : badge(QStringLiteral("Career over"), "bad", "error")},
            {"score", whole(c.score)}};
    }
    return out;
}

QVariantMap CareerPages::round(const Career& career, const Season& season, int round,
                               const std::optional<std::pair<double, double>>& skill) const {
    if (round < 0 || round >= std::ssize(season.rounds) || !season.rounds[static_cast<std::size_t>(round)])
        return {};
    const RoundResult& r = *season.rounds[static_cast<std::size_t>(round)];
    const Series& series = *seriesOf(season.series);
    const Season now = seasonUntil(season, round);
    const Season then = seasonUntil(season, round - 1);
    const std::vector<Standing> before = standingsOf(then);
    const std::vector<Standing> after = standingsOf(now);
    const int promoted = promotionPlaces(series, season.race.grid);
    const Promotion p = promotionOf(now);
    const int place = p.place.value_or(0);
    const int was = round > 0 ? placeOf(before, kMe) : place;
    const bool onPace = place <= promoted;

    const QVariantMap where = circuit(r.track);
    QVariantList badges{
        badge(QStringLiteral("Round %1 of %2").arg(round + 1).arg(season.rounds.size()), "info")};
    if (r.fastestLap)
        badges.append(badge(QStringLiteral("Fastest lap"), "best", "lapTimes"));
    if (r.lapsLed > 0)
        badges.append(badge(counted(r.lapsLed, "lap led", "laps led"), "neutral"));
    if (skill)
        badges.append(badge(QStringLiteral("Adaptive, skill %1").arg(skill->second), "neutral",
                            skill->second > skill->first   ? "shiftUp"
                            : skill->second < skill->first ? "shiftDown"
                                                           : ""));
    double raced = 0.0;
    for (const auto& one : now.rounds)
        raced += one ? one->score : 0.0;
    QString cut = gapText(onPace, p.gap, promoted);
    if (cut.isEmpty())
        cut = onPace ? QStringLiteral("On pace") : QStringLiteral("Behind");

    const ScoreView view =
        scoreViewOf(r, season.secondScoring, season.race.grid > 0 ? season.race : plainRace(r), series.skill);
    const auto who = rivalsOf(r, view);
    QVariantList performance;
    QVariantList bonuses;
    static const std::map<std::string_view, const char*> kLines{{"completed", "Laps completed"},
                                                                {"cleanLaps", "Clean laps"},
                                                                {"led", "Laps led"},
                                                                {"avgPos", "Average position"},
                                                                {"grid", "Starting grid"},
                                                                {"finish", "Finish position"},
                                                                {"win", "Win"},
                                                                {"podium", "Podium"},
                                                                {"fastestLap", "Fastest lap"},
                                                                {"cleanRace", "Clean race"},
                                                                {"clean", "Clean race"}};
    for (const ScoreLine& line : view.score.lines)
        (line.bonus ? bonuses : performance)
            .append(QVariantMap{{"label", QString::fromLatin1(kLines.at(line.id))},
                                {"points", whole(line.points)},
                                {"most", line.most ? whole(*line.most) : QString()},
                                {"lit", line.points > 0.0}});
    QVariantList parts;
    for (std::size_t k = 0; k < kParts.size(); k++) {
        if (!view.shown.at(k))
            continue;
        QString label = QString::fromLatin1(kParts.at(k));
        if (k == 0) {
            if (const int* level = std::get_if<int>(&who))
                label += QStringLiteral(" skill %1").arg(*level);
            else if (const Level* fixed = std::get_if<Level>(&who))
                label += ' ' + QString::fromLatin1(kAiLevels.at(at(*fixed)));
        }
        parts.append(QVariantMap{{"label", label}, {"value", '+' + figure(view.score.parts.at(k), 2)}});
    }
    const QString multiplier = figure(view.score.multiplier, 2);
    QVariantMap score{{"performance", whole(view.score.performance)},
                      {"lines", performance},
                      {"bonuses", whole(view.score.bonuses)},
                      {"bonusLines", bonuses},
                      {"multiplier", QStringLiteral("×") + multiplier},
                      {"parts", parts},
                      {"note", view.known
                                   ? QString()
                                   : QStringLiteral("The parts of this multiplier were not saved with the "
                                                    "round, so only the total is shown.")},
                      {"score", whole(view.score.score)},
                      {"sum", QStringLiteral("%1 points × %2 = %3")
                                  .arg(whole(view.score.total()), multiplier, whole(view.score.score))}};
    if (season.secondScoring && view.score.retries > 0) {
        score["retries"] = counted(view.score.retries, "retry", "retries");
        score["retryShare"] = QStringLiteral("×") + figure(view.score.retryShare, 2);
    }
    QVariantList objectives;
    for (const Objective& o : season.objectives)
        objectives.append(objectiveRow(o, now, round > 0 ? &then : nullptr));

    QVariantMap championship = tile("Championship", QStringLiteral("P%1").arg(place), cut);
    championship["move"] = was - place;
    return {{"title", where["name"]},
            {"series", seriesTitle(series)},
            {"layout", where["layout"]},
            {"badges", badges},
            {"figures",
             QVariantList{
                 tile("Finish", r.out ? QStringLiteral("DNF") : QStringLiteral("P%1").arg(r.place),
                      QStringLiteral("Grid P%1").arg(r.grid)),
                 championship,
                 tile("Points", QStringLiteral("+%1 pts").arg(r.points),
                      whole(after[static_cast<std::size_t>(std::max(place, 1) - 1)].points) + " pts total"),
                 tile("Race score", '+' + whole(r.score), whole(raced) + " this season")}},
            {"score", score},
            {"table", table(career, after, round > 0 ? &before : nullptr, &r, promoted)},
            {"objectives", objectives}};
}

QVariantMap CareerPages::retry(const std::optional<RetryOffer>& offer, int mulligans) const {
    if (!offer)
        return {};
    const QString share = figure(offer->share, 4);
    return {
        {"left", offer->left},
        {"badge",
         QStringLiteral("%1 of %2 mulligans left").arg(offer->left).arg(std::max(offer->left, mulligans))},
        {"share", QStringLiteral("×") + share},
        {"cost", QStringLiteral("Uses 1 of %1 mulligans left. This result is set aside and the next run's "
                                "multiplier is taken ×%2 (%3 on this round).")
                     .arg(offer->left)
                     .arg(share, counted(offer->retries + 1, "retry", "retries"))}};
}

QVariantMap CareerPages::pastSeason(const Career& career, int index, bool now) const {
    if (index < 0 || index >= std::ssize(career.history))
        return {};
    const SeasonRecord& r = career.history[static_cast<std::size_t>(index)];
    const Series* series = seriesOf(r.series);
    const SeasonEnd::Outcome outcome = outcomeOf(r);
    const QVariantMap badged = outcomeBadge(outcome);
    const QString name = seriesTitle(r.series);
    const QString finished = QStringLiteral("Finished P%1 in %2: ").arg(r.place).arg(name);
    // Where a promotion led: to a choice, or to what was raced next
    QString next;
    if (now) {
        SeriesList choices;
        for (const std::string& id : career.choices)
            if (const Series* s = seriesOf(id))
                choices.push_back(s);
        next = either(choices);
    } else if (index + 1 < std::ssize(career.history)) {
        next = seriesTitle(career.history[static_cast<std::size_t>(index) + 1].series);
    } else if (career.season) {
        next = seriesTitle(career.season->series);
    }
    QString hero;
    switch (outcome) {
    case SeasonEnd::Outcome::Complete:
        hero = finished + disciplineName(series->discipline) + " career complete.";
        break;
    case SeasonEnd::Outcome::Promoted:
        hero = finished + (next.isEmpty() ? QStringLiteral("promoted.") : "promoted to " + next + '.');
        break;
    case SeasonEnd::Outcome::Over:
        hero = finished + QStringLiteral("all %1 attempts used.").arg(kMostAttempts);
        break;
    case SeasonEnd::Outcome::Retry:
        hero = finished + (now ? QStringLiteral("attempt %1 of %2 starts next.")
                                     .arg(std::min(kMostAttempts, r.attempt + 1))
                                     .arg(kMostAttempts)
                               : QStringLiteral("missed the promotion cut."));
        break;
    }
    QVariantMap badges = badged;
    if (now)
        badges["text"] = name;
    QVariantMap out{
        {"title", now ? badged["text"].toString() : name},
        {"badge", badges},
        {"number", now ? QString() : QStringLiteral("Season %1").arg(index + 1)},
        {"now", now},
        {"car", car(r.car)},
        {"medal", r.place <= 3 && outcome != SeasonEnd::Outcome::Over ? r.place : 0},
        {"hero", hero},
        {"score", whole(r.score)},
        {"figures",
         QVariantList{
             tile("Pos", QStringLiteral("P%1").arg(r.place)), tile("Pts", whole(r.points)),
             tile("Wins", whole(r.wins)), tile("Podiums", whole(r.podiums)),
             tile("Objectives", QStringLiteral("%1/%2").arg(r.objectivesDone).arg(r.objectivesTotal)),
             tile("Mulligans", whole(r.mulligansUsed))}},
        {"met", QStringLiteral("%1 / %2").arg(r.objectivesDone).arg(r.objectivesTotal)}};
    const std::optional<Place> last = lastPlaceOf(career, &r);
    out["last"] = now && last ? place(std::pair(last->car, last->track)) : QVariantMap();
    if (!r.archive)
        return out;
    const SeasonRecord::Archive& a = *r.archive;
    QVariantList rounds;
    for (std::size_t i = 0; i < a.circuits.size(); i++) {
        const RoundResult* one = i < a.rounds.size() && a.rounds[i] ? &*a.rounds[i] : nullptr;
        QVariantMap row{{"tag", QStringLiteral("R%1").arg(i + 1)},
                        {"name", circuit(a.circuits[i])["name"]},
                        {"raced", one != nullptr}};
        if (one != nullptr) {
            row["grid"] = one->grid;
            row["place"] = one->place;
            row["out"] = one->out;
            row["points"] = QStringLiteral("+%1").arg(one->points);
            row["score"] = whole(one->score);
        }
        rounds.append(row);
    }
    QVariantList aims;
    for (const SeasonRecord::Archive::Aim& aim : a.objectives)
        aims.append(QVariantMap{{"title", objectiveTitle(aim.objective)},
                                {"icon", QString::fromLatin1(objectiveIcon(aim.objective.kind))},
                                {"done", aim.done}});
    QVariantList alongside;
    if (outcome == SeasonEnd::Outcome::Promoted)
        for (const std::string& id : a.alongside) {
            QVariantMap one = driver(career, id);
            one["place"] = placeOf(a.standings, id);
            alongside.append(one);
        }
    out["rounds"] = rounds;
    out["aims"] = aims;
    out["alongside"] = alongside;
    out["table"] = table(career, a.standings, nullptr, nullptr,
                         series != nullptr ? promotionPlaces(*series, a.race.grid) : 3);
    out["lines"] = scoreLines(a.parts, false);
    out["multiplier"] = QStringLiteral("× ") + figure(a.parts.multiplier, 2);
    return out;
}

QVariantMap CareerPages::series(const Career& career, const std::string& id) const {
    const Series* found = seriesOf(id);
    if (found == nullptr)
        return {};
    const Series& s = *found;
    const Season* season = career.season && career.season->series == id ? &*career.season : nullptr;
    const bool before = !career.season || !career.season->started;
    const bool choice = std::ranges::find(career.choices, id) != career.choices.end();
    QVariantMap out{{"id", text(id)},
                    {"title", seriesTitle(s)},
                    {"discipline", disciplineName(s.discipline)},
                    {"tier", QStringLiteral("Tier %1").arg(s.tier + 1)},
                    {"button", !before || !choice || season != nullptr ? QString()
                               : career.season ? QStringLiteral("Switch to this series")
                                               : QStringLiteral("Race this series")}};
    if (season != nullptr) {
        const Promotion p = promotionOf(*season);
        const int left = std::max(0, season->settings.mulligans - season->mulligansUsed);
        out["live"] = QVariantMap{
            {"badge", !season->started ? badge(QStringLiteral("Pre-season"), "warn")
                      : !p.place       ? badge(QStringLiteral("Not started"), "info")
                      : p.state == Promotion::State::OnPace
                          ? badge(QStringLiteral("On pace"), "good", "success")
                          : badge(QStringLiteral("At risk"), "warn", "warning")},
            {"figures", QVariantList{tile("Championship",
                                          p.place ? QStringLiteral("P%1").arg(*p.place) : QStringLiteral("–"),
                                          QStringLiteral("Top %1").arg(p.places)),
                                     tile("Round",
                                          season->started ? QStringLiteral("%1/%2").arg(p.raced).arg(p.rounds)
                                                          : QStringLiteral("Pre-season"),
                                          attemptText(season->attempt))}},
            {"mulligans", QStringLiteral("%1/%2").arg(left).arg(season->settings.mulligans)},
            {"left", left},
            {"most", season->settings.mulligans}};
    } else {
        // The latest season in it, one that led on before one that didn't
        int best = -1;
        for (int i = 0; i < std::ssize(career.history); i++) {
            const SeasonRecord& r = career.history[static_cast<std::size_t>(i)];
            if (r.series != id)
                continue;
            const SeasonRecord* had = best >= 0 ? &career.history[static_cast<std::size_t>(best)] : nullptr;
            if (had == nullptr || (r.promoted && !had->promoted) || r.endedAt >= had->endedAt)
                best = i;
        }
        if (best >= 0) {
            const SeasonRecord& r = career.history[static_cast<std::size_t>(best)];
            out["record"] = QVariantMap{
                {"season", best},
                {"badge", r.promoted ? badge(QStringLiteral("Promoted"), "good", "success")
                                     : badge(QStringLiteral("Missed cut"), "bad", "error")},
                {"figures",
                 QVariantList{
                     tile("Pos", QStringLiteral("P%1").arg(r.place), whole(r.points) + " pts"),
                     tile("Score", whole(r.score), QStringLiteral("%1W · %2P").arg(r.wins).arg(r.podiums))}},
                {"car", car(r.car)},
                {"line", QStringLiteral("Season %1 · %2/%3 obj")
                             .arg(best + 1)
                             .arg(r.objectivesDone)
                             .arg(r.objectivesTotal)}};
        }
    }
    out["figures"] = QVariantList{tile("Grid", counted(s.grid, "car", "cars")),
                                  tile("Promotion", QStringLiteral("Top %1").arg(s.promoteTop)),
                                  tile("Full distance", figure(s.kilometres, 1) + " km"),
                                  tile("Rounds", whole(static_cast<double>(s.calendar.size())))};
    QVariantList cars;
    for (const std::string& one : s.cars)
        cars.append(car(one));
    out["cars"] = cars;
    QVariantList calendar;
    for (const std::string& one : s.calendar) {
        const QVariantMap where = circuit(one);
        const QString layout = where["layout"].toString();
        calendar.append(
            QVariantMap{{"name", where["name"].toString() +
                                     (layout.isEmpty() ? QString() : QStringLiteral(" · ") + layout)},
                        {"length", where["length"]},
                        {"missing", where["missing"]}});
    }
    out["calendar"] = calendar;
    QStringList stops;
    for (std::size_t i = 0; i < kLengths.size(); i++)
        if (s.stops.at(i) > 0)
            stops.append(QString::fromLatin1(kLengths.at(i)) + ": " +
                         counted(s.stops.at(i), "stop", "stops"));
    out["stops"] = stops;
    QStringList next;
    for (const std::string& to : s.next)
        next.append(seriesTitle(to));
    out["next"] = s.last ? QStringList() : next;
    return out;
}

QString CareerPages::status(const CareerSave& save) const {
    const Career* shown = nullptr;
    for (const Career& c : save.careers)
        if (c.id == save.active && c.status == Career::Status::Active && c.season)
            shown = &c;
    if (shown == nullptr)
        return QStringLiteral("Climb from club racing to Grand Prix");
    const Progress p = progressOf(*shown);
    const QString series = p.series != nullptr ? seriesTitle(*p.series) : disciplineName(shown->discipline);
    if (p.phase == Progress::Phase::Racing)
        return series + QStringLiteral(" · round %1 of %2").arg(p.raced + 1).arg(p.rounds);
    return p.phase == Progress::Phase::BeforeSeason ? series + QStringLiteral(" · pre-season") : series;
}

} // namespace lcd
