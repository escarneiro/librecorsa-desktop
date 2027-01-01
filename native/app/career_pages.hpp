#pragma once

#include "career/career_file.hpp"
#include "career/catalogue.hpp"
#include "career/round_record.hpp"
#include "content/content_catalogue.hpp"

#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <string>

namespace lcd {

struct GameContent;

/// With so many decimals at the most
QString figure(double n, int most);
QString objectiveTitle(const career::Objective& objective);
/// By its id
QString seriesTitle(const std::string& id);
QString weatherTitle(WeatherKind kind);
QString timeTitle(std::string_view time);

/// The career's screens in words, for QML (the web's `src/components/career`, in English). Cars and circuits
/// that aren't here keep their names and are marked `missing`.
///
/// A car is {title, picture, missing}; a circuit {id, name, layout, country, length, outline: {w, h, d},
/// missing}; a badge {text, tone, icon}; a table {rows: [{place, name, code, colour, number, me, points,
/// wins, podiums, round, move, unranked}], cut, cutText, moves, rounds}.
class CareerPages {
public:
    CareerPages() = default;
    /// @param content outlives this
    /// @param offered the content server's catalogue, when the game may download from it; outlives this too
    CareerPages(const career::Installed& here, const GameContent* content, std::string playerCode,
                const Catalogue* offered = nullptr)
        : here_(here), content_(content), code_(std::move(playerCode)), offered_(offered) {}

    const career::Installed& here() const { return here_; }

    /// All careers: {active: [{id, title, line, discipline, share, progress, score, car}], disciplines: [{id,
    /// title, starts, tops, steps, first, last}], past: [{id, title, badge, line, score, seasons: [...],
    /// last}]}
    QVariantMap hub(const career::CareerSave& save) const;
    /// Where a discipline's careers start: [{id, title, region, meta, places, cars, car, outline}]
    QVariantList starts(career::Discipline discipline) const;

    /// One career's pages: {id, title, score, phase: "preseason", "racing", "done", "choosing" or "finished",
    /// drivable, missing, season, schedule, standings, scoring, choices, end, last, history, ladder}, each
    /// where there is one
    QVariantMap career(const career::Career& career) const;
    /// A round as it left the season: `series`' last season's, or that of a past one. Empty for none
    /// @param skill the others' before and after it, for the race just run
    QVariantMap round(const career::Career& career, const career::Season& season, int round,
                      const std::optional<std::pair<double, double>>& skill = {}) const;
    /// What racing it again costs; empty when it isn't offered
    QVariantMap retry(const std::optional<career::RetryOffer>& offer, int mulligans) const;
    /// A finished season
    /// @param now it has just ended
    QVariantMap pastSeason(const career::Career& career, int season, bool now) const;
    /// A series of the ladder, for its panel
    QVariantMap series(const career::Career& career, const std::string& id) const;
    /// For the title screen's entry
    QString status(const career::CareerSave& save) const;

private:
    QVariantMap car(const std::string& id) const;
    QVariantMap circuit(const std::string& id) const;
    QVariantMap table(const career::Career& career, const std::vector<career::Standing>& now,
                      const std::vector<career::Standing>* before, const career::RoundResult* round,
                      int promoted) const;
    QVariantMap driver(const career::Career& career, const std::string& who) const;
    QVariantMap season(const career::Career& career, const career::Season& season) const;
    QVariantMap raceFields(const career::Season& season) const;
    QVariantMap testDay(const career::Season& season) const;
    QVariantMap missing(const career::Career& career) const;
    QVariantMap nextRace(const career::Career& career, const career::Season& season) const;
    QVariantList schedule(const career::Career& career, const career::Season& season) const;
    QVariantMap standings(const career::Career& career, const career::Season& season) const;
    QVariantMap scoring(const career::Season& season) const;
    QVariantMap history(const career::Career& career) const;
    QVariantMap ladder(const career::Career& career) const;
    QVariantMap path(const career::Career& career, const career::Season& season) const;
    QVariantMap place(const std::optional<std::pair<std::string, std::string>>& carAndTrack) const;
    QVariantMap seriesTile(const career::Series& series) const;

    career::Installed here_;
    const GameContent* content_ = nullptr;
    std::string code_ = "DRV";
    const Catalogue* offered_ = nullptr;
};

} // namespace lcd
