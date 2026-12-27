#include "content/full_garage.hpp"

#include "content/car_file.hpp"
#include "embedded/kFullGarage.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <iterator>
#include <map>
#include <string>

namespace lcd {

namespace {

std::atomic<bool> offered = false;

const std::map<std::string, std::vector<SetupGroup>, std::less<>>& leftOut() {
    static const auto all = [] {
        std::map<std::string, std::vector<SetupGroup>, std::less<>> out;
        const auto file = nlohmann::json::parse(std::begin(kFullGarage), std::end(kFullGarage));
        for (const auto& [car, sheet] : file.items())
            out.emplace(car, setupSheetOf(sheet.dump(), "full-garage." + car));
        return out;
    }();
    return all;
}

} // namespace

void offerFullGarage(bool on) {
    offered = on;
}

bool fullGarageOffered() {
    return offered;
}

std::vector<SetupGroup> fullSheet(std::string_view car, std::vector<SetupGroup> sheet) {
    const auto found = leftOut().find(car);
    if (found == leftOut().end())
        return sheet;
    for (const SetupGroup& more : found->second) {
        const auto page = std::ranges::find(sheet, more.id, &SetupGroup::id);
        if (page != sheet.end())
            page->rows.insert(page->rows.end(), more.rows.begin(), more.rows.end());
        else // The fuel's stays the last
            sheet.insert(std::ranges::find(sheet, "fuel", &SetupGroup::id), more);
    }
    return sheet;
}

} // namespace lcd
