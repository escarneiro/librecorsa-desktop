#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace lcd {

// A zip archive read as the web version does (src/lib/mods/zip-reader.ts), its refusals in the same words:
// stored and deflated entries, each checked against its CRC-32; no zip64, encrypted or multi-part ones. Its
// directory is read first, an entry a piece at a time when asked for: a package of 2 GB is never in memory
// whole.

/// The most a package may hold, uncompressed, and the most files (the web's `ZIP_MAX_TOTAL_BYTES`,
/// `ZIP_MAX_ENTRIES`)
inline constexpr std::uint64_t kPackageMostBytes = 2ULL * 1024 * 1024 * 1024;
inline constexpr std::size_t kPackageMostFiles = 20'000;

/// Why an archive can't be read
struct ZipError : std::runtime_error {
    explicit ZipError(const std::string& why, std::string otherFormat = {})
        : std::runtime_error(why), format(std::move(otherFormat)) {}
    /// "7z" or "rar", when it is one of those under a .zip name; else ""
    std::string format;
};

struct ZipEntry {
    /// In the archive, forward slashes
    std::string path;
    /// Uncompressed, as the archive says; reading checks it
    std::uint64_t size = 0;
    std::uint64_t compressed = 0;
    std::uint64_t offset = 0;
    std::uint32_t crc = 0;
    bool deflated = false;
};

using ByteSink = std::function<void(std::span<const std::byte>)>;

class ZipFile {
public:
    /// Throws a ZipError
    explicit ZipFile(const std::filesystem::path& file);

    /// Folders left out, in the archive's order
    const std::vector<ZipEntry>& entries() const { return entries_; }
    /// The entry's bytes, a piece at a time. Throws a ZipError if it is damaged: what `to` had until then is
    /// no good.
    void read(const ZipEntry& entry, const ByteSink& to);

private:
    std::vector<unsigned char> bytes(std::uint64_t from, std::uint64_t count);

    std::ifstream in_;
    std::uint64_t directory_ = 0;
    std::vector<ZipEntry> entries_;
};

/// What an archiver adds that no package means to carry (the web's `isArchiveJunk`)
bool isArchiveJunk(const std::string& path);

} // namespace lcd
