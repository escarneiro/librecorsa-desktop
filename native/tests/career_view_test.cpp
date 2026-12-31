#include "career/career_file.hpp"
#include "career/career_view.hpp"
#include "career/catalogue.hpp"
#include "career_reference.hpp"
#include "sim/lap_recording.hpp"

#include <doctest/doctest.h>

#include <fstream>

using namespace lcd;
using namespace lcd::career;

namespace {

using Json = nlohmann::json;

/// What tools/career-states.ts made
const Json& reference() {
    static const Json kRead = [] {
        std::ifstream in(LCD_REPOSITORY "/native/tests/career_states.json");
        return Json::parse(in);
    }();
    return kRead;
}

template <typename T> Json orNull(const std::optional<T>& value) {
    return value ? Json(*value) : Json();
}

Json idsOf(const SeriesList& list) {
    Json out = Json::array();
    for (const Series* s : list)
        out.push_back(s->id);
    return out;
}

Json jsonOf(const Season& season) {
    Json standings = Json::array();
    for (const Standing& s : standingsOf(season))
        standings.push_back({s.who, s.points});
    const Promotion p = promotionOf(season);
    constexpr std::array<const char*, 3> kStates{"notStarted", "onPace", "behind"};
    const SeasonFigures f = figuresOf(season);
    const SeasonScore s = scoreSoFar(season);
    return {{"standings", standings},
            {"promotion",
             {{"place", orNull(p.place)},
              {"cut", p.places},
              {"state", kStates.at(static_cast<std::size_t>(p.state))},
              {"gap", orNull(p.gap)},
              {"rounds", p.rounds},
              {"raced", p.raced}}},
            {"stats",
             {{"raced", f.raced},
              {"avgStart", orNull(f.start)},
              {"avgFinish", orNull(f.finish)},
              {"dnfs", f.outs},
              {"incidents", orNull(f.incidents)},
              {"incidentRounds", f.counted},
              {"lapsLed", f.lapsLed},
              {"cleanLaps",
               f.cleanLaps ? Json{{"clean", f.cleanLaps->first}, {"of", f.cleanLaps->second}} : Json()}}},
            {"soFar",
             {{"races", s.races},
              {"championship", s.championship},
              {"points", s.points},
              {"objectives", s.objectives},
              {"firstClear", s.firstClear},
              {"mulligans", s.mulligans},
              {"mult", s.multiplier},
              {"score", s.score}}}};
}

Json jsonOf(const RoundResult& round, const Season& season) {
    const ScoreView view =
        scoreViewOf(round, season.secondScoring, season.race, seriesOf(season.series)->skill);
    Json parts = Json::array();
    for (std::size_t i = 0; i < kMultiplierNames.size(); i++)
        if (view.shown.at(i))
            parts.push_back({kMultiplierNames.at(i), view.score.parts.at(i)});
    Json rivals;
    const auto who = rivalsOf(round, view);
    if (const int* skill = std::get_if<int>(&who))
        rivals = {{"skill", *skill}};
    else if (const Level* level = std::get_if<Level>(&who))
        rivals = {{"level", kLevelNames.at(static_cast<std::size_t>(*level))}};
    return {{"known", view.known},
            {"parts", parts},
            {"mult", view.score.multiplier},
            {"score", view.score.score},
            {"ai", rivals}};
}

Json viewsOf(const Career& career, const Season& season) {
    Json out{{"now", jsonOf(season)},
             {"until", Json::array()},
             {"rounds", Json::array()},
             {"conditions", Json::array()}};
    for (int i = 0; i < std::ssize(season.rounds); i++) {
        out["until"].push_back(jsonOf(seasonUntil(season, i)));
        const auto& round = season.rounds[static_cast<std::size_t>(i)];
        out["rounds"].push_back(round ? jsonOf(*round, season) : Json());
    }
    const MultiplierView m = multiplierOf(season);
    out["mult"] = {{"base", m.base}, {"upTo", m.upTo}};
    for (int i = 0; i < std::ssize(season.settings.circuits); i++) {
        const Conditions c = conditionsOf(career, season, i);
        out["conditions"].push_back(
            {{"weather", kWeatherNames.at(static_cast<std::size_t>(c.weather))}, {"timeOfDay", c.time}});
    }
    return out;
}

Json jsonOf(const std::optional<Place>& place) {
    return place ? Json{{"trackId", place->track}, {"car", place->car}} : Json();
}

Json jsonOf(const Career& career) {
    Json out;
    constexpr std::array<const char*, 5> kPhases{"preseason", "racing", "seasonDone", "choosing", "finished"};
    const Progress p = progressOf(career);
    out["progress"] = {{"season", p.season},
                       {"phase", kPhases.at(static_cast<std::size_t>(p.phase))},
                       {"raced", p.raced},
                       {"rounds", p.rounds},
                       {"series", p.series != nullptr ? Json(p.series->id) : Json()}};
    out["path"] = out["briefing"] = out["season"] = nullptr;
    if (career.season) {
        const Path path = pathOf(career, *seriesOf(career.season->series), wholeContent());
        out["path"] = {{"done", idsOf(path.done)},
                       {"next", idsOf(path.next)},
                       {"top", idsOf(path.top)},
                       {"between", path.between}};
        if (const auto b = briefingOf(career))
            out["briefing"] = {{"roundIndex", b->round},
                               {"rounds", b->rounds},
                               {"trackId", b->track},
                               {"laps", b->laps},
                               {"stops", b->stops},
                               {"skill", b->skill},
                               {"weather", kWeatherNames.at(static_cast<std::size_t>(b->conditions.weather))},
                               {"timeOfDay", b->conditions.time}};
        out["season"] = viewsOf(career, *career.season);
    }
    out["past"] = Json::array();
    constexpr std::array<const char*, 4> kOutcomes{"promoted", "complete", "retry", "over"};
    for (const SeasonRecord& record : career.history) {
        Json season;
        if (record.archive) {
            // The last season of that series alone, so this one's
            Career then;
            then.history = {record};
            season = viewsOf(career, *seasonRaced(then, record.series));
        }
        out["past"].push_back({{"outcome", kOutcomes.at(static_cast<std::size_t>(outcomeOf(record)))},
                               {"last", jsonOf(lastPlaceOf(career, &record))},
                               {"season", season}});
    }
    out["last"] = jsonOf(lastPlaceOf(career));
    return out;
}

/// Without what the native page says otherwise or doesn't show
Json shown(Json career) {
    career.erase("running");
    if (career["briefing"].is_object())
        for (const char* name : {"raceLength", "qualifying", "start", "damage", "adaptive", "missedStopS"})
            career["briefing"].erase(name);
    return career;
}

} // namespace

TEST_CASE("the career's screens show what the web's show") {
    int careers = 0;
    for (const auto& [name, state] : reference()["states"].items()) {
        CAPTURE(name);
        const auto save = readCareers(state["save"].dump());
        REQUIRE(save);
        REQUIRE(save->careers.size() == state["careers"].size());
        for (std::size_t i = 0; i < save->careers.size(); i++) {
            careers++;
            const Json ours = jsonOf(save->careers[i]);
            const Json theirs = shown(state["careers"][i]);
            for (const auto& [part, value] : theirs.items()) {
                CAPTURE(part);
                CHECK(Json::diff(ours[part], value) == Json::array());
            }
        }
    }
    CHECK(careers == 55);
}

TEST_CASE("a career's outline") {
    const Json& outlines = reference()["outlines"];
    for (std::size_t i = 0; i < kDisciplineNames.size(); i++) {
        const auto ours = outlineOf(static_cast<Discipline>(i), wholeContent());
        REQUIRE(ours);
        CHECK(idsOf(ours->starts) == outlines[i]["starts"]);
        CHECK(idsOf(ours->top) == outlines[i]["top"]);
        CHECK(ours->steps == outlines[i]["steps"].get<int>());
    }
    CHECK_FALSE(outlineOf(Discipline::Road, Content{}));
    // Without the last series' cars the highest that is left is the top
    Content less = wholeContent();
    for (const std::string& car : seriesOf("grandPrix")->cars)
        less.cars.erase(car);
    const auto road = outlineOf(Discipline::Road, less);
    REQUIRE(road);
    CHECK_FALSE(road->top[0]->last);
    CHECK(road->steps == 5);
}
