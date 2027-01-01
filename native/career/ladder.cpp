#include "career/ladder.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::career {

namespace {

using Ids = std::vector<std::string>;

constexpr std::array<std::string_view, 3> kRegions{"americas", "europe", "asiaPacific"};

const std::array<Ids, 3> kClub{
    Ids{"vir_patriot", "watkins_glen_short", "riverside_short", "speedvegas", "vir_south", "bridgehampton",
        "vir_north"},
    Ids{"sachsenring_short", "spielberg_south", "oschersleben", "norisring", "grobnik", "sachsenring"},
    Ids{"rwanda_official_short", "okayama_piper", "barbagallo", "okayama", "chang"},
};
// Only where a whole grid of Sciroccos gets round without spins piling up
const std::array<Ids, 3> kCoupe{
    Ids{"willow_springs", "vir_south", "speedvegas", "riverside", "vir_north", "vir_patriot_reverse"},
    Ids{"sachsenring_short", "spielberg", "sachsenring", "istanbul_park"},
    Ids{"barbagallo", "rwanda_official", "qiddiya"},
};
const std::array<Ids, 3> kTouring{
    Ids{"vir_north", "watkins_glen_short", "riverside", "bridgehampton", "speedvegas", "vir_patriot_reverse",
        "vir_south"},
    Ids{"sachsenring", "spielberg_south", "oschersleben", "norisring", "grobnik", "sachsenring_short"},
    Ids{"okayama", "barbagallo", "rwanda_official_short", "chang", "okayama_piper"},
};
const std::array<Ids, 3> kGt3{
    Ids{"vir", "watkins_glen", "riverside", "vir_grand_east", "bridgehampton", "vir_grand_west", "sebring",
        "road_america", "daytona"},
    Ids{"spielberg", "sachsenring", "istanbul_park", "norisring", "grobnik", "le_mans_82", "oschersleben",
        "valencia"},
    Ids{"chang", "okayama", "rwanda_official", "barbagallo", "qiddiya"},
};
const std::array<Ids, 3> kGtChallenge{
    Ids{"sebring", "road_america", "watkins_glen", "vir_grand_west", "riverside", "vir", "daytona"},
    Ids{"spielberg", "istanbul_park", "le_mans_82", "sachsenring", "grobnik", "oschersleben", "valencia"},
    Ids{"chang", "okayama", "qiddiya", "rwanda_official", "barbagallo"},
};

constexpr std::array<int, 4> kLongStops{0, 0, 1, 1};
constexpr std::array<int, 4> kMediumStops{0, 1, 1, 1};
constexpr std::array<int, 4> kEnduranceStops{1, 1, 2, 2};

/// `family` in each region, with its own calendar and next series
void addRegions(std::vector<Series>& to, const Series& like, const std::array<Ids, 3>& calendars,
                const std::function<Ids(const std::string&)>& next) {
    for (std::size_t i = 0; i < kRegions.size(); i++) {
        Series series = like;
        series.region = kRegions[i];
        series.id = like.family + '_' + series.region;
        series.calendar = calendars[i];
        series.next = next(series.region);
        to.push_back(std::move(series));
    }
}

std::vector<Series> made() {
    std::vector<Series> out;
    const auto fromClub = [](const std::string& region) { return Ids{"touringCup_" + region, "stockCup"}; };
    const auto always = [](Ids ids) { return [ids = std::move(ids)](const std::string&) { return ids; }; };

    // Road
    addRegions(out,
               {.id = {},
                .family = "clubCup",
                .cars = {"liana"},
                .kilometres = 40,
                .grid = 8,
                .skill = 78,
                .promoteTop = 3,
                .released = true},
               kClub, fromClub);
    addRegions(out,
               {.id = {},
                .family = "coupeCup",
                .cars = {"vw-scirocco-gtx"},
                .kilometres = 40,
                .grid = 8,
                .skill = 78,
                .promoteTop = 3,
                .released = true},
               kCoupe, fromClub);
    addRegions(out,
               {.id = {},
                .family = "touringCup",
                .tier = 1,
                .cars = {"nissan-r32-jtcc"},
                .kilometres = 60,
                .grid = 8,
                .skill = 80,
                .promoteTop = 3,
                .allWeather = true,
                .released = true},
               kTouring, always({"classicGt", "protoCup"}));
    out.push_back({.id = "stockCup",
                   .family = "stockCup",
                   .tier = 1,
                   .cars = {"copa-montana"},
                   .calendar = {"riverside_nascar", "watkins_glen_short", "willow_springs", "sebring",
                                "road_america", "vir", "riverside", "daytona_oval"},
                   .kilometres = 70,
                   .grid = 10,
                   .skill = 80,
                   .promoteTop = 4,
                   .stops = kLongStops,
                   .next = {"classicGt", "protoCup"},
                   .allWeather = true});
    out.push_back({.id = "classicGt",
                   .family = "classicGt",
                   .tier = 2,
                   .cars = {"nissan-r33-jgtc"},
                   .calendar = {"okayama", "chang", "sachsenring", "riverside", "barbagallo", "watkins_glen",
                                "norisring", "le_mans_82"},
                   .kilometres = 90,
                   .grid = 10,
                   .skill = 80,
                   .promoteTop = 4,
                   .stops = kLongStops,
                   .next = {"gt3_americas", "gt3_europe", "gt3_asiaPacific"},
                   .released = true});
    out.push_back({.id = "protoCup",
                   .family = "protoCup",
                   .tier = 2,
                   .cars = {"mtr-496r"},
                   .calendar = {"vir", "oschersleben", "spielberg_south", "okayama", "rwanda_official_short",
                                "watkins_glen_short", "grobnik"},
                   .kilometres = 80,
                   .grid = 10,
                   .skill = 80,
                   .promoteTop = 4,
                   .stops = kLongStops,
                   .next = {"endurance", "gt3_americas", "gt3_europe", "gt3_asiaPacific"},
                   .released = true});
    addRegions(out,
               {.id = {},
                .family = "gt3",
                .tier = 3,
                .cars = {"bmw-m4-gt3", "amg-gt3", "bmw-m6-gt3", "lc-gt3"},
                .kilometres = 120,
                .grid = 10,
                .skill = 88,
                .promoteTop = 4,
                .stops = kMediumStops,
                .allWeather = true,
                .released = true},
               kGt3, always({"endurance"}));
    out.push_back(
        {.id = "endurance",
         .family = "endurance",
         .tier = 4,
         .cars = {"lc-lmdh", "vanwall-680"},
         .calendar = {"le_mans_82", "spielberg", "watkins_glen", "chang", "istanbul_park", "vir_grand_west",
                      "rwanda_official", "qiddiya", "sebring", "road_america", "daytona"},
         .kilometres = 240,
         .grid = 10,
         .skill = 90,
         .promoteTop = 4,
         .stops = kEnduranceStops,
         .next = {"grandPrix"},
         .allWeather = true,
         .released = true});
    out.push_back({.id = "grandPrix",
                   .family = "grandPrix",
                   .tier = 5,
                   .cars = {"lc26"},
                   .calendar = {"rwanda_official", "spielberg", "istanbul_park", "monaco", "chang", "qiddiya",
                                "watkins_glen", "sachsenring", "vir_grand_east", "okayama"},
                   .kilometres = 305,
                   .grid = 12,
                   .skill = 90,
                   .promoteTop = 3,
                   .stops = kMediumStops,
                   .last = true,
                   .allWeather = true,
                   .released = true});

    // Historic
    out.push_back({.id = "procar",
                   .family = "procar",
                   .discipline = Discipline::Historic,
                   .cars = {"bmw-m1-procar"},
                   .calendar = {"norisring", "spielberg", "watkins_glen", "riverside", "oschersleben",
                                "okayama", "le_mans_82", "road_america"},
                   .kilometres = 60,
                   .grid = 8,
                   .skill = 74,
                   .promoteTop = 3,
                   .next = {"group4"},
                   .released = true});
    out.push_back({.id = "group4",
                   .family = "group4",
                   .discipline = Discipline::Historic,
                   .tier = 1,
                   .cars = {"porsche-934-rsr"},
                   .calendar = {"le_mans_82", "watkins_glen", "riverside", "norisring", "spielberg",
                                "sachsenring", "bridgehampton", "sebring", "road_america", "daytona"},
                   .kilometres = 100,
                   .grid = 10,
                   .skill = 80,
                   .promoteTop = 4,
                   .stops = kLongStops,
                   .next = {"canAm"},
                   .released = true});
    out.push_back({.id = "canAm",
                   .family = "canAm",
                   .discipline = Discipline::Historic,
                   .tier = 2,
                   .cars = {"chaparral-2d", "chaparral-2d-67"},
                   .calendar = {"riverside", "bridgehampton", "watkins_glen", "vir", "willow_springs",
                                "riverside_short", "road_america", "sebring", "daytona"},
                   .kilometres = 150,
                   .grid = 10,
                   .skill = 86,
                   .promoteTop = 3,
                   .stops = kLongStops,
                   .last = true,
                   .released = true});

    // Formula
    out.push_back({.id = "formulaStudent",
                   .family = "formulaStudent",
                   .discipline = Discipline::Formula,
                   .cars = {"cat04"},
                   .calendar = {"sachsenring_short", "vir_patriot", "speedvegas", "okayama_piper",
                                "spielberg_south", "barbagallo", "vir_south"},
                   .kilometres = 32,
                   .grid = 8,
                   .skill = 76,
                   .promoteTop = 3,
                   .next = {"formulaClassic"}});
    out.push_back({.id = "formulaClassic",
                   .family = "formulaClassic",
                   .discipline = Discipline::Formula,
                   .tier = 1,
                   .cars = {"f1-2007"},
                   .calendar = {"istanbul_park", "spielberg", "valencia", "monaco", "okayama", "chang",
                                "watkins_glen", "road_america"},
                   .kilometres = 200,
                   .grid = 10,
                   .skill = 84,
                   .promoteTop = 4,
                   .stops = kMediumStops,
                   .next = {"formula25"},
                   .allWeather = true});
    out.push_back({.id = "formula25",
                   .family = "formula25",
                   .discipline = Discipline::Formula,
                   .tier = 2,
                   .cars = {"lc25"},
                   .calendar = {"monaco", "rwanda_official", "valencia", "las_vegas"},
                   .kilometres = 260,
                   .grid = 12,
                   .skill = 88,
                   .promoteTop = 4,
                   .stops = kMediumStops,
                   .next = {"formula26"},
                   .allWeather = true});
    out.push_back({.id = "formula26",
                   .family = "formula26",
                   .discipline = Discipline::Formula,
                   .tier = 3,
                   .cars = {"lc26"},
                   .calendar = {"rwanda_official", "monaco", "qiddiya", "spielberg", "istanbul_park", "chang",
                                "watkins_glen"},
                   .kilometres = 305,
                   .grid = 12,
                   .skill = 90,
                   .promoteTop = 3,
                   .stops = kMediumStops,
                   .last = true,
                   .allWeather = true});

    // Sports cars
    const Ids challenges{"gtChallenge_americas", "gtChallenge_europe", "gtChallenge_asiaPacific"};
    out.push_back({.id = "gt4Cup",
                   .family = "gt4Cup",
                   .discipline = Discipline::SportsCar,
                   .cars = {"mx5-gt4"},
                   .calendar = {"okayama", "oschersleben", "watkins_glen_short", "grobnik", "chang",
                                "vir_north", "barbagallo"},
                   .kilometres = 60,
                   .grid = 10,
                   .skill = 80,
                   .promoteTop = 4,
                   .next = challenges,
                   .allWeather = true});
    out.push_back({.id = "protoSprint",
                   .family = "protoSprint",
                   .discipline = Discipline::SportsCar,
                   .cars = {"ligier-jsp4"},
                   .calendar = {"okayama", "grobnik", "vir_north", "barbagallo", "rwanda_official_short",
                                "sachsenring"},
                   .kilometres = 60,
                   .grid = 10,
                   .skill = 80,
                   .promoteTop = 4,
                   .next = challenges,
                   .allWeather = true});
    addRegions(out,
               {.id = {},
                .family = "gtChallenge",
                .discipline = Discipline::SportsCar,
                .tier = 1,
                .cars = {"amg-gt3", "bmw-m4-gt3", "bmw-m6-gt3", "lc-gt3"},
                .kilometres = 100,
                .grid = 10,
                .skill = 88,
                .promoteTop = 4,
                .stops = kLongStops,
                .allWeather = true},
               kGtChallenge, always({"gte", "lmp2", "gt1Legends"}));
    out.push_back({.id = "gte",
                   .family = "gte",
                   .discipline = Discipline::SportsCar,
                   .tier = 2,
                   .cars = {"porsche-911-rsr", "ferrari-488-gte", "aston-vantage-gte"},
                   .calendar = {"daytona", "sebring", "le_mans_82", "watkins_glen", "road_america", "vir",
                                "spielberg", "istanbul_park", "chang", "okayama"},
                   .kilometres = 160,
                   .grid = 10,
                   .skill = 88,
                   .promoteTop = 4,
                   .stops = kMediumStops,
                   .next = {"hypercar"},
                   .allWeather = true});
    out.push_back(
        {.id = "lmp2",
         .family = "lmp2",
         .discipline = Discipline::SportsCar,
         .tier = 2,
         .cars = {"oreca-07"},
         .calendar = {"daytona", "le_mans_82", "sebring", "spielberg", "watkins_glen", "road_america",
                      "istanbul_park", "chang", "rwanda_official", "vir_grand_west"},
         .kilometres = 150,
         .grid = 10,
         .skill = 88,
         .promoteTop = 4,
         .stops = kMediumStops,
         .next = {"hypercar"},
         .allWeather = true});
    out.push_back({.id = "gt1Legends",
                   .family = "gt1Legends",
                   .discipline = Discipline::SportsCar,
                   .tier = 2,
                   .cars = {"zonda-c12r", "nissan-gtr-gt1"},
                   .calendar = {"sebring", "road_america", "spielberg", "istanbul_park", "okayama"},
                   .kilometres = 160,
                   .grid = 10,
                   .skill = 88,
                   .promoteTop = 4,
                   .stops = kMediumStops,
                   .next = {"hypercar"}});
    out.push_back({.id = "hypercar",
                   .family = "hypercar",
                   .discipline = Discipline::SportsCar,
                   .tier = 3,
                   .cars = {"lc-lmdh", "vanwall-680"},
                   .calendar = {"daytona", "le_mans_82", "sebring", "road_america", "watkins_glen",
                                "spielberg", "istanbul_park", "qiddiya", "chang", "rwanda_official"},
                   .kilometres = 300,
                   .grid = 10,
                   .skill = 90,
                   .promoteTop = 4,
                   .stops = kEnduranceStops,
                   .last = true,
                   .allWeather = true});
    return out;
}

/// The ones of the lowest tier among them
std::vector<const Series*> lowestOf(std::vector<const Series*> open) {
    if (open.empty())
        return open;
    const int tier = (*std::ranges::min_element(open, {}, &Series::tier))->tier;
    std::erase_if(open, [tier](const Series* s) { return s->tier != tier; });
    return open;
}

Ids those(const Ids& ids, const std::set<std::string, std::less<>>& there) {
    Ids out;
    std::ranges::copy_if(ids, std::back_inserter(out),
                         [&](const std::string& id) { return there.contains(id); });
    return out;
}

} // namespace

const std::vector<Series>& allSeries() {
    static const std::vector<Series> kAll = made();
    return kAll;
}

const Series* seriesOf(std::string_view id) {
    const auto found = std::ranges::find(allSeries(), id, &Series::id);
    return found != allSeries().end() ? &*found : nullptr;
}

SeriesContent contentOf(const Series& series, const Content& content) {
    return {those(series.calendar, content.tracks), those(series.cars, content.cars)};
}

bool canBeRaced(const Series& series, const Content& content) {
    const SeriesContent has = contentOf(series, content);
    return !has.cars.empty() && has.calendar.size() >= 3;
}

std::vector<const Series*> startingSeries(Discipline discipline, const Content& content) {
    std::vector<const Series*> open;
    for (const Series& series : allSeries())
        if (series.discipline == discipline && canBeRaced(series, content))
            open.push_back(&series);
    return lowestOf(std::move(open));
}

std::vector<const Series*> promotionChoices(const Series& from, const Content& content) {
    std::set<std::string_view> seen{from.id};
    // Each once, and none that was seen in a level before
    const auto resolve = [&](const Ids& ids) {
        std::vector<const Series*> level;
        for (const std::string& id : ids)
            if (const Series* series = seriesOf(id); series != nullptr && !seen.contains(series->id) &&
                                                     std::ranges::find(level, series) == level.end())
                level.push_back(series);
        return level;
    };
    std::vector<const Series*> level = resolve(from.next);
    for (bool walked = false; !level.empty(); walked = true) {
        Ids after;
        std::vector<const Series*> open;
        for (const Series* series : level) {
            seen.insert(series->id);
            after.insert(after.end(), series->next.begin(), series->next.end());
            if (canBeRaced(*series, content))
                open.push_back(series);
        }
        if (!open.empty())
            return walked ? lowestOf(std::move(open)) : open;
        level = resolve(after);
    }
    return {};
}

int roundsFor(Length length, int circuits) {
    constexpr std::array kShare{0.4, 0.6, 0.8, 1.0};
    const int rounds = static_cast<int>(js::round(circuits * kShare.at(static_cast<std::size_t>(length))));
    return std::max(std::min(3, circuits), std::min(circuits, rounds));
}

int lapsFor(const Series& series, Length length, double lap) {
    constexpr std::array kShare{0.25, 0.5, 0.75, 1.0};
    const double distance = series.kilometres * 1000.0 * kShare.at(static_cast<std::size_t>(length));
    // At least a start, a race and a last lap
    return static_cast<int>(std::clamp(js::round(distance / std::max(800.0, lap)), 3.0, 60.0));
}

int stopsFor(const Series& series, Length length, int laps) {
    return std::min(series.stops.at(static_cast<std::size_t>(length)), laps >= 8 ? 2 : laps >= 5 ? 1 : 0);
}

int skillFor(int seriesSkill, Level level) {
    constexpr std::array kOffset{-16, -8, 0, 7};
    return std::clamp(seriesSkill + kOffset.at(static_cast<std::size_t>(level)), 20, 100);
}

int pointsFor(int place) {
    constexpr std::array kPoints{25, 18, 15, 12, 10, 8, 6, 4, 2, 1};
    return place >= 1 && place <= static_cast<int>(kPoints.size())
               ? kPoints.at(static_cast<std::size_t>(place - 1))
               : 0;
}

} // namespace lcd::career
