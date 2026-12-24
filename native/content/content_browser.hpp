#pragma once

#include "content/game_content.hpp"
#include "content/player_settings.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// The car and circuit browsers' lists: what the web's ContentBrowser (src/components/menu/ContentBrowser.tsx) shows of
// its items for a search, the picks of its filter groups and a sort, without the drawing; and the car and circuit
// browsers' own groups, sorts and search texts (CarBrowser.tsx, CircuitBrowser.tsx) in English. Items are numbered.

struct BrowserFilter {
    std::string id;
    std::string label;
    std::function<bool(std::size_t)> test;
};

struct BrowserFilterGroup {
    std::string id;
    std::string label;
    /// The choice that lets this group's pick go, for a group without an "all" filter
    std::optional<std::string> anyLabel;
    std::vector<BrowserFilter> filters;
};

/// JavaScript's comparison result: below 0, 0, above 0, or NaN (taken as 0, as `||` and `sort` take it)
using BrowserCompare = std::function<double(std::size_t, std::size_t)>;

struct BrowserSort {
    std::string id;
    std::string label;
    /// Sorted into headed groups by this key, in `groupOrder` (unknown keys after, A to Z); none: one group
    std::function<std::string(std::size_t)> groupBy;
    std::vector<std::string> groupOrder;
    /// Runs of this key inside each group, in the order `compare` puts them
    std::function<std::string(std::size_t)> subGroupBy;
    BrowserCompare compare;
    /// The single group's heading when there is no `groupBy`
    std::optional<std::string> heading;
};

struct BrowserDefinition {
    std::size_t count = 0;
    std::function<std::string(std::size_t)> idOf;
    /// Everything a search may match
    std::function<std::string(std::size_t)> searchText;
    std::vector<BrowserFilterGroup> filterGroups;
    std::vector<BrowserSort> sorts;
    std::function<bool(std::size_t)> isFavorite;
};

/// What the player has set
struct BrowserState {
    std::string query;
    /// Each group's picked filter, by the group's id
    std::map<std::string, std::string> picks;
    /// "" for the first sort
    std::string sortId;
    std::optional<std::string> selectedId;
};

/// Picks a group's filter: "all" lets every group's pick go, "any" this group's
void pickFilter(BrowserState& state, const std::string& groupId, const std::string& filterId);

struct BrowserRun {
    std::string key;
    std::vector<std::size_t> items;
};

struct BrowserGroup {
    std::string key;
    std::string label;
    std::vector<std::size_t> items;
    std::vector<BrowserRun> runs;
};

struct BrowserView {
    /// Those the search and picks leave, in the items' order
    std::vector<std::size_t> visible;
    /// Them sorted and headed
    std::vector<BrowserGroup> groups;
    /// Each group's filters' counts: how many each would show with the other groups' picks kept
    std::vector<std::vector<std::size_t>> counts;
    /// Each group's pick in effect (an index into its filters), none for none
    std::vector<std::optional<std::size_t>> picked;
    /// The detail pane's: the selected one if visible, else the first of the first group
    std::optional<std::size_t> selected;
    /// The labels of the picks that narrow the list
    std::vector<std::string> narrowLabels;
    /// A search or a narrowing pick is on
    bool filtered = false;
    /// The sort in effect
    std::size_t sort = 0;
};

/// How a browser was left, for coming back to it
struct BrowserLeft {
    BrowserState state;
    /// The one in use then
    std::optional<std::string> from;
    /// How far the wall was scrolled, in its own pixels
    double scroll = 0.0;
};

struct BrowserStart {
    BrowserState state;
    /// Where the wall was scrolled; none: it goes to the selected card
    std::optional<double> scroll;
};

/// Where a browser opens (the web's ContentBrowser, `left`): as it was left, or on the one in use now if that
/// changed elsewhere meanwhile, without a search or picks that would hide it
/// @param left none: never opened, or left too long ago
BrowserStart browserStart(const BrowserDefinition& definition, const std::optional<BrowserLeft>& left,
                          const std::optional<std::string>& inUse);

BrowserView browse(const BrowserDefinition& definition, const BrowserState& state);

/// The car browser over the content's cars; `library` gives favourites and recents
BrowserDefinition carBrowser(const GameContent& content, const ContentLibrary& library);

/// The circuit browser over the content's venues. `currentTrack` is the loaded layout (the venue shows it);
/// `shownLayouts` the layout each venue shows, by venue id, where the player chose another
BrowserDefinition circuitBrowser(const GameContent& content, const ContentLibrary& library,
                                 const std::string& currentTrack = "",
                                 const std::map<std::string, std::string>& shownLayouts = {});

/// The layout a venue shows: the one chosen for it, else the loaded one if it is the venue's, else its first
std::size_t shownLayout(const GameContent& content, const ContentVenue& venue, const std::string& currentTrack,
                        const std::map<std::string, std::string>& shownLayouts);

/// A car card's line of facts: its class, then its year unless the title says it (the web's `cardFacts`)
std::string carCardFacts(const ContentCar& car);

/// The detail pane's line under a car's title, the year said once (the web's `detailFacts`)
std::string carDetailFacts(const ContentCar& car);

/// The web's class title ("Road cars"), detail line and colour of a car class
struct CarClassText {
    std::string title;
    std::string sub;
    std::string color;
};
const CarClassText& carClassText(const std::string& classId);

/// The web's badge, filter label and colour of a car's or circuit's quality ("mod", "original", ...)
struct QualityText {
    std::string badge;
    std::string filterLabel;
    std::string color;
};
const QualityText& carQualityText(const std::string& quality);
const QualityText& circuitQualityText(const std::string& quality);

/// "Permanent", "Street", "Oval" or "Hill climb"
std::string circuitTypeLabel(const std::string& type);

} // namespace lcd
