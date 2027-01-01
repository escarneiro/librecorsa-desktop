#include "app/career_drive.hpp"

#include "app/career_model.hpp"
#include "app/career_pages.hpp"
#include "career/career_view.hpp"
#include "content/player_settings.hpp"
#include "sim/lap_recording.hpp"

#include <QDateTime>

#include <algorithm>
#include <utility>

namespace lcd {

using namespace career;

namespace {

double now() {
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

int levelOf(std::string_view realism) {
    const auto found = std::ranges::find(kRealismOrder, realism);
    return static_cast<int>((found != kRealismOrder.end() ? found : kRealismOrder.end() - 1) -
                            kRealismOrder.begin());
}

QString placed(double place) {
    return QStringLiteral("P") + figure(place, 3);
}

/// This race's part of an objective
QString raceText(const LivePanel::Aim& aim) {
    using Kind = Objective::Kind;
    if (!aim.race)
        return QStringLiteral("not yet");
    const double value = *aim.race;
    switch (aim.objective.kind) {
    case Kind::PoleThreat:
    case Kind::QualifyPro:
    case Kind::PodiumThreat:
    case Kind::Consistent:
        return placed(value);
    case Kind::LeadTheCharge:
        return figure(value, 0) + (value == 1.0 ? QStringLiteral(" lap led") : QStringLiteral(" laps led"));
    case Kind::PutInTheWork:
        return figure(value, 0) + QStringLiteral("%");
    case Kind::CleanRacer:
        return value > 0.0 ? QStringLiteral("clean so far") : QStringLiteral("penalised");
    case Kind::FastestLap:
        return value > 0.0 ? QStringLiteral("yours") : QStringLiteral("not yours");
    }
    return {};
}

/// The season's, with this race in it
QString seasonText(const LivePanel::Aim& aim) {
    using Kind = Objective::Kind;
    if (!aim.season.value)
        return QStringLiteral("not yet");
    const double value = *aim.season.value;
    switch (aim.objective.kind) {
    case Kind::PoleThreat:
    case Kind::PodiumThreat:
        return QStringLiteral("best ") + placed(value);
    case Kind::QualifyPro:
    case Kind::Consistent:
        return QStringLiteral("avg ") + placed(value);
    case Kind::PutInTheWork:
        return figure(value, 3) + QStringLiteral("%");
    case Kind::CleanRacer:
    case Kind::LeadTheCharge:
    case Kind::FastestLap:
        return figure(value, 3) + QStringLiteral(" of ") + figure(aim.objective.target, 3);
    }
    return {};
}

} // namespace

std::optional<CareerDrive::Place> CareerDrive::placeOf(const Career& career, Mode mode) {
    if (!career.season)
        return std::nullopt;
    const Season& season = *career.season;
    if (mode == Mode::Test) {
        const std::optional<TestPlace> at = testPlace(season);
        return at ? std::optional(Place{season.settings.car, at->track}) : std::nullopt;
    }
    const std::optional<int> next = season.nextRound();
    return next ? std::optional(
                      Place{season.settings.car, season.settings.circuits[static_cast<std::size_t>(*next)]})
                : std::nullopt;
}

CareerDrive::CareerDrive(CareerModel& careers, std::string id, Mode mode, const PlayerSettings& player)
    : careers_(careers), id_(std::move(id)), mode_(mode) {
    const Career& of = *career();
    before_ = *of.season;
    // There is nowhere yet for a player to give a name
    const ShowDriver me = showPlayer({}, player.driverCode, player.driverColour);
    if (races()) {
        plan_ = racePlan(of, lapLengthOf, player.driverCode);
        if (!plan_)
            return;
        drivers_ = driversOf(of, *plan_);
        conditions_ = conditionsOf(of, before_, plan_->round);
        show_ = showOf(of, *plan_, conditions_, me);
        return;
    }
    const std::optional<TestPlace> at = testPlace(before_);
    if (!at)
        return;
    // Dry, as the lap to beat is
    conditions_ = conditionsOf(of, before_, at->round);
    conditions_.weather = WeatherKind::Clear;
    show_ = showOfTestDay(before_, at->round, conditions_, me);
    test_ = {.track = at->track, .car = before_.settings.car};
    if (const TestDay* earlier = testOf(before_, test_.track, test_.car))
        test_.lap = earlier->aim;
}

Career* CareerDrive::career() const {
    return careers_.save().find(id_);
}

RaceSetup CareerDrive::setup(const PlayerSettings& own, std::string_view carClass) const {
    return roundSetup(*plan_, own, carClass);
}

PlayerSettings CareerDrive::day(PlayerSettings own) const {
    own.weather = kWeatherNames[static_cast<std::size_t>(conditions_.weather)];
    own.timeOfDay = conditions_.time;
    own.timeOfDayChosen = true;
    own.timeScale = 0.0;
    own.forecast.clear();
    return own;
}

void CareerDrive::begin(std::string_view realism) {
    // The grid is won in qualifying: from there on
    realism_ = levelOf(realism);
    tally_.seeRealism(realism_);
    if (Career* of = career(); of != nullptr && markStarted(*of, plan_->round, now()))
        careers_.commit();
}

int CareerDrive::mulligansLeft() const {
    const Career* of = career();
    if (of == nullptr || !of->season)
        return 0;
    return std::max(0, of->season->settings.mulligans - of->season->mulligansUsed);
}

bool CareerDrive::canRestart() const {
    return !races() || (!recorded_ && mulligansLeft() > 0);
}

bool CareerDrive::restart() {
    if (!races())
        return true;
    Career* of = career();
    if (recorded_ || of == nullptr || !spendMulligan(*of, now()))
        return false;
    markStarted(*of, plan_->round, now());
    careers_.commit();
    tally_.restart();
    seen_.reset();
    return true;
}

void CareerDrive::see(const std::shared_ptr<const RaceState>& race, std::span<const std::string> codes,
                      std::string_view realism) {
    if (!races() || recorded_)
        return;
    realism_ = levelOf(realism);
    tally_.seeRealism(realism_);
    if (race == nullptr || race == seen_)
        return;
    seen_ = race;
    tally_.see(viewOf(*race, codes), realism_, plan_->laps);
    if (race->phase == RaceState::Phase::Finished && race->closed)
        record(*race, codes);
}

void CareerDrive::record(const RaceState& race, std::span<const std::string> codes) {
    if (!std::ranges::any_of(race.results, &RaceResult::player))
        return;
    RoundTally::Result tally = tally_.result(viewOf(race, codes), race.marks);
    if (!tally.realism)
        tally.realism = realism_;
    recorded_ = true;
    Career* of = career();
    if (of == nullptr)
        return;
    if (std::optional<Recorded> done =
            fileRound(*of, *plan_, outcomeOf(*plan_, race, codes, tally), tally.pace, wholeContent(), now()))
        careers_.add(std::move(*done));
}

void CareerDrive::leave(const RaceState* race, std::span<const std::string> codes) {
    if (!races() || recorded_)
        return;
    if (race != nullptr && race->phase == RaceState::Phase::Finished)
        record(*race, codes);
    if (!recorded_)
        careers_.leave(id_, *plan_);
}

void CareerDrive::lap(double time, bool own) {
    Career* of = career();
    if (races() || of == nullptr || !of->season || !(time > 0.0))
        return;
    addTestDay(*of,
               {.track = test_.track,
                .car = test_.car,
                .laps = 1,
                .best = own ? std::optional(time) : std::nullopt,
                .aim = test_.lap,
                .cleanLaps = own ? 1 : 0},
               now());
    if (own)
        follow();
    careers_.commit();
}

void CareerDrive::usualLap(double time) {
    const Career* of = career();
    if (races() || test_.aim || of == nullptr)
        return;
    test_.aim = testAim(*of, time, 1.0);
    if (!test_.aim)
        return;
    test_.lap = test_.aim->lap;
    // A clean lap may be there from an earlier test day
    follow();
    careers_.commit();
}

void CareerDrive::follow() {
    if (Career* of = career(); of != nullptr && test_.aim)
        followTest(*of, test_.track, test_.car, *test_.aim, 1.0, now());
}

QVariantMap CareerDrive::panel(const RaceState* race, std::span<const std::string> codes) const {
    const Career* of = career();
    if (!races() || recorded_ || of == nullptr || race == nullptr || race->phase == RaceState::Phase::Lights)
        return {};
    const RoundTally::Live tally = tally_.live(viewOf(*race, codes).calls, race->marks);
    const std::optional<LivePanel> live = livePanel(*of, *plan_, liveOf(*of, *plan_, *race, codes, tally));
    if (!live)
        return {};
    const auto word = [](const QString& text, const char* tone) {
        return QVariantMap{{"text", text}, {"tone", QString::fromLatin1(tone)}};
    };
    QVariantList rows;
    const auto row = [&](const QString& label, const QString& value, bool warns) {
        rows.append(QVariantMap{{"label", label}, {"value", value}, {"warns", warns}});
    };
    if (live->stops)
        row(QStringLiteral("Required stops"),
            QStringLiteral("%1 of %2 made").arg(live->stops->second).arg(live->stops->first),
            live->stops->second < live->stops->first);
    if (live->counts) {
        row(QStringLiteral("Clean laps"), QStringLiteral("%1 of %2").arg(tally.cleanLaps).arg(tally.lapsDone),
            false);
        row(QStringLiteral("Incidents"), QString::number(tally.incidents), tally.incidents > 0);
    }
    QVariantList aims;
    for (const LivePanel::Aim& aim : live->objectives)
        aims.append(QVariantMap{
            {"name", objectiveTitle(aim.objective)},
            {"badge", aim.season.done     ? word(QStringLiteral("Done"), "good")
                      : aim.season.failed ? word(QStringLiteral("Missed"), "bad")
                      : aim.season.onPace ? word(QStringLiteral("On pace"), "info")
                                          : word(QStringLiteral("Open"), "neutral")},
            {"line", QStringLiteral("This race: %1 · Season: %2").arg(raceText(aim), seasonText(aim))}});
    const bool promoted = live->standing <= live->promoted;
    return {{"title", QStringLiteral("Round %1 of %2").arg(plan_->round + 1).arg(of->season->rounds.size())},
            {"standing", QStringLiteral("P%1 as it stands").arg(live->standing)},
            {"badge", promoted ? word(QStringLiteral("Top %1 promoted").arg(live->promoted), "good")
                               : word(QStringLiteral("Outside top %1").arg(live->promoted), "warn")},
            {"rows", rows},
            {"aims", aims}};
}

QVariantMap CareerDrive::calibration() const {
    const Career* of = career();
    if (races() || of == nullptr || !of->season)
        return {};
    const std::optional<Calibration> known = calibrationOf(*of->season);
    if (!known || !known->following)
        return {};
    switch (known->known) {
    case Known::Yes:
        return {{"text", QStringLiteral("Calibrated")}, {"tone", "good"}, {"solid", true}};
    case Known::Almost:
        return {{"text", QStringLiteral("Almost calibrated")}, {"tone", "info"}, {"solid", false}};
    case Known::No:
        break;
    }
    return {{"text", QStringLiteral("Drive a clean lap")}, {"tone", "neutral"}, {"solid", false}};
}

std::optional<Championship> CareerDrive::championship(const RaceState& race,
                                                      std::span<const std::string> codes) const {
    if (!races())
        return std::nullopt;
    return championshipAfter(before_, *plan_, race.results, codes, race.closed);
}

} // namespace lcd
