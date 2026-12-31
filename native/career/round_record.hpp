#pragma once

#include "career/career.hpp"

#include <optional>
#include <string>
#include <vector>

/// A round's result on its way into the career, and back out of it for another try (the web's
/// `career-record.ts`)
namespace lcd::career {

/// For the cards after the race
struct RoundSummary {
    std::string career;
    std::string series;
    int round = 0;
    int rounds = 0;
    RoundResult result{};
    /// The others' skill before and after, where the race gave a pace to follow
    std::optional<std::pair<double, double>> skill{};
    std::vector<Standing> before{};
    std::vector<Standing> after{};
    int promoted = 0;
};

/// The last round ends the season at once. Another try at it starts from here, as long as the career is the
/// one that was made then. Never saved
struct RetryBase {
    int round = 0;
    Career career{};
    double endedAt = 0.0;
};

struct Recorded {
    RoundSummary round{};
    /// After the last round
    std::optional<SeasonEnd> season{};
    std::optional<RetryBase> base{};
};
/// None when it isn't the next round's; nothing is changed then
/// @param pace none for no change of the others' skill
std::optional<Recorded> fileRound(Career& career, const RacePlan& plan, const RaceOutcome& outcome,
                                  const std::optional<RacePace>& pace, const Content& content, double now);
/// Given up without a mulligan
std::optional<Recorded> fileRetirement(Career& career, const RacePlan& plan, const Content& content,
                                       double now);

struct RetryOffer {
    /// Mulligans; with none it can't be taken
    int left = 0;
    int retries = 0;
    /// What the multiplier would keep
    double share = 0.0;
};
/// Of the round just raced. None in the first scoring, or once the player went on
std::optional<RetryOffer> retryOffer(const RoundSummary& summary, const Career& career,
                                     const RetryBase* base);
bool takeRetry(Career& career, const RoundSummary& summary, const RetryBase* base, double now);

} // namespace lcd::career
