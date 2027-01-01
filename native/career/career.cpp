#include "career/career.hpp"

#include "career/career_score.hpp"
#include "career/objectives.hpp"
#include "core/jsmath.hpp"
#include "core/seeded_chance.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <utility>

namespace lcd::career {

namespace {

using Ids = std::vector<std::string>;

constexpr int kSmallestGrid = 4;
constexpr int kLargestGrid = 12;
/// Taken for a circuit whose lap isn't known (m)
constexpr double kUsualLap = 4000.0;

bool has(const Ids& ids, std::string_view id) {
    return std::ranges::find(ids, id) != ids.end();
}

/// In 32 bits, as JavaScript's ^ takes numbers
std::uint32_t bits(std::int64_t x) {
    return static_cast<std::uint32_t>(x);
}

std::int64_t seasonsDone(const Career& career) {
    return static_cast<std::int64_t>(career.history.size());
}

Ids drawnGrid(const Career& career, int grid, const Ids& carried, int attempt) {
    return drawGrid(career.rivals, grid - 1, carried, {career.met.begin(), career.met.end()},
                    bits(career.seed) ^ bits(seasonsDone(career) * 7919) ^
                        bits(std::int64_t{attempt} * 104729));
}

Ids firstOf(const Ids& ids, int n) {
    return {ids.begin(), ids.begin() + std::min(static_cast<std::ptrdiff_t>(n), std::ssize(ids))};
}

/// What a season's races start from: the series' grid. The same series keeps the player's; who ran the last
/// one with fewer cars than its own runs this one as many short
RaceSettings raceSettingsFor(const Series& series, const Season* before) {
    RaceSettings out = before != nullptr ? before->race : RaceSettings{};
    int grid = series.grid;
    if (const Series* was = before != nullptr ? seriesOf(before->series) : nullptr; was != nullptr)
        grid = was->id == series.id ? before->race.grid
                                    : series.grid - std::max(0, was->grid - before->race.grid);
    out.grid = std::max(kSmallestGrid, std::min({series.grid, grid, kLargestGrid}));
    return out;
}

void follow(Season& season, const Series& series, std::optional<double> skill) {
    season.followingSkill = followingSkill(series.skill, skill.value_or(firstSkill(series.skill)));
    season.race.following = true;
    season.race.level = levelUnder(series.skill, *season.followingSkill);
}

bool settleSeason(Season& season) {
    const Series* series = seriesOf(season.series);
    if (!season.race.following || series == nullptr)
        return false;
    if (!season.followingSkill) {
        season.followingSkill = followingSkill(series->skill, skillFor(series->skill, season.race.level));
        season.race.level = levelUnder(series->skill, *season.followingSkill);
        return true;
    }
    // Both are always kept together here: a version that knows the series but not this chose a level
    if (series->released &&
        season.race.level !=
            levelUnder(series->skill, followingSkill(series->skill, *season.followingSkill))) {
        season.race.following = false;
        return true;
    }
    return false;
}

/// The rivals' own
std::vector<double> gridPaces(const Career& career, const Season& season) {
    std::vector<double> out;
    for (const std::string& id : season.grid)
        if (const Rival* rival = career.rival(id))
            out.push_back(rival->pace());
    return out;
}

bool setSkill(Career& career, const Series& series, int skill, double now) {
    Season& season = *career.season;
    const Level level = levelUnder(series.skill, skill);
    if (season.followingSkill == skill && season.race.level == level)
        return false;
    season.followingSkill = skill;
    season.race.level = level;
    career.updatedAt = now;
    return true;
}

/// Those counted on that round
int retriesOn(const Season& season, int round) {
    return season.retries && season.retriesFor.value_or(round) == round ? std::max(0, *season.retries) : 0;
}

} // namespace

std::optional<int> Season::nextRound() const {
    if (!started)
        return std::nullopt;
    const auto open = std::ranges::find_if(rounds, [](const auto& round) { return !round; });
    return open != rounds.end() ? std::optional(static_cast<int>(open - rounds.begin())) : std::nullopt;
}

std::optional<int> Season::latestRound() const {
    if (!started)
        return std::nullopt;
    const int last = nextRound().value_or(static_cast<int>(rounds.size())) - 1;
    if (last < 0 || std::ranges::any_of(
                        rounds.begin() + last + 1, rounds.end(), [](const auto& r) { return r.has_value(); }))
        return std::nullopt;
    return last;
}

const Rival* Career::rival(std::string_view rivalId) const {
    const auto found = std::ranges::find(rivals, rivalId, &Rival::id);
    return found != rivals.end() ? &*found : nullptr;
}

std::vector<Standing> standingsOf(const Season& season) {
    std::vector<Standing> rows;
    const auto row = [&](std::string_view who) -> Standing& {
        const auto found = std::ranges::find(rows, who, &Standing::who);
        return found != rows.end() ? *found : rows.emplace_back(Standing{.who = std::string(who)});
    };
    row(kMe);
    for (const std::string& id : season.grid)
        row(id);
    for (const std::optional<RoundResult>& round : season.rounds) {
        if (!round)
            continue;
        for (const RoundLine& line : round->lines) {
            Standing& r = row(line.who);
            r.points += line.points;
            r.starts++;
            if (line.out)
                continue;
            r.wins += line.place == 1 ? 1 : 0;
            r.podiums += line.place <= 3 ? 1 : 0;
            r.best = std::min(r.best, line.place);
        }
    }
    std::ranges::stable_sort(rows, [](const Standing& a, const Standing& b) {
        const auto key = [](const Standing& s) {
            return std::tuple(-s.points, -s.wins, -s.podiums, s.best, s.who != kMe);
        };
        return key(a) < key(b);
    });
    return rows;
}

int placeOf(std::span<const Standing> standings, std::string_view who) {
    const auto found = std::ranges::find(standings, who, &Standing::who);
    return found != standings.end() ? static_cast<int>(found - standings.begin()) + 1 : 0;
}

int promotionPlaces(const Series& series, int grid) {
    return std::max(1,
                    static_cast<int>(js::round(static_cast<double>(series.promoteTop * grid) / series.grid)));
}

double fieldSkill(int seriesSkill, const RaceSettings& race, std::optional<double> following) {
    return race.following && following ? followingSkill(seriesSkill, *following)
                                       : skillFor(seriesSkill, race.level);
}

double mulliganBonus(int allowed) {
    return std::max(0, kMostMulligans - allowed) * 300.0;
}

SeasonScore seasonScore(const Season& season, bool promoted) {
    const std::vector<Standing> rows = standingsOf(season);
    const int place = placeOf(rows, kMe);
    SeasonScore out;
    for (const std::optional<RoundResult>& round : season.rounds)
        out.races += round ? round->score : 0.0;
    out.championship = std::max(0, season.race.grid + 1 - place) * 400.0;
    out.points = rows.at(static_cast<std::size_t>(place - 1)).points * 20.0;
    out.objectives = objectivesDone(season) * 2000.0;
    out.firstClear = promoted && season.attempt == 1 ? 10000.0 : 0.0;
    out.mulligans = mulliganBonus(season.settings.mulligans);
    out.multiplier = std::max(3, 7 - season.attempt);
    out.score =
        (out.races + out.championship + out.points + out.objectives + out.firstClear + out.mulligans) *
        out.multiplier;
    return out;
}

void settle(Career& career) {
    if (career.season)
        settleSeason(*career.season);
}

std::optional<Season> newSeason(const Career& career, std::string_view seriesId, const Content& content,
                                int attempt, const Season* before) {
    const Series* series = seriesOf(seriesId);
    if (series == nullptr || !canBeRaced(*series, content))
        return std::nullopt;
    std::optional<Season> settled;
    if (before != nullptr) {
        settled = *before;
        settleSeason(*settled);
        before = &*settled;
    }
    const auto [calendar, cars] = contentOf(*series, content);
    const bool again = before != nullptr && before->series == seriesId;
    Season out;
    out.series = seriesId;
    out.attempt = attempt;
    out.race = raceSettingsFor(*series, before);
    if (before != nullptr) {
        out.carried = attempt > 1 ? before->grid : before->carried;
        out.settings.length = before->settings.length;
        out.settings.mulligans = before->settings.mulligans;
    }
    out.grid = drawnGrid(career, out.race.grid, out.carried, attempt);
    if (again)
        std::ranges::copy_if(before->settings.circuits, std::back_inserter(out.settings.circuits),
                             [&calendar = calendar](const std::string& id) { return has(calendar, id); });
    if (out.settings.circuits.size() < 3)
        out.settings.circuits =
            firstOf(calendar, roundsFor(out.settings.length, static_cast<int>(calendar.size())));
    out.settings.car =
        before != nullptr && has(cars, before->settings.car) ? before->settings.car : cars.front();
    if (out.race.following)
        follow(out, *series, again ? before->followingSkill : std::nullopt);
    return out;
}

std::optional<Career> newCareer(Discipline discipline, std::string_view series, const Content& content,
                                std::int64_t seed, double now) {
    const std::vector<const Series*> open = startingSeries(discipline, content);
    if (std::ranges::find(open, series, &Series::id) == open.end())
        return std::nullopt;
    const auto digits = [](std::int64_t x) {
        std::string out;
        do
            out.insert(out.begin(), "0123456789abcdefghijklmnopqrstuvwxyz"[x % 36]);
        while ((x /= 36) > 0);
        return out;
    };
    Career out;
    out.id = 'c' + digits(seed) + digits(static_cast<std::int64_t>(now));
    out.discipline = discipline;
    out.seed = seed;
    out.startedAt = out.updatedAt = now;
    out.rivals = makeRivals(seed);
    out.season = newSeason(out, series, content, 1, nullptr);
    if (!out.season)
        return std::nullopt;
    follow(*out.season, *seriesOf(series), std::nullopt);
    for (const Series* s : open)
        out.choices.push_back(s->id);
    return out;
}

bool chooseSeries(Career& career, std::string_view series, const Content& content, double now) {
    if ((career.season && (career.season->started || career.season->series == series)) ||
        !has(career.choices, series))
        return false;
    const bool first = career.history.empty();
    std::optional<Season> season =
        newSeason(career, series, content, 1, !first && career.lastSeason ? &*career.lastSeason : nullptr);
    if (!season)
        return false;
    if (first && career.season && career.season->race.following && !season->race.following)
        follow(*season, *seriesOf(series), std::nullopt);
    career.season = std::move(season);
    career.updatedAt = now;
    return true;
}

bool changeSeason(Career& career, const SeasonChange& change, const Content& content, double now) {
    if (!career.season || career.season->started)
        return false;
    const Series* series = seriesOf(career.season->series);
    if (series == nullptr)
        return false;
    const auto [calendar, cars] = contentOf(*series, content);
    // Nothing of it is there any more
    if (cars.empty())
        return false;
    SeasonSettings& settings = career.season->settings;
    settings.length = change.length.value_or(settings.length);
    settings.mulligans = std::clamp(change.mulligans.value_or(settings.mulligans), 0, kMostMulligans);
    settings.car = change.car.value_or(settings.car);
    if (!has(cars, settings.car))
        settings.car = cars.front();
    const int rounds = roundsFor(settings.length, static_cast<int>(calendar.size()));
    const Ids wanted = change.circuits ? *change.circuits
                       : change.length ? firstOf(calendar, rounds)
                                       : settings.circuits;
    // The player's own first, then the calendar's, up to the season's length
    Ids circuits;
    for (const Ids* from : {&wanted, &calendar})
        for (const std::string& id : *from)
            if (std::ssize(circuits) < rounds && has(calendar, id) && !has(circuits, id))
                circuits.push_back(id);
    settings.circuits = std::move(circuits);
    career.updatedAt = now;
    return true;
}

bool changeRace(Career& career, const RaceChange& change, double now) {
    if (!career.season)
        return false;
    settle(career);
    Season& season = *career.season;
    const Series* series = seriesOf(season.series);
    if (series == nullptr)
        return false;
    RaceSettings& race = season.race;
    const Level was = race.level;
    race.length = change.length.value_or(race.length);
    race.level = change.level.value_or(race.level);
    race.damage = change.damage.value_or(race.damage);
    race.qualifying = change.qualifying.value_or(race.qualifying);
    if (change.following.value_or(!change.level && race.following))
        follow(season, *series, season.followingSkill.value_or(skillFor(series->skill, was)));
    else
        race.following = false;
    // Under way its drivers are drawn
    const int grid = season.started
                         ? race.grid
                         : std::max(kSmallestGrid,
                                    std::min({kLargestGrid, series->grid, change.grid.value_or(race.grid)}));
    if (grid != race.grid) {
        race.grid = grid;
        season.grid = drawnGrid(career, grid, season.carried, season.attempt);
    }
    career.updatedAt = now;
    return true;
}

bool startSeason(Career& career, const LapLength& lapLength, double now) {
    if (!career.season || career.season->started)
        return false;
    Season& season = *career.season;
    const Series* series = seriesOf(season.series);
    if (series == nullptr)
        return false;
    int laps = 0;
    for (const std::string& track : season.settings.circuits) {
        const double lap = lapLength ? lapLength(track) : 0.0;
        laps += lapsFor(*series, season.race.length, std::isfinite(lap) && lap > 0.0 ? lap : kUsualLap);
    }
    season.objectives = drawObjectives(
        bits(career.seed) ^ bits(seasonsDone(career) * 31) ^ bits(season.attempt), season.race.grid,
        static_cast<int>(season.settings.circuits.size()), series->last, season.race.qualifying > 0, laps);
    career.choices.clear();
    for (const std::string& id : season.grid)
        if (!has(career.met, id))
            career.met.push_back(id);
    season.started = true;
    season.rounds.assign(season.settings.circuits.size(), std::nullopt);
    season.mulligansUsed = 0;
    season.secondScoring = true;
    career.updatedAt = now;
    return true;
}

Conditions roundConditions(const Career& career, std::string_view seriesId, int round, bool night) {
    SeededChance chance(bits(career.seed) ^ bits(seasonsDone(career) * 7349) ^
                        bits((std::int64_t{round} + 1) * 1597) ^ bits(std::ssize(seriesId) * 31));
    const Series* series = seriesOf(seriesId);
    const bool wet = series != nullptr && series->allWeather;
    const double w = chance();
    Conditions out;
    out.weather = wet && w < 0.12          ? WeatherKind::LightRain
                  : w < (wet ? 0.3 : 0.15) ? WeatherKind::Overcast
                                           : WeatherKind::Clear;
    constexpr std::array<std::string_view, 5> kDays{"morning", "noon", "afternoon", "afternoon",
                                                    "golden_hour"};
    out.time = night ? "night" : kDays.at(static_cast<std::size_t>(chance() * kDays.size()));
    return out;
}

std::optional<TestPlace> testPlace(const Season& season) {
    const int round = season.nextRound().value_or(0);
    if (round >= std::ssize(season.settings.circuits))
        return std::nullopt;
    return TestPlace{season.settings.circuits[static_cast<std::size_t>(round)], round};
}

const TestDay* testOf(const Season& season, std::string_view track, std::string_view car) {
    const auto found = std::ranges::find_if(
        season.tests, [&](const TestDay& t) { return t.track == track && t.car == car; });
    return found != season.tests.end() ? &*found : nullptr;
}

bool addTestDay(Career& career, const TestDay& day, double now) {
    if (!career.season || day.laps <= 0)
        return false;
    std::vector<TestDay>& tests = career.season->tests;
    const auto had = std::ranges::find_if(
        tests, [&](const TestDay& t) { return t.track == day.track && t.car == day.car; });
    if (had == tests.end()) {
        tests.push_back(day);
    } else {
        had->laps += day.laps;
        if (day.best)
            had->best = std::min(*day.best, had->best.value_or(*day.best));
        if (day.aim)
            had->aim = day.aim;
        if (day.cleanLaps)
            had->cleanLaps = had->cleanLaps.value_or(0) + *day.cleanLaps;
    }
    career.updatedAt = now;
    return true;
}

std::optional<TestAim> testAim(const Career& career, double usual, double base) {
    const Series* series = career.season ? seriesOf(career.season->series) : nullptr;
    if (series == nullptr || !(usual > 0.0) || !(base > 0.0))
        return std::nullopt;
    const Season& season = *career.season;
    const double skill = fieldSkill(series->skill, season.race, season.followingSkill);
    std::vector<double> paces = gridPaces(career, season);
    for (double& pace : paces)
        pace = fieldPace(skill, pace);
    const std::optional<double> pace =
        promotedPace(std::move(paces), promotionPlaces(*series, season.race.grid));
    if (!pace)
        return std::nullopt;
    return TestAim{lapAt(usual, base, *pace), skill};
}

bool followTest(Career& career, std::string_view track, std::string_view car, const TestAim& aim, double base,
                double now) {
    Career settled = career;
    settle(settled);
    const Series* series = settled.season ? seriesOf(settled.season->series) : nullptr;
    if (series == nullptr)
        return false;
    const Season& season = *settled.season;
    if (!season.race.following ||
        std::ranges::any_of(season.rounds, [](const auto& r) { return r.has_value(); }) ||
        season.settings.circuits.empty() || track != season.settings.circuits.front() ||
        car != season.settings.car)
        return false;
    const TestDay* day = testOf(season, track, car);
    const std::optional<double> pace =
        promotedPace(gridPaces(settled, season), promotionPlaces(*series, season.race.grid));
    if (day == nullptr || !day->best || !(*day->best > 0.0) || !(aim.lap > 0.0) || !pace)
        return false;
    const bool moved = setSkill(
        settled, *series, skillFromTest(series->skill, {*day->best, aim.lap, aim.skill, *pace, base}), now);
    career = std::move(settled);
    return moved;
}

std::optional<Calibration> calibrationOf(const Season& season) {
    const Series* series = seriesOf(season.series);
    if (series == nullptr)
        return std::nullopt;
    const TestDay* day = season.settings.circuits.empty()
                             ? nullptr
                             : testOf(season, season.settings.circuits.front(), season.settings.car);
    // From before clean laps were counted: its best is one at least
    const int clean = day != nullptr ? std::max(day->cleanLaps.value_or(0), day->best ? 1 : 0) : 0;
    const auto raced = std::ranges::count_if(season.rounds, [](const auto& r) { return r.has_value(); });
    return Calibration{season.race.following, fieldSkill(series->skill, season.race, season.followingSkill),
                       season.race.level, knownFrom(clean, static_cast<int>(raced))};
}

std::optional<RacePlan> racePlan(const Career& saved, const LapLength& lapLength,
                                 const std::string& playerCode) {
    if (!saved.season)
        return std::nullopt;
    Season season = *saved.season;
    settleSeason(season);
    const std::optional<int> round = season.nextRound();
    const Series* series = seriesOf(season.series);
    if (!round || series == nullptr || *round >= std::ssize(season.settings.circuits))
        return std::nullopt;
    RacePlan out;
    out.round = *round;
    out.track = season.settings.circuits[static_cast<std::size_t>(*round)];
    out.laps = lapsFor(*series, season.race.length, lapLength(out.track));
    out.stops = stopsFor(*series, season.race.length, out.laps);
    out.skill = fieldSkill(series->skill, season.race, season.followingSkill);
    out.following = season.race.following && season.followingSkill;
    out.damage = season.race.damage;
    out.qualifying = season.race.qualifying;
    out.car = season.settings.car;
    for (const std::string& id : season.grid)
        if (const Rival* rival = saved.rival(id))
            out.drivers.push_back({id, rival->codeAgainst(playerCode)});
    return out;
}

bool recordRound(Career& career, const RacePlan& plan, const RaceOutcome& outcome, double now) {
    if (!career.season || career.season->nextRound() != plan.round)
        return false;
    Season& season = *career.season;
    const Series* series = seriesOf(season.series);
    if (series == nullptr)
        return false;
    RoundResult result;
    const RaceOutcome::Line* me = nullptr;
    std::optional<double> fastest;
    for (const RaceOutcome::Line& line : outcome.lines) {
        std::string who(kMe);
        if (line.player) {
            me = me == nullptr ? &line : me;
        } else {
            const auto driver = std::ranges::find(plan.drivers, line.code, &RacePlan::Driver::code);
            if (driver == plan.drivers.end())
                continue;
            who = driver->id;
        }
        if (!line.out && line.best.value_or(0.0) != 0.0 && (!fastest || *line.best < *fastest)) {
            fastest = line.best;
            result.fastestLap = line.player;
        }
        result.lines.push_back({std::move(who), line.place, line.out ? 0 : pointsFor(line.place), line.out});
    }
    result.track = plan.track;
    result.laps = outcome.laps;
    result.lapsLed = outcome.lapsLed;
    result.place = me != nullptr ? me->place : season.race.grid;
    result.grid = me != nullptr ? me->grid.value_or(season.race.grid) : season.race.grid;
    result.lapsDone = me != nullptr ? me->laps.value_or(0) : 0;
    result.penalty = me != nullptr ? me->penalty : 0.0;
    result.out = me == nullptr || me->out;
    result.points = result.out ? 0 : pointsFor(result.place);
    if (season.secondScoring) {
        if (outcome.cleanLaps && *outcome.cleanLaps >= 0)
            result.cleanLaps = std::min(*outcome.cleanLaps, result.lapsDone);
        if (outcome.meanPlace && *outcome.meanPlace >= 1.0)
            result.meanPlace = js::round(*outcome.meanPlace * 100.0) / 100.0;
        if (outcome.incidents && *outcome.incidents >= 0)
            result.incidents = outcome.incidents;
        result.realism = outcome.realism;
        result.retries = retriesOn(season, plan.round);
        if (plan.following)
            result.skill = plan.skill;
        RaceSettings race = season.race;
        race.qualifying = plan.qualifying;
        race.damage = plan.damage;
        race.following = plan.following;
        const RaceScore score = secondScore(result, race, series->skill, result.skill);
        result.score = score.score;
        result.multiplier = score.multiplier;
        result.parts = score.parts;
    } else {
        const RaceScore score = firstScore(result, season.race);
        result.score = score.score;
        result.multiplier = score.multiplier;
    }
    season.rounds[static_cast<std::size_t>(plan.round)] = std::move(result);
    season.retries.reset();
    season.retriesFor.reset();
    season.racing.reset();
    career.updatedAt = now;
    return true;
}

bool followRace(Career& career, const RacePlan& plan, const RacePace& pace, double now) {
    const Series* series = career.season ? seriesOf(career.season->series) : nullptr;
    if (series == nullptr || !plan.following || !career.season->race.following)
        return false;
    const std::optional<double> own = medianOf(gridPaces(career, *career.season));
    return own && setSkill(career, *series,
                           skillFromRace(series->skill, static_cast<int>(plan.skill), *own, pace), now);
}

bool retireFromRound(Career& career, const RacePlan& plan, double now) {
    // As it would likely have ended: the quicker first, with some luck in it
    SeededChance chance(bits(career.seed) ^ bits(std::int64_t{plan.round} * 2654435761) ^
                        bits(seasonsDone(career) * 97));
    struct Likely {
        std::string code;
        double rank;
    };
    std::vector<Likely> order;
    for (const RacePlan::Driver& driver : plan.drivers) {
        const Rival* rival = career.rival(driver.id);
        order.push_back({driver.code, (rival != nullptr ? rival->rating : 0.5) + (chance() - 0.5) * 0.5});
    }
    std::ranges::stable_sort(order, std::greater{}, &Likely::rank);
    RaceOutcome outcome;
    outcome.laps = plan.laps;
    for (const Likely& driver : order)
        outcome.lines.push_back(
            {.code = driver.code, .place = static_cast<int>(outcome.lines.size()) + 1, .laps = plan.laps});
    outcome.lines.push_back({.code = {},
                             .player = true,
                             .place = static_cast<int>(outcome.lines.size()) + 1,
                             .out = true,
                             .laps = 0});
    return recordRound(career, plan, outcome, now);
}

bool markStarted(Career& career, int round, double now) {
    if (!career.season || career.season->nextRound() != round)
        return false;
    settle(career);
    Season& season = *career.season;
    if (season.retriesFor.value_or(round) != round) {
        season.retries.reset();
        season.retriesFor.reset();
    }
    season.racing = round;
    career.updatedAt = now;
    return true;
}

bool spendMulligan(Career& career, double now) {
    if (!career.season || career.season->mulligansUsed >= career.season->settings.mulligans)
        return false;
    Season& season = *career.season;
    season.mulligansUsed++;
    season.racing.reset();
    if (const std::optional<int> round = season.nextRound(); season.secondScoring && round) {
        season.retries = retriesOn(season, *round) + 1;
        season.retriesFor = round;
    }
    career.updatedAt = now;
    return true;
}

bool retryRound(Career& career, double after, double now) {
    if (!career.season)
        return false;
    Season& season = *career.season;
    const std::optional<int> last = season.latestRound();
    if (!season.secondScoring || season.racing || season.mulligansUsed >= season.settings.mulligans || !last)
        return false;
    std::optional<RoundResult>& round = season.rounds[static_cast<std::size_t>(*last)];
    season.mulligansUsed++;
    season.retries = std::max(0, round->retries.value_or(0)) + 1;
    season.retriesFor = last;
    // The others as they were for it
    if (const Series* series = seriesOf(season.series);
        series != nullptr && season.race.following && round->skill) {
        season.followingSkill = round->skill;
        season.race.level = levelUnder(series->skill, *round->skill);
    }
    round.reset();
    career.updatedAt = std::max(now, after + 1.0);
    return true;
}

std::optional<SeasonEnd> endSeason(Career& career, const Content& content, double now) {
    if (!career.season || !career.season->started || career.season->nextRound())
        return std::nullopt;
    const Series* series = seriesOf(career.season->series);
    if (series == nullptr)
        return std::nullopt;
    Season season = std::move(*career.season);
    career.season.reset();
    const std::vector<Standing> rows = standingsOf(season);
    const int place = placeOf(rows, kMe);
    const Standing& me = rows.at(static_cast<std::size_t>(place - 1));
    const int places = promotionPlaces(*series, season.race.grid);
    const bool promoted = place <= places;

    SeasonRecord record;
    record.series = season.series;
    record.attempt = season.attempt;
    record.car = season.settings.car;
    record.place = place;
    record.points = me.points;
    record.promoted = promoted;
    record.secondScoring = season.secondScoring;
    record.objectivesDone = objectivesDone(season);
    record.objectivesTotal = static_cast<int>(season.objectives.size());
    record.mulligansUsed = season.mulligansUsed;
    record.rounds = static_cast<int>(season.rounds.size());
    record.wins = me.wins;
    record.podiums = me.podiums;
    record.endedAt = now;
    record.archive = SeasonRecord::Archive{};
    SeasonRecord::Archive& archive = *record.archive;
    archive.circuits = season.settings.circuits;
    archive.rounds = season.rounds;
    archive.standings = rows;
    for (const Objective& objective : season.objectives)
        archive.objectives.push_back({objective, progressOf(objective, season).done});
    archive.parts = seasonScore(season, promoted);
    archive.race = season.race;
    record.score = archive.parts.score;
    // The best of the others move up too, where there is a step
    if (promoted && !series->last)
        for (const Standing& row : rows)
            if (row.who != kMe && std::ssize(archive.alongside) < std::min(3, places))
                archive.alongside.push_back(row.who);

    career.history.push_back(record);
    career.score += record.score;
    career.choices.clear();
    SeasonEnd::Outcome outcome{};
    if (promoted) {
        if (!series->last)
            for (const Series* next : promotionChoices(*series, content))
                career.choices.push_back(next->id);
        outcome = career.choices.empty() ? SeasonEnd::Outcome::Complete : SeasonEnd::Outcome::Promoted;
        if (career.choices.empty())
            career.status = Career::Status::Complete;
        season.carried = archive.alongside;
        career.lastSeason = std::move(season);
    } else if (season.attempt < kMostAttempts) {
        outcome = SeasonEnd::Outcome::Retry;
        career.season = newSeason(career, season.series, content, season.attempt + 1, &season);
    } else {
        outcome = SeasonEnd::Outcome::Over;
        career.status = Career::Status::Over;
    }
    career.updatedAt = now;
    return SeasonEnd{std::move(record), outcome};
}

} // namespace lcd::career
