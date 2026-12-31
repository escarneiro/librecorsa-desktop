#include "career/career_view.hpp"

#include "career/catalogue.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lcd::career {

namespace {

double tenths(double x) {
    return js::round(x * 10.0) / 10.0;
}

double hundredths(double x) {
    return js::round(x * 100.0) / 100.0;
}

SeriesList ofDiscipline(Discipline discipline) {
    SeriesList out;
    for (const Series& s : allSeries())
        if (s.discipline == discipline)
            out.push_back(&s);
    return out;
}

int highestTier(const SeriesList& series) {
    return (*std::ranges::max_element(series, {}, &Series::tier))->tier;
}

int racedOf(const Season& season) {
    return static_cast<int>(
        std::ranges::count_if(season.rounds, [](const auto& r) { return r.has_value(); }));
}

const Series& seriesOf(const Season& season) {
    // A season of a series unknown here is never read
    return *career::seriesOf(season.series);
}

} // namespace

std::optional<Outline> outlineOf(Discipline discipline, const Content& content) {
    Outline out;
    out.starts = startingSeries(discipline, content);
    if (out.starts.empty())
        return std::nullopt;
    SeriesList open = ofDiscipline(discipline);
    std::erase_if(open, [&](const Series* s) { return !canBeRaced(*s, content); });
    std::ranges::copy_if(open, std::back_inserter(out.top), &Series::last);
    if (out.top.empty()) {
        const int highest = highestTier(open);
        std::ranges::copy_if(open, std::back_inserter(out.top),
                             [&](const Series* s) { return s->tier == highest; });
    }
    std::set<int> tiers;
    for (const Series* s : open)
        if (s->tier >= out.starts[0]->tier && s->tier <= out.top[0]->tier)
            tiers.insert(s->tier);
    out.steps = static_cast<int>(tiers.size());
    return out;
}

Path pathOf(const Career& career, const Series& current, const Content& content) {
    Path out;
    for (const SeasonRecord& record : career.history) {
        const Series* series = career::seriesOf(record.series);
        if (record.promoted && series != nullptr && series != &current &&
            std::ranges::find(out.done, series) == out.done.end())
            out.done.push_back(series);
    }
    if (!current.last)
        out.next = promotionChoices(current, content);
    const std::optional<Outline> outline = outlineOf(career.discipline, content);
    const int nextTier = out.next.empty() ? current.tier : highestTier(out.next);
    if (!outline || std::ranges::any_of(out.next, &Series::last) || outline->top[0]->tier <= nextTier)
        return out;
    out.top = outline->top;
    std::set<int> tiers;
    for (const Series* s : ofDiscipline(career.discipline))
        if (canBeRaced(*s, content) && s->tier > nextTier && s->tier < out.top[0]->tier)
            tiers.insert(s->tier);
    out.between = static_cast<int>(tiers.size());
    return out;
}

Promotion promotionOf(const Season& season) {
    Promotion out;
    out.places = promotionPlaces(seriesOf(season), season.race.grid);
    out.raced = racedOf(season);
    out.rounds = static_cast<int>(season.started ? season.rounds.size() : season.settings.circuits.size());
    if (out.raced == 0)
        return out;
    const std::vector<Standing> standings = standingsOf(season);
    const int place = placeOf(standings, kMe);
    out.place = place;
    out.state = place <= out.places ? Promotion::State::OnPace : Promotion::State::Behind;
    // The nearest on the other side of the line
    const int other = place <= out.places ? out.places : out.places - 1;
    if (other >= 0 && other < std::ssize(standings))
        out.gap = std::abs(standings[static_cast<std::size_t>(place - 1)].points -
                           standings[static_cast<std::size_t>(other)].points);
    return out;
}

SeasonFigures figuresOf(const Season& season) {
    SeasonFigures out;
    double starts = 0.0;
    double finishes = 0.0;
    for (const std::optional<RoundResult>& round : season.rounds) {
        if (!round)
            continue;
        out.raced++;
        starts += round->grid;
        finishes += round->out ? season.race.grid : round->place;
        out.outs += round->out ? 1 : 0;
        out.lapsLed += round->lapsLed;
        if (round->incidents) {
            out.incidents = out.incidents.value_or(0) + *round->incidents;
            out.counted++;
        }
        if (round->cleanLaps) {
            const auto [clean, of] = out.cleanLaps.value_or(std::pair(0, 0));
            out.cleanLaps = {clean + *round->cleanLaps, of + round->lapsDone};
        }
    }
    if (out.raced > 0) {
        out.start = tenths(starts / out.raced);
        out.finish = tenths(finishes / out.raced);
    }
    return out;
}

ScoreView scoreViewOf(const RoundResult& round, bool second, const RaceSettings& race, int seriesSkill) {
    ScoreView out;
    out.score = scoreOf(round, second, race, seriesSkill);
    if (!second) {
        out.known = hundredths(out.score.partsSum) == round.multiplier;
        if (out.known)
            out.shown = {true, true, true, false, false};
        return out;
    }
    out.known = hundredths(out.score.partsSum * out.score.retryShare) == round.multiplier;
    if (out.known)
        out.shown.fill(true);
    else if (!round.parts)
        // The settings may have changed since: only what the round itself tells
        out.shown = {round.skill.has_value(), false, false, round.incidents.has_value(),
                     round.realism.has_value()};
    return out;
}

std::variant<std::monostate, int, Level> rivalsOf(const RoundResult& round, const ScoreView& view) {
    if (round.skill)
        return static_cast<int>(js::round(*round.skill));
    if (view.known)
        for (const Level level : kLevels)
            if (firstScore(round, {.level = level}).parts[0] == view.score.parts[0])
                return level;
    return {};
}

MultiplierView multiplierOf(const Season& season) {
    const Series& series = seriesOf(season);
    // One that hasn't started will be scored in the second way
    const bool second = !season.started || season.secondScoring;
    MultiplierParts parts = firstScore({}, season.race).parts;
    if (second && season.race.following)
        parts[0] = followingMultiplier(
            series.skill,
            fieldSkill(series.skill, season.race, season.followingSkill.value_or(firstSkill(series.skill))));
    return {hundredths(parts[0] + parts[1] + parts[2]), second ? 5.0 : 0.0};
}

Conditions conditionsOf(const Career& career, const Season& season, int round) {
    const CircuitFacts* facts = circuitFacts(season.settings.circuits[static_cast<std::size_t>(round)]);
    return roundConditions(career, season.series, round, facts != nullptr && facts->night);
}

std::optional<Briefing> briefingOf(const Career& career) {
    if (!career.season || !career.season->nextRound())
        return std::nullopt;
    const Season& season = *career.season;
    const Series& series = seriesOf(season);
    Briefing out;
    out.round = *season.nextRound();
    out.rounds = static_cast<int>(season.rounds.size());
    out.track = season.settings.circuits[static_cast<std::size_t>(out.round)];
    out.laps = lapsFor(series, season.race.length, lapLengthOf(out.track));
    out.stops = stopsFor(series, season.race.length, out.laps);
    out.conditions = conditionsOf(career, season, out.round);
    out.skill = fieldSkill(series.skill, season.race, season.followingSkill);
    return out;
}

SeasonScore scoreSoFar(const Season& season) {
    return seasonScore(season, promotionOf(season).state == Promotion::State::OnPace);
}

SeasonEnd::Outcome outcomeOf(const SeasonRecord& record) {
    if (record.promoted) {
        const Series* series = seriesOf(record.series);
        return series != nullptr && series->last ? SeasonEnd::Outcome::Complete
                                                 : SeasonEnd::Outcome::Promoted;
    }
    return record.attempt >= kMostAttempts ? SeasonEnd::Outcome::Over : SeasonEnd::Outcome::Retry;
}

std::optional<Place> lastPlaceOf(const Career& career, const SeasonRecord* record) {
    if (record == nullptr && !career.history.empty())
        record = &career.history.back();
    const auto last = [](const std::string& car, const std::vector<std::string>& circuits,
                         const std::vector<std::optional<RoundResult>>& rounds) -> std::optional<Place> {
        for (std::size_t i = rounds.size(); i-- > 0;)
            if (rounds[i])
                return Place{rounds[i]->track, car};
        return circuits.empty() ? std::nullopt : std::optional(Place{circuits.back(), car});
    };
    if (record != nullptr && record->archive)
        return last(record->car, record->archive->circuits, record->archive->rounds);
    if (career.season && career.season->started)
        return last(career.season->settings.car, career.season->settings.circuits, career.season->rounds);
    return std::nullopt;
}

Progress progressOf(const Career& career) {
    Progress out;
    const int past = static_cast<int>(career.history.size());
    out.season = past + 1;
    if (career.season) {
        const Season& season = *career.season;
        out.series = career::seriesOf(season.series);
        out.phase = !season.started      ? Progress::Phase::BeforeSeason
                    : season.nextRound() ? Progress::Phase::Racing
                                         : Progress::Phase::SeasonDone;
        out.raced = season.started ? racedOf(season) : 0;
        out.rounds =
            static_cast<int>(season.started ? season.rounds.size() : season.settings.circuits.size());
        return out;
    }
    if (past > 0)
        out.series = career::seriesOf(career.history.back().series);
    if (career.status == Career::Status::Active && !career.choices.empty()) {
        out.phase = Progress::Phase::Choosing;
        return out;
    }
    out.phase = Progress::Phase::Finished;
    out.season = past;
    out.raced = out.rounds = past > 0 ? career.history.back().rounds : 0;
    return out;
}

std::optional<Season> seasonOf(const SeasonRecord& record) {
    if (!record.archive)
        return std::nullopt;
    Season out;
    out.series = record.series;
    out.attempt = record.attempt;
    out.started = true;
    out.settings = {.circuits = record.archive->circuits, .mulligans = 0, .car = record.car};
    out.race = record.archive->race;
    for (const Standing& s : record.archive->standings)
        if (s.who != kMe)
            out.grid.push_back(s.who);
    out.rounds = record.archive->rounds;
    out.mulligansUsed = record.mulligansUsed;
    for (const SeasonRecord::Archive::Aim& aim : record.archive->objectives)
        out.objectives.push_back(aim.objective);
    out.secondScoring = record.secondScoring;
    return out;
}

std::optional<Season> seasonRaced(const Career& career, std::string_view series) {
    if (career.season && career.season->series == series && career.season->started)
        return career.season;
    for (std::size_t i = career.history.size(); i-- > 0;)
        if (career.history[i].series == series && career.history[i].archive)
            return seasonOf(career.history[i]);
    return std::nullopt;
}

Season seasonUntil(const Season& season, int round) {
    Season out = season;
    for (int i = round + 1; i < std::ssize(out.rounds); i++)
        out.rounds[static_cast<std::size_t>(i)].reset();
    return out;
}

} // namespace lcd::career
