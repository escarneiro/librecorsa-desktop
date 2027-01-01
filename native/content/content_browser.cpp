#include "content/content_browser.hpp"

#include "content/locale_text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace lcd {

namespace {

constexpr const char* kAll = "all";
constexpr const char* kAny = "any";
constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// JavaScript's `a || b()` on numbers: `a` unless it is 0 or NaN
template <class Next> double orElse(double a, Next&& next) { return a != 0.0 && !std::isnan(a) ? a : next(); }

bool holds(const std::vector<std::string>& list, const std::string& id) { return std::ranges::find(list, id) != list.end(); }

/// The index of an id in a list, Infinity for none (the browsers' `recentRank`)
double rankIn(const std::vector<std::string>& list, const std::string& id) {
    const auto it = std::ranges::find(list, id);
    return it == list.end() ? kInfinity : static_cast<double>(it - list.begin());
}

const std::vector<std::string> kCarClasses{"f1",    "gt3",     "hypercar", "proto",
                                           "stock", "classic", "road",     "fs"};
/// The qualities the car browser's Physics filter offers (a mod's is never one)
const std::vector<std::string> kCarQualities{"own", "shared", "era"};
const std::vector<std::string> kCircuitTypes{"permanent", "street", "oval", "hillclimb"};
const std::vector<std::string> kRegions{"Africa", "Americas", "Asia", "Europe", "Middle East", "Oceania", "Other"};
constexpr const char* kLibreCorsa = "LibreCorsa";

/// The year as a word of the text: not inside a longer number (the web's `saysYear`)
bool saysYear(const std::string& text, const std::string& year) {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (std::size_t at = text.find(year); at != std::string::npos; at = text.find(year, at + 1))
        if ((at == 0 || !digit(text[at - 1])) && (at + year.size() == text.size() || !digit(text[at + year.size()])))
            return true;
    return false;
}

std::string yearOf(const ContentCar& car) { return std::to_string(static_cast<long long>(car.year)); }

} // namespace

void pickFilter(BrowserState& state, const std::string& groupId, const std::string& filterId) {
    if (filterId == kAll)
        state.picks.clear();
    else if (filterId == kAny)
        state.picks.erase(groupId);
    else
        state.picks[groupId] = filterId;
}

BrowserView browse(const BrowserDefinition& d, const BrowserState& state) {
    BrowserView view;
    const std::vector<std::string> words = searchWords(state.query);
    std::vector<std::size_t> searched;
    for (std::size_t i = 0; i < d.count; i++) {
        if (!words.empty()) {
            const std::string hay = foldForSearch(d.searchText(i));
            if (!std::ranges::all_of(words, [&](const std::string& w) { return hay.find(w) != std::string::npos; }))
                continue;
        }
        searched.push_back(i);
    }

    // Each group's pick: one whose filter is gone counts as none, and a group with "all" falls back to it
    struct Narrowing {
        std::size_t group;
        const BrowserFilter* filter;
    };
    std::vector<Narrowing> narrowing;
    for (std::size_t g = 0; g < d.filterGroups.size(); g++) {
        const BrowserFilterGroup& group = d.filterGroups[g];
        const auto picked = state.picks.find(group.id);
        auto f = picked == state.picks.end()
                     ? group.filters.end()
                     : std::ranges::find(group.filters, picked->second, &BrowserFilter::id);
        if (f == group.filters.end())
            f = std::ranges::find(group.filters, std::string(kAll), &BrowserFilter::id);
        view.picked.push_back(f == group.filters.end() ? std::nullopt
                                                       : std::optional(static_cast<std::size_t>(f - group.filters.begin())));
        if (f != group.filters.end() && f->id != kAll) {
            narrowing.push_back({g, &*f});
            view.narrowLabels.push_back(f->label);
        }
    }
    const auto passes = [&](std::size_t i, std::optional<std::size_t> except) {
        return std::ranges::all_of(narrowing, [&](const Narrowing& n) { return n.group == except || n.filter->test(i); });
    };
    for (const std::size_t i : searched)
        if (passes(i, std::nullopt))
            view.visible.push_back(i);
    for (std::size_t g = 0; g < d.filterGroups.size(); g++) {
        std::vector<std::size_t> counts;
        for (const BrowserFilter& f : d.filterGroups[g].filters)
            counts.push_back(static_cast<std::size_t>(
                std::ranges::count_if(searched, [&](std::size_t i) { return f.test(i) && passes(i, g); })));
        view.counts.push_back(std::move(counts));
    }

    const auto sortAt = std::ranges::find(d.sorts, state.sortId, &BrowserSort::id);
    view.sort = sortAt == d.sorts.end() ? 0 : static_cast<std::size_t>(sortAt - d.sorts.begin());
    if (!d.sorts.empty()) {
        const BrowserSort& sort = d.sorts[view.sort];
        std::vector<std::size_t> sorted = view.visible;
        std::ranges::stable_sort(sorted, [&](std::size_t a, std::size_t b) { return sort.compare(a, b) < 0.0; });
        const auto runsOf = [&](const std::vector<std::size_t>& list) {
            if (!sort.subGroupBy)
                return std::vector<BrowserRun>{{"", list}};
            std::vector<BrowserRun> runs;
            for (const std::size_t i : list) {
                std::string key = sort.subGroupBy(i);
                if (!runs.empty() && runs.back().key == key)
                    runs.back().items.push_back(i);
                else
                    runs.push_back({std::move(key), {i}});
            }
            return runs;
        };
        if (!sort.groupBy) {
            if (!sorted.empty())
                view.groups.push_back({kAll, sort.heading.value_or(""), sorted, runsOf(sorted)});
        } else {
            std::vector<BrowserGroup> groups;
            for (const std::size_t i : sorted) {
                const std::string key = sort.groupBy(i);
                auto g = std::ranges::find(groups, key, &BrowserGroup::key);
                if (g == groups.end()) {
                    groups.push_back({key, key, {}, {}});
                    g = groups.end() - 1;
                }
                g->items.push_back(i);
            }
            const auto orderOf = [&](const std::string& key) {
                const auto it = std::ranges::find(sort.groupOrder, key);
                return it == sort.groupOrder.end() ? kInfinity : static_cast<double>(it - sort.groupOrder.begin());
            };
            std::ranges::stable_sort(groups, [&](const BrowserGroup& a, const BrowserGroup& b) {
                const double ia = orderOf(a.key);
                const double ib = orderOf(b.key);
                if (ia != kInfinity || ib != kInfinity)
                    return ia - ib < 0.0;
                return compareText(a.key, b.key) < 0;
            });
            for (BrowserGroup& g : groups)
                g.runs = runsOf(g.items);
            view.groups = std::move(groups);
        }
    }

    const auto chosen = std::ranges::find_if(view.visible, [&](std::size_t i) { return d.idOf(i) == state.selectedId; });
    if (chosen != view.visible.end())
        view.selected = *chosen;
    else if (!view.groups.empty())
        view.selected = view.groups.front().items.front();
    view.filtered = !isBlank(state.query) || !narrowing.empty();
    return view;
}

BrowserStart browserStart(const BrowserDefinition& d, const std::optional<BrowserLeft>& left,
                          const std::optional<std::string>& inUse) {
    BrowserStart start;
    start.state.selectedId = inUse;
    if (!d.sorts.empty())
        start.state.sortId = d.sorts.front().id;
    if (!left)
        return start;
    // The sort hides nothing: it stays
    if (std::ranges::find(d.sorts, left->state.sortId, &BrowserSort::id) != d.sorts.end())
        start.state.sortId = left->state.sortId;
    const bool moved = left->from != inUse;
    if (!moved) {
        start.state.selectedId = left->state.selectedId;
        start.scroll = left->scroll;
    }
    if (moved && inUse) {
        // As one browses with it, is the one in use there?
        BrowserState then = left->state;
        then.selectedId = inUse;
        const BrowserView view = browse(d, then);
        bool listed = false;
        for (std::size_t i = 0; i < d.count && !listed; i++)
            listed = d.idOf(i) == *inUse;
        const bool shown =
            std::ranges::any_of(view.visible, [&](std::size_t i) { return d.idOf(i) == *inUse; });
        if (listed && !shown)
            return start;
    }
    start.state.query = left->state.query;
    start.state.picks = left->state.picks;
    return start;
}

const CarClassText& carClassText(const std::string& classId) {
    static const std::map<std::string, CarClassText> kTexts{
        {"f1", {"Formula Open-Wheel", "Single-seaters \u00b7 DRS / active aero", "#CCFF00"}},
        {"gt3", {"GT", "Closed-wheel \u00b7 ABS / TC", "#00E5FF"}},
        {"hypercar", {"Hypercar", "Endurance top class \u00b7 high downforce \u00b7 TC", "#4DA6FF"}},
        {"proto", {"Prototypes", "Closed-wheel \u00b7 high downforce \u00b7 TC", "#B388FF"}},
        {"stock", {"Stock Car", "Tube frame \u00b7 V8 \u00b7 slicks", "#FF2A3C"}},
        {"classic",
         {"Classic GT & Touring", "Sports prototypes, Group 4, Group A and JGTC \u00b7 1966\u20131998",
          "#FFD23F"}},
        {"road", {"Road cars", "Road-legal \u00b7 street tyres", "#FF8A3D"}},
        {"fs", {"Formula Student", "Student-built single-seaters \u00b7 bike engines", "#00E676"}},
    };
    // The web's `carClass`: an unknown class is the first
    const auto it = kTexts.find(classId);
    return it == kTexts.end() ? kTexts.at("f1") : it->second;
}

const QualityText& carQualityText(const std::string& quality) {
    static const std::map<std::string, QualityText> kTexts{
        {"own", {"OWN PHYSICS", "Own physics", "#00E676"}},
        {"shared", {"SHARED PHYSICS", "Shared physics", "#FFB300"}},
        {"era", {"2026 PHYSICS", "Older cars", "#FF6B8A"}},
        {"mod", {"MOD", "Installed mods", "#B388FF"}},
    };
    return kTexts.at(quality);
}

const QualityText& circuitQualityText(const std::string& quality) {
    static const std::map<std::string, QualityText> kTexts{
        {"original", {"ORIGINAL", "LibreCorsa originals", "#CCFF00"}},
        {"sim", {"SIM GRADE", "Sim-grade circuits", "#00E676"}},
        {"sketchfab", {"SCAN", "Converted scans", "#FFB300"}},
        {"mod", {"MOD", "Installed mods", "#B388FF"}},
    };
    return kTexts.at(quality);
}

std::string circuitTypeLabel(const std::string& type) {
    static const std::map<std::string, std::string> kLabels{
        {"permanent", "Permanent"}, {"street", "Street"}, {"oval", "Oval"}, {"hillclimb", "Hill climb"}};
    return kLabels.at(type);
}

std::string carCardFacts(const ContentCar& car) {
    const std::string year = yearOf(car);
    const std::string title = carClassText(car.classId).title;
    return saysYear(car.title, year) ? title : title + ", " + year;
}

std::string carDetailFacts(const ContentCar& car) {
    const std::string year = yearOf(car);
    const std::string separator = " \u00b7 ";
    std::vector<std::string> parts;
    for (std::size_t from = 0;;) {
        const std::size_t at = car.sub.find(separator, from);
        std::string part = car.sub.substr(from, at == std::string::npos ? std::string::npos : at - from);
        if (!part.empty())
            parts.push_back(std::move(part));
        if (at == std::string::npos)
            break;
        from = at + separator.size();
    }
    if (saysYear(car.title, year))
        std::erase_if(parts, [&](const std::string& p) { return p.starts_with(year); });
    else if (!saysYear(car.sub, year))
        parts.insert(parts.begin(), year);
    std::string line;
    for (const std::string& p : parts)
        line += (line.empty() ? "" : separator) + p;
    return capitalized(line);
}

BrowserDefinition carBrowser(const GameContent& content, const ContentLibrary& library) {
    const std::vector<ContentCar>& cars = content.cars;
    BrowserDefinition d;
    d.count = cars.size();
    d.idOf = [&cars](std::size_t i) { return cars[i].id; };
    const auto favs = library.favoriteCars;
    const auto recent = library.recentCars;

    std::vector<std::string> classes;
    for (const std::string& k : kCarClasses)
        if (std::ranges::any_of(cars, [&](const ContentCar& c) { return c.classId == k; }))
            classes.push_back(k);
    std::vector<std::string> qualities;
    for (const std::string& q : kCarQualities)
        if (std::ranges::any_of(cars, [&](const ContentCar& c) { return c.quality == q; }))
            qualities.push_back(q);

    // The menus' order: by class, then newest first, then as listed
    const auto classOrder = [](const std::string& id) {
        const auto it = std::ranges::find(kCarClasses, id);
        return it == kCarClasses.end() ? 0.0 : static_cast<double>(it - kCarClasses.begin());
    };
    const BrowserCompare byClassAndYear = [&cars, classOrder](std::size_t a, std::size_t b) {
        return orElse(classOrder(cars[a].classId) - classOrder(cars[b].classId), [&] {
            return orElse(cars[b].year - cars[a].year, [&] { return static_cast<double>(a) - static_cast<double>(b); });
        });
    };

    d.filterGroups.push_back({"show", "Show", std::nullopt,
                              {{"all", "All cars", [](std::size_t) { return true; }},
                               {"fav", "Favourites", [&cars, favs](std::size_t i) { return holds(favs, cars[i].id); }},
                               {"recent", "Recently driven",
                                [&cars, recent](std::size_t i) { return holds(recent, cars[i].id); }}}});
    // What the content server offers is listed beside the rest: these tell them apart
    if (std::ranges::any_of(cars, [](const ContentCar& c) { return c.offer.has_value(); })) {
        d.filterGroups.back().filters.push_back(
            {"installed", "Installed", [&cars](std::size_t i) { return !cars[i].offer.has_value(); }});
        d.filterGroups.back().filters.push_back(
            {"offered", "To download", [&cars](std::size_t i) { return cars[i].offer.has_value(); }});
    }
    BrowserFilterGroup byClass{"class", "Class", "Any class", {}};
    for (const std::string& k : classes)
        byClass.filters.push_back(
            {"class:" + k, carClassText(k).title, [&cars, k](std::size_t i) { return cars[i].classId == k; }});
    d.filterGroups.push_back(std::move(byClass));
    BrowserFilterGroup byPhysics{"physics", "Physics", "Any physics", {}};
    for (const std::string& q : qualities)
        byPhysics.filters.push_back(
            {"quality:" + q, carQualityText(q).filterLabel, [&cars, q](std::size_t i) { return cars[i].quality == q; }});
    d.filterGroups.push_back(std::move(byPhysics));

    std::vector<std::string> classTitles;
    for (const std::string& k : classes)
        classTitles.push_back(carClassText(k).title);
    std::vector<std::string> qualityLabels;
    for (const std::string& q : qualities)
        qualityLabels.push_back(carQualityText(q).filterLabel);
    d.sorts.push_back({"class", "Class", [&cars](std::size_t i) { return carClassText(cars[i].classId).title; },
                       classTitles, nullptr, byClassAndYear, std::nullopt});
    d.sorts.push_back({"quality", "Physics", [&cars](std::size_t i) { return carQualityText(cars[i].quality).filterLabel; },
                       qualityLabels, nullptr, byClassAndYear, std::nullopt});
    d.sorts.push_back({"name", "A to Z", nullptr, {}, nullptr,
                       [&cars](std::size_t a, std::size_t b) {
                           return static_cast<double>(compareText(cars[a].title, cars[b].title));
                       },
                       "A to Z"});
    d.sorts.push_back({"recent", "Recently driven", nullptr, {}, nullptr,
                       [&cars, recent, byClassAndYear](std::size_t a, std::size_t b) {
                           return orElse(rankIn(recent, cars[a].id) - rankIn(recent, cars[b].id),
                                         [&] { return byClassAndYear(a, b); });
                       },
                       "Recently driven first"});

    d.searchText = [&cars](std::size_t i) {
        const ContentCar& c = cars[i];
        const CarClassText& k = carClassText(c.classId);
        const QualityText& q = carQualityText(c.quality);
        return c.title + " " + c.sub + " " + c.badge + " " + yearOf(c) + " " + k.title + " " + k.sub + " " + q.badge +
               " " + q.filterLabel + " " + c.credit.author;
    };
    d.isFavorite = [&cars, favs](std::size_t i) { return holds(favs, cars[i].id); };
    return d;
}

std::size_t shownLayout(const GameContent& content, const ContentVenue& venue, const std::string& currentTrack,
                        const std::map<std::string, std::string>& shownLayouts) {
    const auto withId = [&](const std::string& id) {
        return std::ranges::find_if(venue.layouts, [&](std::size_t i) { return content.tracks[i].id == id; });
    };
    if (const auto chosen = shownLayouts.find(venue.id); chosen != shownLayouts.end())
        if (const auto it = withId(chosen->second); it != venue.layouts.end())
            return *it;
    if (const auto it = withId(currentTrack); it != venue.layouts.end())
        return *it;
    return venue.layouts.front();
}

BrowserDefinition circuitBrowser(const GameContent& content, const ContentLibrary& library,
                                 const std::string& currentTrack,
                                 const std::map<std::string, std::string>& shownLayouts) {
    const std::vector<ContentVenue>& venues = content.venues;
    const std::vector<ContentTrack>& tracks = content.tracks;
    const auto favs = library.favoriteCircuits;
    const auto recent = library.recentCircuits;
    BrowserDefinition d;
    d.count = venues.size();
    d.idOf = [&venues](std::size_t i) { return venues[i].id; };

    const auto anyLayout = [&venues, &tracks](std::size_t v, const auto& test) {
        return std::ranges::any_of(venues[v].layouts, [&](std::size_t l) { return test(tracks[l]); });
    };
    const auto hasQuality = [anyLayout](std::size_t v, const std::string& q) {
        return anyLayout(v, [&](const ContentTrack& t) { return t.quality == q; });
    };
    const auto byName = [&venues](std::size_t a, std::size_t b) {
        return static_cast<double>(compareText(venues[a].name, venues[b].name));
    };
    const auto all = [&] {
        std::vector<std::size_t> out(venues.size());
        for (std::size_t i = 0; i < out.size(); i++)
            out[i] = i;
        return out;
    }();

    std::vector<std::string> qualities;
    for (const char* q : {"sim", "sketchfab"})
        if (std::ranges::any_of(all, [&](std::size_t v) { return hasQuality(v, q); }))
            qualities.emplace_back(q);
    std::vector<std::string> countries;
    for (const ContentVenue& v : venues)
        if (!holds(countries, v.country))
            countries.push_back(v.country);
    std::ranges::stable_sort(countries, [](const std::string& a, const std::string& b) { return compareText(a, b) < 0; });
    std::vector<std::string> types;
    for (const std::string& t : kCircuitTypes)
        if (std::ranges::any_of(all, [&](std::size_t v) {
                return anyLayout(v, [&](const ContentTrack& l) { return circuitType(l) == t; });
            }))
            types.push_back(t);
    std::vector<std::string> modders;
    for (const ContentVenue& v : venues)
        for (const std::size_t l : v.layouts)
            if (!holds(modders, circuitModder(tracks[l])))
                modders.push_back(circuitModder(tracks[l]));
    // A to Z, with LibreCorsa's own first
    std::ranges::stable_sort(modders, [](const std::string& a, const std::string& b) {
        const double first = static_cast<double>(b == kLibreCorsa) - static_cast<double>(a == kLibreCorsa);
        return orElse(first, [&] { return static_cast<double>(compareText(a, b)); }) < 0.0;
    });

    BrowserFilterGroup show{"show", "Show", std::nullopt,
                            {{"all", "All circuits", [](std::size_t) { return true; }},
                             {"fav", "Favourites",
                              [anyLayout, favs](std::size_t v) {
                                  return anyLayout(v, [&](const ContentTrack& l) { return holds(favs, l.id); });
                              }},
                             {"recent", "Recently driven", [anyLayout, recent](std::size_t v) {
                                  return anyLayout(v, [&](const ContentTrack& l) { return holds(recent, l.id); });
                              }}}};
    if (std::ranges::any_of(all, [&](std::size_t v) { return hasQuality(v, "original"); }))
        show.filters.push_back({"original", circuitQualityText("original").filterLabel,
                                [hasQuality](std::size_t v) { return hasQuality(v, "original"); }});
    // A venue's layouts are of one package: all here, or all on the content server
    if (std::ranges::any_of(tracks, [](const ContentTrack& t) { return t.offer.has_value(); })) {
        const auto offered = [&venues, &tracks](std::size_t v) {
            return tracks[venues[v].layouts.front()].offer.has_value();
        };
        show.filters.push_back({"installed", "Installed", [offered](std::size_t v) { return !offered(v); }});
        show.filters.push_back({"offered", "To download", offered});
    }
    d.filterGroups.push_back(std::move(show));
    // A group with one category narrows nothing: it is left out
    if (qualities.size() > 1) {
        BrowserFilterGroup g{"quality", "Quality", "Any quality", {}};
        for (const std::string& q : qualities)
            g.filters.push_back({"quality:" + q, circuitQualityText(q).filterLabel,
                                 [hasQuality, q](std::size_t v) { return hasQuality(v, q); }});
        d.filterGroups.push_back(std::move(g));
    }
    if (types.size() > 1) {
        BrowserFilterGroup g{"type", "Type", "Any type", {}};
        for (const std::string& t : types)
            g.filters.push_back({"type:" + t, circuitTypeLabel(t), [anyLayout, t](std::size_t v) {
                                     return anyLayout(v, [&](const ContentTrack& l) { return circuitType(l) == t; });
                                 }});
        d.filterGroups.push_back(std::move(g));
    }
    if (countries.size() > 1) {
        BrowserFilterGroup g{"location", "Location", "Any location", {}};
        for (const std::string& c : countries)
            g.filters.push_back({"country:" + c, c, [&venues, c](std::size_t v) { return venues[v].country == c; }});
        d.filterGroups.push_back(std::move(g));
    }
    if (modders.size() > 1) {
        BrowserFilterGroup g{"modder", "Modder", "Any modder", {}};
        for (const std::string& m : modders)
            g.filters.push_back({"modder:" + m, m, [anyLayout, m](std::size_t v) {
                                     return anyLayout(v, [&](const ContentTrack& l) { return circuitModder(l) == m; });
                                 }});
        d.filterGroups.push_back(std::move(g));
    }

    const auto recentRank = [&venues, &tracks, recent](std::size_t v) {
        double rank = kInfinity;
        for (const std::size_t l : venues[v].layouts)
            rank = std::min(rank, rankIn(recent, tracks[l].id));
        return rank;
    };
    const auto longest = [&venues, &tracks](std::size_t v) {
        double most = -kInfinity;
        for (const std::size_t l : venues[v].layouts)
            most = std::max(most, tracks[l].lengthM);
        return most;
    };
    d.sorts.push_back({"region", "Region", [&venues](std::size_t v) { return venues[v].region; }, kRegions, nullptr,
                       byName, std::nullopt});
    d.sorts.push_back({"quality", "Quality",
                       [&content, &venues, currentTrack, shownLayouts](std::size_t v) {
                           const ContentTrack& t = content.tracks[shownLayout(content, venues[v], currentTrack, shownLayouts)];
                           return circuitQualityText(t.quality).filterLabel;
                       },
                       {circuitQualityText("sim").filterLabel, circuitQualityText("original").filterLabel,
                        circuitQualityText("sketchfab").filterLabel},
                       nullptr, byName, std::nullopt});
    d.sorts.push_back({"name", "A to Z", nullptr, {}, nullptr, byName, "A to Z"});
    d.sorts.push_back({"length", "Length", nullptr, {}, nullptr,
                       [longest](std::size_t a, std::size_t b) { return longest(b) - longest(a); }, "Longest first"});
    d.sorts.push_back({"recent", "Recently driven", nullptr, {}, nullptr,
                       [recentRank, byName](std::size_t a, std::size_t b) {
                           return orElse(recentRank(a) - recentRank(b), [&] { return byName(a, b); });
                       },
                       "Recently driven first"});

    d.searchText = [&venues, &tracks](std::size_t v) {
        const ContentVenue& venue = venues[v];
        std::string text = venue.name + " " + venue.city + " " + venue.country + " " + venue.region;
        for (const std::size_t l : venue.layouts) {
            const ContentTrack& t = tracks[l];
            const QualityText& q = circuitQualityText(t.quality);
            text += " " + t.layout + " " + circuitTypeLabel(circuitType(t)) + " " + circuitModder(t) + " " + q.badge + " " +
                    q.filterLabel;
        }
        return text;
    };
    d.isFavorite = [anyLayout, favs](std::size_t v) {
        return anyLayout(v, [&](const ContentTrack& l) { return holds(favs, l.id); });
    };
    return d;
}

} // namespace lcd
