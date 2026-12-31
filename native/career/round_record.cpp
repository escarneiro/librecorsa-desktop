#include "career/round_record.hpp"

#include "career/career_score.hpp"

#include <cmath>
#include <utility>

namespace lcd::career {

namespace {

/// There is something to follow: laps of both, in the race or in qualifying
bool measured(const RacePace& pace) {
    const auto both = [](const std::optional<double>& a, const std::optional<double>& b) {
        return a.value_or(0.0) > 0.0 && b.value_or(0.0) > 0.0;
    };
    return both(pace.player, pace.field) || both(pace.playerQualifying, pace.fieldQualifying);
}

std::optional<Recorded> file(Career& career, Career recorded, const RacePlan& plan,
                             const std::optional<RacePace>& pace, const Content& content, double now) {
    const Series* series = seriesOf(recorded.season->series);
    if (series == nullptr)
        return std::nullopt;
    if (pace)
        followRace(recorded, plan, *pace, now);
    const Season& season = *recorded.season;
    Recorded out;
    out.round.career = career.id;
    out.round.series = season.series;
    out.round.round = plan.round;
    out.round.rounds = static_cast<int>(season.rounds.size());
    out.round.result = *season.rounds[static_cast<std::size_t>(plan.round)];
    if (pace && measured(*pace) && plan.following && season.followingSkill)
        out.round.skill = {plan.skill, *season.followingSkill};
    out.round.before = standingsOf(*career.season);
    out.round.after = standingsOf(season);
    out.round.promoted = promotionPlaces(*series, season.race.grid);
    if (!season.nextRound()) {
        Career before = recorded;
        out.season = endSeason(recorded, content, now);
        if (out.season && before.season->secondScoring)
            out.base = RetryBase{plan.round, std::move(before), recorded.updatedAt};
    }
    career = std::move(recorded);
    return out;
}

/// What another try starts from
const Career* sourceOf(const RoundSummary& summary, const Career& career, const RetryBase* base) {
    if (career.id != summary.career)
        return nullptr;
    const bool fromBase = base != nullptr && base->career.id == career.id && base->round == summary.round &&
                          base->endedAt == career.updatedAt;
    const Career* from = fromBase ? &base->career : &career;
    if (!from->season || from->season->series != summary.series || !from->season->secondScoring ||
        from->season->latestRound() != summary.round ||
        from->season->rounds[static_cast<std::size_t>(summary.round)] != summary.result)
        return nullptr;
    return from;
}

} // namespace

std::optional<Recorded> fileRound(Career& career, const RacePlan& plan, const RaceOutcome& outcome,
                                  const std::optional<RacePace>& pace, const Content& content, double now) {
    Career recorded = career;
    if (!recordRound(recorded, plan, outcome, now))
        return std::nullopt;
    return file(career, std::move(recorded), plan, pace, content, now);
}

std::optional<Recorded> fileRetirement(Career& career, const RacePlan& plan, const Content& content,
                                       double now) {
    Career recorded = career;
    if (!retireFromRound(recorded, plan, now))
        return std::nullopt;
    return file(career, std::move(recorded), plan, std::nullopt, content, now);
}

std::optional<RetryOffer> retryOffer(const RoundSummary& summary, const Career& career,
                                     const RetryBase* base) {
    const Career* from = sourceOf(summary, career, base);
    if (from == nullptr)
        return std::nullopt;
    const int retries = summary.result.retries.value_or(0);
    return RetryOffer{std::max(0, from->season->settings.mulligans - from->season->mulligansUsed), retries,
                      retryShare(retries + 1)};
}

bool takeRetry(Career& career, const RoundSummary& summary, const RetryBase* base, double now) {
    const Career* from = sourceOf(summary, career, base);
    if (from == nullptr)
        return false;
    Career again = *from;
    if (!retryRound(again, career.updatedAt, now))
        return false;
    career = std::move(again);
    return true;
}

} // namespace lcd::career
