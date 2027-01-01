#pragma once

#include "app/content_downloads.hpp"
#include "content/car_livery.hpp"
#include "content/content_browser.hpp"
#include "content/game_content.hpp"
#include "content/lap_file.hpp"
#include "content/player_settings.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace lcd {

/// One of the content browsers for QML (the web's ContentBrowser with CarBrowser's or CircuitBrowser's cards, detail
/// and main action): the lists that `browse` gives, as maps for the screen to draw, and what the player does to them
class BrowserModel : public QObject {
    Q_OBJECT
    /// "cars" or "venues", as the web's count wording
    Q_PROPERTY(QString kind READ kind CONSTANT)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QString sortId READ sortId WRITE setSortId NOTIFY changed)
    /// [{id, label}]
    Q_PROPERTY(QVariantList sorts READ sorts NOTIFY changed)
    // Each list changes only when what it holds does, so that the screen keeps its parts (and the focus in them)
    /// The filter groups shown: [{id, label}]
    Q_PROPERTY(QVariantList filterGroups READ filterGroups NOTIFY filterGroupsChanged)
    /// Each shown group's pick and categories, by its id: {value, options: [{id, label, detail}]}
    Q_PROPERTY(QVariantMap filterChoices READ filterChoices NOTIFY filterChoicesChanged)
    /// The wall: [{key, label, count, runs: [{key, ids: [id]}]}]
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
    /// Each listed card by its id: {id, title, meta, picture, outline, classId, quality, hillclimb, layouts,
    /// inUse, favorite, best: a circuit's best lap {time, own, older, car}, if there is one; offer: for one
    /// still on the content server, {size, state ("", "queued", "downloading", "checking", "failed"),
    /// progress 0 to 1, error}}
    Q_PROPERTY(QVariantMap cards READ cards NOTIFY cardsChanged)
    /// The detail pane's: empty for none
    Q_PROPERTY(QVariantMap detail READ detail NOTIFY detailChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY changed)
    /// "3 of 11 venues"
    Q_PROPERTY(QString shownOf READ shownOf NOTIFY changed)
    /// What an empty wall says
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY changed)
    /// A search or a narrowing pick is on
    Q_PROPERTY(bool filtered READ filtered NOTIFY changed)

public:
    enum class Kind { Cars, Circuits };

    /// What its choices do
    struct Hooks {
        /// Stars or unstars these ids (a venue's layouts, its shown one first)
        std::function<void(LibraryKind, const std::vector<std::string>&)> toggleFavorite;
        /// Loads this car or circuit layout
        std::function<void(const std::string&)> choose;
        /// Puts this livery on this car, both by id
        std::function<void(const std::string&, const std::string&)> wear = {};
        /// Downloads this package from the content server: why it can't, or ""
        std::function<QString(const std::string&)> download = {};
        /// Stops its download, or takes it out of the queue
        std::function<void(const std::string&)> cancel = {};
        /// The screen opens
        std::function<void()> opened = {};
    };

    /// What it lists, and around it
    struct World {
        std::shared_ptr<const GameContent> content;
        ContentLibrary library;
        std::string car;
        std::string track;
        /// The circuit layout being loaded, if any
        std::string loadingTrack;
        bool loading = false;
        /// "kmh" or "mph": circuits' lengths in km or miles
        std::string speedUnit = "kmh";
        CarSkins carSkins = {};
        /// The player's best laps, for the circuits' cards, and the car whose own come first
        std::vector<BestLap> bests = {};
        LapOwnerKey driven = {};
        /// What is coming from the content server, for the offered cards; and its address, for their pictures
        const ContentDownloads* downloads = nullptr;
    };

    BrowserModel(Kind kind, Hooks hooks, QObject* parent = nullptr);
    ~BrowserModel() override;

    /// Again on any change of it: the lists follow, the player's search and picks stay
    void setWorld(World world);

    QString kind() const { return kind_ == Kind::Cars ? "cars" : "venues"; }
    QString query() const { return QString::fromStdString(state_.query); }
    void setQuery(const QString& query);
    QString sortId() const;
    void setSortId(const QString& id);
    QVariantList sorts() const;
    QVariantList filterGroups() const { return filterGroups_; }
    QVariantMap filterChoices() const { return filterChoices_; }
    QVariantList groups() const { return groups_; }
    QVariantMap cards() const { return cards_; }
    QVariantMap detail() const { return detail_; }
    QString selectedId() const;
    QString shownOf() const;
    QString emptyText() const;
    bool filtered() const { return view_.filtered; }

    /// The screen opens: as it was left up to ten minutes ago, else no search or picks and the car driven or
    /// the circuit loaded in the detail pane (`browserStart`)
    /// @returns where the wall was scrolled, or -1 to go to the selected card
    Q_INVOKABLE double open();
    /// The screen goes, its wall scrolled this far. A car picked on purpose and not taken since is taken now
    /// (`takePick`), once the screen is gone
    Q_INVOKABLE void leave(double scroll);
    /// Forgets how it was left, and opens
    void reset();
    /// The player picked this card on purpose (a click, Enter or A), not only passed over it
    Q_INVOKABLE void pickCard(const QString& id);
    /// The player stepped back from the picked card's main action
    Q_INVOKABLE void stepBack() { pending_.reset(); }
    /// Takes the car that was picked on purpose and left without its "Choose car" (the web's
    /// `browser-leave.ts`: a player drove a whole session in the old car, believing it was the one picked). A
    /// circuit is never taken so
    void takePick();
    /// A group's category ("all" lets every pick go, "any" this group's)
    Q_INVOKABLE void pick(const QString& groupId, const QString& filterId);
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE void select(const QString& id);
    Q_INVOKABLE void toggleFavorite(const QString& id);
    /// A car's livery, at once and kept
    Q_INVOKABLE void wear(const QString& carId, const QString& skin);
    /// The layout a venue shows
    Q_INVOKABLE void setLayout(const QString& venueId, const QString& layoutId);
    /// The downloads' progress changed: the offered cards follow
    void downloadsChanged() { update(); }
    /// Stops the download of this card's package
    Q_INVOKABLE void cancel(const QString& id);
    /// The main action of this card, if it can run (Choose car, Load circuit; Download for one on the server)
    /// @returns whether it ran
    Q_INVOKABLE bool run(const QString& id);

signals:
    void changed();
    void filterGroupsChanged();
    void filterChoicesChanged();
    void groupsChanged();
    void cardsChanged();
    void detailChanged();
    /// A card's main action ran: the screen may close
    void ran();
    /// `takePick` took this car, by its title
    void tookPick(const QString& title);

private:
    void define();
    void update();
    QVariantMap cardOf(std::size_t item) const;
    QVariantMap detailOf(std::size_t item) const;
    /// The main action's {label, disabled, current, note}
    QVariantMap actionOf(std::size_t item) const;
    /// What is on the server and not here: none for the others
    const ContentOffer* offerOf(std::size_t item) const;
    /// A card's `offer`
    QVariantMap offerCard(const ContentOffer& offer) const;
    /// The car driven, or the venue of the circuit loaded
    std::optional<std::string> inUse() const;
    std::optional<std::size_t> indexOf(const std::string& id) const;
    std::string lengthText(double metres) const;
    QVariantMap bestOf(const CircuitBest& best) const;
    /// Works out each circuit's outline, on a thread of its own
    void startOutlines();

    Kind kind_;
    Hooks hooks_;
    World world_;
    std::map<std::string, std::string> layoutOf_;
    BrowserDefinition definition_;
    BrowserState state_;
    BrowserView view_;
    /// How it was left, and when
    std::optional<BrowserLeft> left_;
    std::chrono::steady_clock::time_point leftAt_;
    /// The card picked on purpose whose main action hasn't run
    std::optional<std::string> pending_;
    /// Why a package's download couldn't begin, by its id, until it is asked again
    std::map<std::string, QString> refused_;
    QVariantList filterGroups_;
    QVariantMap filterChoices_;
    QVariantList groups_;
    QVariantMap cards_;
    QVariantMap detail_;
    /// By track id, once worked out
    std::map<std::string, QVariantMap> outlines_;
    /// Those of `outlines_` drawn from the catalogue, not from a file
    std::set<std::string> offeredOutlines_;
    std::jthread outliner_;
};

/// A car's picture in a livery (none for a car without), else the car's own beside its model (the web's `CarThumb`);
/// empty without either
QString carPicture(const ContentCar& car, const ManifestSkin* skin);

/// A car's liveries for the picker: [{id, name, swatch, picture}]
QVariantList liveriesOf(const ContentCar& car);

/// A livery's two or three colours
QVariantList swatchOf(const std::vector<std::string>& colours);

} // namespace lcd
