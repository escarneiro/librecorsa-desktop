#pragma once

#include "app/career_pages.hpp"
#include "app/content_downloads.hpp"

#include <QObject>

#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>

namespace lcd {

/// The careers and what their screens show and ask for (the web's `useCareerDrive.ts` and `CareerScreen.tsx`
/// without the drive itself). In QML as `scene.career`; its pages are `CareerPages`'.
class CareerModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap hub READ hub NOTIFY changed)
    /// The career that is open; empty while all of them are listed
    Q_PROPERTY(QVariantMap career READ career NOTIFY changed)
    /// What just ended: {kind: "race" or "season", ...}, of the career that is open; empty for nothing
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    /// A round that was left before its flag, and has to be settled first: {left}
    Q_PROPERTY(QVariantMap unfinished READ unfinished NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    /// Something is there that the screen should open for, as the program starts
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)
    /// A round or test day was asked for, and its car or circuit is being loaded
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    /// Why the last one asked for couldn't be driven, "" when it could
    Q_PROPERTY(QString trouble READ trouble NOTIFY loadingChanged)

public:
    using QObject::QObject;

    /// The careers kept in this folder, or none that are kept
    void useFolder(const std::optional<std::filesystem::path>& folder);
    void setPages(const career::Installed& here, const GameContent* content, const std::string& playerCode,
                  const Catalogue* offered = nullptr);
    /// Where what a round is missing is downloaded from
    /// `ask` asks the server for its catalogue, as the career opens
    void setDownloads(ContentDownloads* downloads, std::function<void()> ask);
    /// How the downloads of these packages go: {state ("", "queued", "downloading", "checking", "failed"),
    /// progress 0 to 1 over all of them, error}
    Q_INVOKABLE QVariantMap downloading(const QStringList& packages) const;
    /// Downloads them (what a round is missing), or stops them
    Q_INVOKABLE void download(const QStringList& packages);
    Q_INVOKABLE void cancelDownload(const QStringList& packages);

    career::CareerSave& save() { return file_ ? file_->save() : loose_; }
    const CareerPages& pages() const { return pages_; }
    /// The save has changed
    void commit();
    /// The round just raced, and the season it ended: for its screen, which `askScreen` opens
    void add(career::Recorded recorded);
    /// The round under way was left: to be settled there
    void leave(const std::string& careerId, const career::RacePlan& plan);

    void askScreen() { emit screenAsked(); }
    void setLoading(bool loading, const QString& trouble = {});
    /// It is driven: the screen goes
    void drives();

    QVariantMap hub() const { return hub_; }
    QVariantMap career() const { return career_; }
    QVariantMap summary() const { return summary_; }
    QVariantMap unfinished() const { return unfinishedPage_; }
    bool loading() const { return loading_; }
    QString trouble() const { return trouble_; }
    bool waiting() const { return left_ || !summaries_.empty() || shown_; }
    QString status() const { return pages_.status(file_ ? file_->save() : loose_); }

    /// The screen opens: on the career that was open last
    Q_INVOKABLE void enter();
    /// It closes. A season's last round can't be raced again afterwards
    Q_INVOKABLE void exit();
    /// "" for all careers
    Q_INVOKABLE void show(const QString& id);

    Q_INVOKABLE QVariantList starts(int discipline) const;
    Q_INVOKABLE bool begin(int discipline, const QString& series);
    Q_INVOKABLE void remove(const QString& id);
    /// {length, circuits, mulligans, car}
    Q_INVOKABLE void changeSeason(const QVariantMap& change);
    /// {length, ai, damage, grid, qualifying}
    Q_INVOKABLE void changeRace(const QVariantMap& change);
    Q_INVOKABLE bool startSeason();
    Q_INVOKABLE void chooseSeries(const QString& id);
    Q_INVOKABLE QVariantMap series(const QString& id) const;
    Q_INVOKABLE QVariantMap round(int round) const;
    /// @param id a career, "" for the open one
    Q_INVOKABLE QVariantMap pastSeason(int season, const QString& id = {}) const;

    Q_INVOKABLE void closeSummary();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void settle(bool mulligan);

    Q_INVOKABLE void race();
    Q_INVOKABLE void testDay();
    /// Out of the career, in a season's car on its last circuit: a race, or alone
    Q_INVOKABLE void keepRacing(const QString& car, const QString& circuit, bool race) {
        emit outAsked(car, circuit, race);
    }

    /// One of the states that tools/career-states.ts writes, for pictures and trials
    /// @return why it can't be shown, "" when it is
    QString showState(const std::filesystem::path& file, const std::string& id);
    /// What its screens show then: {tab, season, hub}
    Q_INVOKABLE QVariantMap stateView() const { return stateView_; }

signals:
    /// A download's progress changed: `downloading` has news
    void downloadsChanged();
    void changed();
    void loadingChanged();
    void driven();
    /// The screen should open, for `unfinished` or a summary
    void screenAsked();
    void raceAsked(const std::string& career);
    void testAsked(const std::string& career);
    void outAsked(const QString& car, const QString& circuit, bool race);
    /// They couldn't be written
    void failed(const QString& why);

private:
    struct Unfinished {
        std::string career;
        career::RacePlan plan;
    };
    struct Ended {
        std::string career;
        career::SeasonEnd season;
    };
    using Summary = std::variant<career::RoundSummary, Ended>;

    career::Career* open() { return save().find(open_); }
    /// Leaves the save as it is where `change` does nothing
    template <typename Change> void change(Change&& change);
    const career::RetryBase* baseOf(const std::string& id) const;
    void refresh();

    std::optional<career::CareerFile> file_;
    career::CareerSave loose_;
    CareerPages pages_;
    std::string code_ = "DRV";
    std::string open_;
    std::deque<Summary> summaries_;
    /// By career: another can be raced while one's last round still waits
    std::map<std::string, career::RetryBase> bases_;
    std::optional<Unfinished> left_;
    QVariantMap hub_;
    QVariantMap career_;
    QVariantMap summary_;
    QVariantMap unfinishedPage_;
    QVariantMap stateView_;
    /// By `showState`
    bool shown_ = false;
    bool loading_ = false;
    QString trouble_;
    ContentDownloads* downloads_ = nullptr;
    std::function<void()> askServer_;
};

} // namespace lcd
