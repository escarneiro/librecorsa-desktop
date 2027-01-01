#pragma once

#include <zlib.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lcd::test {

/// A zip of these, stored as they are
std::string zipOf(const std::vector<std::pair<std::string, std::string>>& files) {
    const auto number = [](std::uint32_t v, int bytes) {
        std::string out;
        for (int i = 0; i < bytes; i++)
            out.push_back(static_cast<char>(i < 4 ? v >> (8 * i) & 0xff : 0));
        return out;
    };
    const auto size = [](const std::string& s) { return static_cast<std::uint32_t>(s.size()); };
    std::string out;
    std::string list;
    for (const auto& [name, data] : files) {
        const auto crc =
            static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(data.data()), size(data)));
        const std::string sizes =
            number(crc, 4) + number(size(data), 4) + number(size(data), 4) + number(size(name), 2);
        list += number(0x02014b50, 4) + number(0, 12) + sizes + number(0, 12) + number(size(out), 4) + name;
        out += number(0x04034b50, 4) + number(0, 10) + sizes + number(0, 2) + name + data;
    }
    const auto count = static_cast<std::uint32_t>(files.size());
    return out + list + number(0x06054b50, 4) + number(0, 4) + number(count, 2) + number(count, 2) +
           number(size(list), 4) + number(size(out), 4) + number(0, 2);
}

} // namespace lcd::test
