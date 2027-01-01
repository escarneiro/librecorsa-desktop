#include "app/browser_model.hpp"

#include "app/title_content.hpp"
#include "content/locale_text.hpp"
#include "content/track_file.hpp"
#include "core/js_text.hpp"
#include "hud/hud_format.hpp"

#include <QMetaObject>
#include <QUrl>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <regex>
#include <utility>

namespace lcd {

namespace {

/// How long a browser's search, picks and place are kept after it is left (the web's `LEFT_FOR_MS`)
constexpr std::chrono::minutes kLeftFor{10};

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

/// Without the white space around it, as the message shows the query
std::string trimmed(const std::string& s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
    std::size_t from = 0;
    std::size_t to = s.size();
    while (from < to && space(s[from]))
        from++;
    while (to > from && space(s[to - 1]))
        to--;
    return s.substr(from, to - from);
}

std::string plural(double n, const char* one, const char* other) {
    return js::text(n) + " " + (n == 1.0 ? one : other);
}

/// The web's `placeOf`: "City, Country", or the country alone
std::string placeOf(const std::string& city, const std::string& country) {
    return !city.empty() && city != country ? city + ", " + country : country;
}

/// The web's `dirKind`: anticlockwise, clockwise, or the circuit's own word in lower case
std::string directionWord(const std::string& direction) {
    static const std::regex anti("counter|anti", std::regex::icase);
    static const std::regex clock("clock", std::regex::icase);
    if (std::regex_search(direction, anti))
        return "anticlockwise";
    if (std::regex_search(direction, clock))
        return "clockwise";
    std::string lower = direction;
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

QVariantMap action(const std::string& label, bool disabled, bool current = false, const std::string& note = {}) {
    return {{"label", text(label)}, {"disabled", disabled}, {"current", current}, {"note", text(note)}};
}

/// A download's size as the cards say it: "86 MB", "1.2 GB"
std::string sizeOf(std::uint64_t bytes) {
    const double mb = static_cast<double>(bytes) / 1e6;
    if (mb >= 1000.0)
        return js::toFixed(mb / 1000.0, 1) + " GB";
    return js::text(std::max(1.0, std::round(mb))) + " MB";
}

} // namespace

BrowserModel::BrowserModel(Kind kind, Hooks hooks, QObject* parent)
    : QObject(parent), kind_(kind), hooks_(std::move(hooks)) {}

BrowserModel::~BrowserModel() = default;

void BrowserModel::setWorld(World world) {
    const bool newContent = world.content != world_.content;
    world_ = std::move(world);
    // The content changes while the game runs when something was downloaded or the catalogue came: the
    // player's search, picks and card stay, and what is gone from the list simply isn't shown
    if (newContent && kind_ == Kind::Circuits)
        startOutlines();
    define();
    update();
}

void BrowserModel::define() {
    if (!world_.content) {
        definition_ = {};
        return;
    }
    definition_ = kind_ == Kind::Cars ? carBrowser(*world_.content, world_.library)
                                      : circuitBrowser(*world_.content, world_.library, world_.track, layoutOf_);
}

void BrowserModel::update() {
    view_ = browse(definition_, state_);
    const auto replace = [this](auto& field, auto next, void (BrowserModel::*signal)()) {
        if (field != next) {
            field = std::move(next);
            emit(this->*signal)();
        }
    };
    QVariantList filterGroups;
    QVariantMap filterChoices;
    for (std::size_t g = 0; g < definition_.filterGroups.size(); g++) {
        const BrowserFilterGroup& group = definition_.filterGroups[g];
        const bool hasAll = std::ranges::any_of(group.filters, [](const BrowserFilter& f) { return f.id == "all"; });
        // A group with one category narrows nothing worth a control
        if (group.filters.size() <= 1 && !hasAll)
            continue;
        QVariantList options;
        if (!hasAll)
            options.append(QVariantMap{{"id", "any"}, {"label", text(group.anyLabel.value_or(group.label))}});
        for (std::size_t f = 0; f < group.filters.size(); f++) {
            const double count = static_cast<double>(view_.counts[g][f]);
            options.append(QVariantMap{
                {"id", text(group.filters[f].id)},
                {"label", text(group.filters[f].label)},
                {"detail", text(kind_ == Kind::Cars ? plural(count, "car", "cars") : plural(count, "venue", "venues"))}});
        }
        const auto picked = state_.picks.find(group.id);
        const bool pickShown = picked != state_.picks.end() &&
                               std::ranges::any_of(group.filters, [&](const BrowserFilter& f) { return f.id == picked->second; });
        filterGroups.append(QVariantMap{{"id", text(group.id)}, {"label", text(group.label)}});
        filterChoices[text(group.id)] =
            QVariantMap{{"value", pickShown ? text(picked->second) : hasAll ? "all" : "any"}, {"options", options}};
    }
    replace(filterGroups_, filterGroups, &BrowserModel::filterGroupsChanged);
    replace(filterChoices_, filterChoices, &BrowserModel::filterChoicesChanged);

    QVariantList groups;
    QVariantMap cards;
    for (const BrowserGroup& group : view_.groups) {
        QVariantList runs;
        for (const BrowserRun& run : group.runs) {
            QVariantList ids;
            for (const std::size_t item : run.items) {
                const QString id = text(definition_.idOf(item));
                ids.append(id);
                cards[id] = cardOf(item);
            }
            runs.append(QVariantMap{{"key", text(run.key)}, {"ids", ids}});
        }
        groups.append(QVariantMap{{"key", text(group.key)},
                                  {"label", text(group.label)},
                                  {"count", static_cast<int>(group.items.size())},
                                  {"runs", runs}});
    }
    replace(cards_, cards, &BrowserModel::cardsChanged);
    replace(groups_, groups, &BrowserModel::groupsChanged);
    replace(detail_, view_.selected ? detailOf(*view_.selected) : QVariantMap(), &BrowserModel::detailChanged);
    emit changed();
}

std::optional<std::size_t> BrowserModel::indexOf(const std::string& id) const {
    for (std::size_t i = 0; i < definition_.count; i++)
        if (definition_.idOf(i) == id)
            return i;
    return std::nullopt;
}

std::string BrowserModel::lengthText(double metres) const {
    const double km = metres / 1000.0;
    return world_.speedUnit == "mph" ? js::toFixed(km / 1.609344, 2) + " mi" : js::toFixed(km, 2) + " km";
}

QVariantMap BrowserModel::cardOf(std::size_t item) const {
    const GameContent& content = *world_.content;
    QVariantMap card{{"id", text(definition_.idOf(item))}, {"favorite", definition_.isFavorite(item)}};
    if (const ContentOffer* offer = offerOf(item))
        card["offer"] = offerCard(*offer);
    if (kind_ == Kind::Cars) {
        const ContentCar& car = content.cars[item];
        card["title"] = text(car.title);
        card["meta"] = text(carCardFacts(car));
        if (car.offer)
            card["picture"] =
                !car.offer->preview.empty() && world_.downloads && !world_.downloads->server().isEmpty()
                    ? world_.downloads->server() + "/" + text(car.offer->preview)
                    : QString();
        else
            card["picture"] = carPicture(car, wornSkin(car, world_.carSkins));
        card["classId"] = text(car.classId);
        card["quality"] = text(car.quality);
        card["inUse"] = car.id == world_.car;
        return card;
    }
    const ContentVenue& venue = content.venues[item];
    const ContentTrack& shown = content.tracks[shownLayout(content, venue, world_.track, layoutOf_)];
    card["title"] = text(venue.name);
    card["meta"] = text(venue.country + ", " + lengthText(shown.lengthM));
    const auto outline = outlines_.find(shown.id);
    card["outline"] = outline != outlines_.end() ? QVariant(outline->second) : QVariant();
    const LapOwnerKey& driven = world_.driven;
    if (const auto best = bestLapFor(world_.bests, shown.id, driven.vehicle, driven.modCar, true))
        card["best"] = bestOf(*best);
    card["quality"] = text(shown.quality);
    card["hillclimb"] = circuitType(shown) == "hillclimb";
    card["layouts"] = venue.layouts.size() > 1 ? text(plural(static_cast<double>(venue.layouts.size()), "layout", "layouts"))
                                               : QString();
    card["inUse"] = std::ranges::any_of(venue.layouts, [&](std::size_t l) { return content.tracks[l].id == world_.track; });
    return card;
}

QVariantMap BrowserModel::bestOf(const CircuitBest& best) const {
    // A mod's by its own name, or by its id once it is gone
    const ContentCar* car = world_.content->car(best.modCar);
    const std::string& id = best.modCar.empty() ? best.vehicle : best.modCar;
    return {{"time", text(hud::formatLapTime(best.time))},
            {"own", best.chosenCar},
            {"older", best.olderPhysics},
            {"car", text(car != nullptr ? car->title : id)}};
}

const ContentOffer* BrowserModel::offerOf(std::size_t item) const {
    const GameContent& content = *world_.content;
    if (kind_ == Kind::Cars)
        return content.cars[item].offer ? &*content.cars[item].offer : nullptr;
    const ContentTrack& shown =
        content.tracks[shownLayout(content, content.venues[item], world_.track, layoutOf_)];
    return shown.offer ? &*shown.offer : nullptr;
}

QVariantMap BrowserModel::offerCard(const ContentOffer& offer) const {
    QVariantMap out{{"size", text(sizeOf(offer.bytes))}, {"state", ""}, {"progress", 0.0}, {"error", ""}};
    const std::optional<ContentDownloads::Progress> p =
        world_.downloads ? world_.downloads->progress(text(offer.packageId)) : std::nullopt;
    if (p) {
        using State = ContentDownloads::Progress::State;
        out["state"] = p->state == State::Queued        ? "queued"
                       : p->state == State::Downloading ? "downloading"
                       : p->state == State::Checking    ? "checking"
                                                        : "failed";
        // In hundredths, so that the card changes a hundred times, not at each piece that comes
        out["progress"] =
            p->total > 0
                ? std::floor(static_cast<double>(p->got) / static_cast<double>(p->total) * 100.0) / 100.0
                : 0.0;
        out["error"] = p->error;
    } else if (const auto refused = refused_.find(offer.packageId); refused != refused_.end()) {
        out["state"] = "failed";
        out["error"] = refused->second;
    }
    return out;
}

QVariantMap BrowserModel::actionOf(std::size_t item) const {
    const GameContent& content = *world_.content;
    if (const ContentOffer* offer = offerOf(item)) {
        const QVariantMap card = offerCard(*offer);
        const QString state = card["state"].toString();
        if (state == "queued")
            return action("Waiting to download", true);
        if (state == "downloading")
            return action("Downloading " + js::text(std::round(card["progress"].toDouble() * 100.0)) + " %",
                          true);
        if (state == "checking")
            return action("Checking the download", true);
        if (!world_.downloads || !world_.downloads->allowed())
            return action("Download", true, false, "Downloads are switched off in Settings");
        if (state == "failed")
            return action("Try again", false, false, card["error"].toString().toStdString());
        return action("Download", false);
    }
    if (kind_ == Kind::Cars) {
        const ContentCar& car = content.cars[item];
        if (car.id == world_.car)
            return action("Current car", true, true);
        if (car.notDrivable)
            return action("Can't be driven yet", true, false, *car.notDrivable);
        return action("Choose car", false);
    }
    const ContentVenue& venue = content.venues[item];
    const ContentTrack& shown = content.tracks[shownLayout(content, venue, world_.track, layoutOf_)];
    if (shown.id == world_.track)
        return action("Active circuit", true, true);
    if (world_.loading && shown.id == world_.loadingTrack)
        return action("Loading " + venue.name, true);
    return action("Load circuit", world_.loading);
}

QVariantMap BrowserModel::detailOf(std::size_t item) const {
    const GameContent& content = *world_.content;
    QVariantMap detail = cardOf(item);
    detail["action"] = actionOf(item);
    if (kind_ == Kind::Cars) {
        const ContentCar& car = content.cars[item];
        detail["facts"] = text(carDetailFacts(car));
        detail["credit"] = text("Model by " + car.credit.author);
        detail["creditUrl"] = text(car.credit.authorUrl.value_or(car.credit.url));
        detail["skins"] = liveriesOf(car);
        const ManifestSkin* worn = wornSkin(car, world_.carSkins);
        detail["skin"] = worn ? text(skinId(car, *worn)) : QString();
        detail["package"] = text(car.mod.packageName);
        if (car.offer) {
            detail["description"] = text(car.offer->description);
            detail["cancelable"] = detail["offer"].toMap()["state"] == "queued" ||
                                   detail["offer"].toMap()["state"] == "downloading";
        }
        return detail;
    }
    const ContentVenue& venue = content.venues[item];
    const ContentTrack& shown = content.tracks[shownLayout(content, venue, world_.track, layoutOf_)];
    const bool layouts = venue.layouts.size() > 1;
    detail["place"] = text((layouts ? "" : shown.layout + ", ") + placeOf(venue.city, venue.country));
    detail["facts"] = text(lengthText(shown.lengthM) + ", " + plural(shown.turns, "turn", "turns") + ", " +
                           directionWord(shown.direction));
    QVariantList types;
    std::vector<std::string> seen;
    for (const std::size_t l : venue.layouts) {
        const std::string type = circuitType(content.tracks[l]);
        if (std::ranges::find(seen, type) == seen.end()) {
            seen.push_back(type);
            types.append(QVariantMap{{"id", text(type)}, {"label", text(circuitTypeLabel(type))}});
        }
    }
    detail["types"] = types;
    QVariantList bests;
    for (const CircuitBest& best :
         bestLapsShown(world_.bests, shown.id, world_.driven.vehicle, world_.driven.modCar))
        bests.append(bestOf(best));
    detail["bests"] = bests;
    QVariantList options;
    for (const std::size_t l : venue.layouts)
        options.append(QVariantMap{{"id", text(content.tracks[l].id)}, {"label", text(content.tracks[l].layout)}});
    detail["layoutOptions"] = layouts ? options : QVariantList();
    detail["layoutId"] = text(shown.id);
    detail["pointToPoint"] = circuitType(shown) == "hillclimb";
    const std::string modder = circuitModder(shown);
    detail["credit"] = shown.credit ? text("Circuit by " + modder) : QString();
    detail["creditUrl"] = shown.credit ? text(shown.credit->authorUrl.value_or(shown.credit->url)) : QString();
    if (shown.offer) {
        detail["description"] = text(shown.offer->description);
        detail["cancelable"] =
            detail["offer"].toMap()["state"] == "queued" || detail["offer"].toMap()["state"] == "downloading";
    }
    return detail;
}

QString BrowserModel::sortId() const {
    return definition_.sorts.empty() ? QString() : text(definition_.sorts[view_.sort].id);
}

void BrowserModel::setSortId(const QString& id) {
    state_.sortId = id.toStdString();
    update();
}

QVariantList BrowserModel::sorts() const {
    QVariantList out;
    for (const BrowserSort& sort : definition_.sorts)
        out.append(QVariantMap{{"id", text(sort.id)}, {"label", text(sort.label)}});
    return out;
}

QString BrowserModel::selectedId() const {
    return view_.selected ? text(definition_.idOf(*view_.selected)) : QString();
}

QString BrowserModel::shownOf() const {
    const double total = static_cast<double>(definition_.count);
    return text(js::text(static_cast<double>(view_.visible.size())) + " of " +
                (kind_ == Kind::Cars ? plural(total, "car", "cars") : plural(total, "venue", "venues")));
}

QString BrowserModel::emptyText() const {
    const std::vector<std::string> words = searchWords(state_.query);
    std::string filters;
    for (const std::string& label : view_.narrowLabels)
        filters += (filters.empty() ? "" : ", ") + label;
    const std::string query = trimmed(state_.query);
    const std::string things = kind_ == Kind::Cars ? "cars" : "venues";
    if (!words.empty())
        return text(filters.empty() ? "No matches for \"" + query + "\"."
                                    : "No matches for \"" + query + "\" in " + filters + ".");
    return text(filters.empty() ? "No " + things + "." : "No " + things + " in " + filters + ".");
}

void BrowserModel::setQuery(const QString& query) {
    if (query.toStdString() == state_.query)
        return;
    state_.query = query.toStdString();
    update();
}

std::optional<std::string> BrowserModel::inUse() const {
    if (!world_.content)
        return std::nullopt;
    if (kind_ == Kind::Cars)
        return world_.car;
    const ContentVenue* venue = world_.content->venueOf(world_.track);
    return venue ? std::optional(venue->id) : std::nullopt;
}

double BrowserModel::open() {
    if (hooks_.opened)
        hooks_.opened();
    if (left_ && std::chrono::steady_clock::now() - leftAt_ >= kLeftFor)
        left_.reset();
    BrowserStart start = browserStart(definition_, left_, inUse());
    state_ = std::move(start.state);
    pending_.reset();
    update();
    return start.scroll.value_or(-1.0);
}

void BrowserModel::leave(double scroll) {
    left_ = BrowserLeft{state_, inUse(), scroll};
    leftAt_ = std::chrono::steady_clock::now();
    if (pending_)
        QMetaObject::invokeMethod(this, &BrowserModel::takePick, Qt::QueuedConnection);
}

void BrowserModel::reset() {
    left_.reset();
    open();
}

void BrowserModel::pickCard(const QString& id) {
    pending_ = id.toStdString();
    select(id);
}

void BrowserModel::takePick() {
    const std::optional<std::string> picked = std::exchange(pending_, std::nullopt);
    if (kind_ != Kind::Cars || !picked || !hooks_.choose)
        return;
    const std::optional<std::size_t> item = indexOf(*picked);
    // Gone from the list, the one driven already, one that can't be driven, or not here yet
    if (!item || actionOf(*item).value("disabled").toBool() || offerOf(*item))
        return;
    const QString title = text(world_.content->cars[*item].title);
    hooks_.choose(*picked);
    emit tookPick(title);
}

void BrowserModel::pick(const QString& groupId, const QString& filterId) {
    pickFilter(state_, groupId.toStdString(), filterId.toStdString());
    update();
}

void BrowserModel::clearAll() {
    state_.query.clear();
    state_.picks.clear();
    update();
}

void BrowserModel::select(const QString& id) {
    state_.selectedId = id.toStdString();
    update();
}

void BrowserModel::toggleFavorite(const QString& id) {
    const std::optional<std::size_t> item = indexOf(id.toStdString());
    if (!item || !hooks_.toggleFavorite || !world_.content)
        return;
    if (kind_ == Kind::Cars) {
        hooks_.toggleFavorite(LibraryKind::Cars, {id.toStdString()});
        return;
    }
    // The shown layout first, then the venue's others
    const GameContent& content = *world_.content;
    const ContentVenue& venue = content.venues[*item];
    const std::string first = content.tracks[shownLayout(content, venue, world_.track, layoutOf_)].id;
    std::vector<std::string> ids{first};
    for (const std::size_t l : venue.layouts)
        if (content.tracks[l].id != first)
            ids.push_back(content.tracks[l].id);
    hooks_.toggleFavorite(LibraryKind::Circuits, ids);
}

void BrowserModel::setLayout(const QString& venueId, const QString& layoutId) {
    layoutOf_[venueId.toStdString()] = layoutId.toStdString();
    define();
    update();
}

bool BrowserModel::run(const QString& id) {
    const std::optional<std::size_t> item = indexOf(id.toStdString());
    if (!item || !hooks_.choose)
        return false;
    const QVariantMap act = actionOf(*item);
    if (act.value("disabled").toBool())
        return false;
    pending_.reset();
    if (const ContentOffer* offer = offerOf(*item)) {
        // Downloaded in the background; the screen stays, and the card becomes an ordinary one when it is
        // here
        const QString why =
            hooks_.download ? hooks_.download(offer->packageId) : QString("Downloads aren't possible here");
        if (why.isEmpty())
            refused_.erase(offer->packageId);
        else
            refused_[offer->packageId] = why;
        update();
        return why.isEmpty();
    }
    if (kind_ == Kind::Cars) {
        hooks_.choose(world_.content->cars[*item].id);
    } else {
        const ContentVenue& venue = world_.content->venues[*item];
        hooks_.choose(world_.content->tracks[shownLayout(*world_.content, venue, world_.track, layoutOf_)].id);
    }
    emit ran();
    return true;
}

void BrowserModel::cancel(const QString& id) {
    const std::optional<std::size_t> item = indexOf(id.toStdString());
    if (!item || !hooks_.cancel)
        return;
    if (const ContentOffer* offer = offerOf(*item))
        hooks_.cancel(offer->packageId);
}

void BrowserModel::startOutlines() {
    outliner_ = {};
    if (!world_.content) {
        outlines_.clear();
        return;
    }
    // Those worked out before stay, unless the circuit is gone or has come since its catalogue's was drawn
    std::set<std::string> listed;
    for (const ContentTrack& track : world_.content->tracks)
        if (track.offer.has_value() == offeredOutlines_.contains(track.id))
            listed.insert(track.id);
    std::erase_if(outlines_, [&](const auto& kept) { return !listed.contains(kept.first); });
    std::erase_if(offeredOutlines_, [&](const std::string& id) { return !outlines_.contains(id); });
    // Its own list of files: the thread must not read the content while it may be replaced
    std::vector<std::pair<std::string, std::filesystem::path>> files;
    for (const ContentTrack& track : world_.content->tracks) {
        if (outlines_.contains(track.id))
            continue;
        if (track.offer) {
            outlines_[track.id] = circuitOutline(track.offer->outline, true);
            offeredOutlines_.insert(track.id);
        } else {
            files.emplace_back(track.id, track.data);
        }
    }
    outliner_ = std::jthread([this, files = std::move(files)](std::stop_token stop) {
        for (const auto& [id, file] : files) {
            if (stop.stop_requested())
                return;
            QVariantMap outline;
            try {
                outline = circuitOutline(Track(loadTrack(file)));
            } catch (const std::exception&) {
                // Drawn without it: the card's stand-in
                continue;
            }
            QMetaObject::invokeMethod(
                this,
                [this, id, outline] {
                    outlines_[id] = outline;
                    update();
                },
                Qt::QueuedConnection);
        }
    });
}

QString carPicture(const ContentCar& car, const ManifestSkin* skin) {
    std::error_code e;
    std::filesystem::path thumb = car.model.parent_path() / "thumb.webp";
    if (skin != nullptr)
        if (const std::filesystem::path own = skinPicture(car, *skin); std::filesystem::is_regular_file(own, e))
            thumb = own;
    return std::filesystem::is_regular_file(thumb, e) ? QUrl::fromLocalFile(QString::fromStdString(thumb.string())).toString()
                                                      : QString();
}

QVariantList swatchOf(const std::vector<std::string>& colours) {
    QVariantList out;
    for (const std::string& colour : colours)
        out.append(text(colour));
    return out;
}

QVariantList liveriesOf(const ContentCar& car) {
    QVariantList out;
    for (const ManifestSkin& skin : car.skins)
        out.append(QVariantMap{{"id", text(skinId(car, skin))},
                               {"name", text(skin.name)},
                               {"swatch", swatchOf(skin.swatch)},
                               {"picture", carPicture(car, &skin)}});
    return out;
}

void BrowserModel::wear(const QString& carId, const QString& skin) {
    if (hooks_.wear)
        hooks_.wear(carId.toStdString(), skin.toStdString());
}

} // namespace lcd
