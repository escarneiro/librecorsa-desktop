#include "hud/podium_board.hpp"

#include "hud/hud_format.hpp"

#include <cstddef>

namespace lcd::hud {

namespace {

constexpr std::size_t kPodium = 3;
/// The last place that is listed
constexpr std::size_t kListed = 10;

} // namespace

PodiumBoard podiumBoard(std::span<const RaceResult> results, bool closed) {
    // Worded as on the result's page
    const ResultSheet sheet = resultSheet(results, std::nullopt, closed);
    PodiumBoard out;
    for (std::size_t i = 0; i < results.size(); i++) {
        const RaceResult& it = results[i];
        const PodiumBoard::Row row{it.car, it.player, sheet.rows[i].position, sheet.rows[i].time,
                                   sheet.rows[i].tone};
        if (i < kPodium) {
            if (it.time && !it.out && !it.disqualified)
                out.podium.push_back(row);
        } else if (i < kListed || it.player) {
            out.rest.push_back(row);
            out.playerApart = i >= kListed;
        }
    }
    if (out.podium.empty())
        return {};
    const RaceResult* fastest = nullptr;
    for (const RaceResult& it : results)
        if (it.best && *it.best > 0.0 && (fastest == nullptr || *it.best < *fastest->best))
            fastest = &it;
    if (fastest != nullptr)
        out.fastest = {fastest->car, fastest->player, formatLapTime(fastest->best)};
    return out;
}

} // namespace lcd::hud
