#include "sim/lap_recording.hpp"

#include "core/js_text.hpp"
#include "sim/track.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

namespace lcd {

int lapRevision(std::string_view vehicle) {
    constexpr int kPhysics = 9;
    if (vehicle == "lc26")
        return kPhysics + 530;
    return vehicle == "lc-lmdh" ? kPhysics + 10 : kPhysics;
}

std::string lapClass(const LapConditions& conditions) {
    return "p" + std::to_string(conditions.revision) + "-" + conditions.assists + "-" + conditions.realism +
           (conditions.wet ? "-wet" : "-dry");
}

std::string lapAssists(std::string_view preset, const AidLevels& now, const AidLevels& factory) {
    const bool helped = (now.traction > 0 && factory.traction == 0) || (now.abs > 0 && factory.abs == 0);
    return std::string(preset == "pro" && helped ? "semi_pro" : preset);
}

std::string trackGeometryKey(const Track& track) {
    std::string shape = js::toFixed(track.length(), 1) + "|" + std::to_string(track.samples().size());
    for (int k = 0; k < 8; k++) {
        const Vector3 at = track.sampleAt(k * track.length() / 8.0).position;
        shape += "|" + js::toFixed(at.x, 1) + "|" + js::toFixed(at.z, 1);
    }
    std::uint32_t h = 0x811c9dc5u;
    for (const char c : shape)
        h = (h ^ static_cast<unsigned char>(c)) * 0x01000193u;
    std::array<char, 9> out{};
    std::snprintf(out.data(), out.size(), "%08x", static_cast<unsigned>(h));
    return out.data();
}

bool isLapModCar(std::string_view id) {
    // A name of `most` characters at most, small letters, digits, _ and -, the first a letter or a digit
    const auto name = [&id](std::size_t most) {
        std::size_t n = 0;
        while (n < id.size() && n < most &&
               ((id[n] >= 'a' && id[n] <= 'z') || (id[n] >= '0' && id[n] <= '9') ||
                (n > 0 && (id[n] == '_' || id[n] == '-'))))
            n++;
        id.remove_prefix(n);
        return n > 0;
    };
    const auto sign = [&id](std::string_view what) {
        if (!id.starts_with(what))
            return false;
        id.remove_prefix(what.size());
        return true;
    };
    return sign("mod:") && name(16) && sign(".") && name(24) && sign("/") && name(16) && id.empty();
}

} // namespace lcd
