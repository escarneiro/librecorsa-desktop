#include "content/zip_file.hpp"

#include "content/setup_share.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <optional>
#include <set>

namespace lcd {

namespace {

constexpr std::uint32_t kEndMark = 0x06054b50;
constexpr std::uint32_t kCentralMark = 0x02014b50;
constexpr std::uint32_t kLocalMark = 0x04034b50;
constexpr std::size_t kEndSize = 22;
constexpr std::size_t kCentralSize = 46;
constexpr std::size_t kLocalSize = 30;
constexpr std::size_t kPiece = 256 * 1024;

std::uint32_t u16(const std::vector<unsigned char>& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | static_cast<std::uint32_t>(b[at + 1]) << 8;
}
std::uint32_t u32(const std::vector<unsigned char>& b, std::size_t at) {
    return u16(b, at) | u16(b, at + 2) << 16;
}

bool startsWith(const std::vector<unsigned char>& head, std::initializer_list<unsigned char> mark) {
    return head.size() >= mark.size() && std::equal(mark.begin(), mark.end(), head.begin());
}

/// zlib's own state, let go whatever happens
struct Inflater {
    z_stream stream{};
    Inflater() {
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
            throw ZipError("damaged compressed data");
    }
    ~Inflater() { inflateEnd(&stream); }
    Inflater(const Inflater&) = delete;
    Inflater& operator=(const Inflater&) = delete;
};

} // namespace

ZipFile::ZipFile(const std::filesystem::path& file) : in_(file, std::ios::binary) {
    std::error_code error;
    const std::uint64_t length = std::filesystem::file_size(file, error);
    if (!in_ || error)
        throw ZipError("the file can't be read");
    const std::vector<unsigned char> head = bytes(0, std::min<std::uint64_t>(length, 8));
    if (startsWith(head, {0x37, 0x7a, 0xbc, 0xaf, 0x27, 0x1c}))
        throw ZipError("this is a 7z archive named .zip, not a zip archive", "7z");
    if (startsWith(head, {0x52, 0x61, 0x72, 0x21, 0x1a, 0x07}))
        throw ZipError("this is a RAR archive named .zip, not a zip archive", "rar");
    if (length < kEndSize)
        throw ZipError("not a zip archive");
    // The end record is in the last 22 bytes and a comment: the one whose comment runs to the end, else the
    // last
    const std::uint64_t tailStart = length - std::min<std::uint64_t>(length, kEndSize + 0xffff);
    const std::vector<unsigned char> tail = bytes(tailStart, length - tailStart);
    std::optional<std::size_t> end;
    for (std::size_t i = tail.size() - kEndSize + 1; i-- > 0;) {
        if (u32(tail, i) != kEndMark)
            continue;
        if (!end)
            end = i;
        if (u16(tail, i + 20) == tail.size() - (i + kEndSize)) {
            end = i;
            break;
        }
    }
    if (!end)
        throw ZipError("not a zip archive");
    const std::uint32_t count = u16(tail, *end + 10);
    const std::uint32_t size = u32(tail, *end + 12);
    const std::uint32_t offset = u32(tail, *end + 16);
    if (u16(tail, *end + 4) != 0 || u16(tail, *end + 6) != 0 || u16(tail, *end + 8) != count)
        throw ZipError("multi-part archives are not supported");
    if (count == 0xffff || size == 0xffffffff || offset == 0xffffffff)
        throw ZipError("zip64 archives are not supported: zip the package without zip64");
    if (count > kPackageMostFiles)
        throw ZipError("the archive holds more than " + std::to_string(kPackageMostFiles) + " entries");
    if (static_cast<std::uint64_t>(offset) + size > tailStart + *end)
        throw ZipError("the archive's directory is damaged");
    directory_ = offset;

    const std::vector<unsigned char> list = bytes(offset, size);
    std::set<std::string> seen;
    std::uint64_t total = 0;
    std::size_t at = 0;
    for (std::uint32_t n = 0; n < count; n++) {
        if (at + kCentralSize > list.size() || u32(list, at) != kCentralMark)
            throw ZipError("the archive's directory is damaged");
        const std::uint32_t flags = u16(list, at + 8);
        const std::uint32_t method = u16(list, at + 10);
        const std::uint32_t nameLength = u16(list, at + 28);
        const std::size_t next = at + kCentralSize + nameLength + u16(list, at + 30) + u16(list, at + 32);
        if (next > list.size())
            throw ZipError("the archive's directory is damaged");
        ZipEntry entry;
        const auto name = list.begin() + static_cast<std::ptrdiff_t>(at + kCentralSize);
        // As the browser reads a name: what isn't UTF-8 becomes U+FFFD
        entry.path = toUtf8(fromUtf8(std::string(name, name + nameLength)));
        entry.crc = u32(list, at + 16);
        entry.compressed = u32(list, at + 20);
        entry.size = u32(list, at + 24);
        entry.offset = u32(list, at + 42);
        entry.deflated = method == 8;
        at = next;
        if (entry.path.ends_with('/'))
            continue;
        if ((flags & 1) != 0)
            throw ZipError(entry.path + " is encrypted");
        if (method != 0 && method != 8)
            throw ZipError(entry.path + " uses compression method " + std::to_string(method) +
                           ": only stored and deflated entries are read");
        if (entry.compressed == 0xffffffff || entry.size == 0xffffffff || entry.offset == 0xffffffff)
            throw ZipError("zip64 archives are not supported: zip the package without zip64");
        if (method == 0 && entry.compressed != entry.size)
            throw ZipError(entry.path + ": damaged entry (stored, yet its sizes differ)");
        if (!seen.insert(entry.path).second)
            throw ZipError(entry.path + " is in the archive twice");
        total += entry.size;
        if (total > kPackageMostBytes)
            throw ZipError("the package is larger than 2 GB uncompressed");
        entries_.push_back(std::move(entry));
    }
}

std::vector<unsigned char> ZipFile::bytes(std::uint64_t from, std::uint64_t count) {
    std::vector<unsigned char> out(static_cast<std::size_t>(count));
    in_.clear();
    in_.seekg(static_cast<std::streamoff>(from));
    in_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(count));
    if (static_cast<std::uint64_t>(in_.gcount()) != count)
        throw ZipError("the file can't be read");
    return out;
}

void ZipFile::read(const ZipEntry& entry, const ByteSink& to) {
    const auto refuse = [&](const std::string& why) { throw ZipError(entry.path + ": " + why); };
    if (entry.offset + kLocalSize > directory_)
        refuse("damaged entry");
    const std::vector<unsigned char> local = bytes(entry.offset, kLocalSize);
    if (u32(local, 0) != kLocalMark)
        refuse("damaged entry");
    std::uint64_t at = entry.offset + kLocalSize + u16(local, 26) + u16(local, 28);
    if (at + entry.compressed > directory_)
        refuse("the archive is cut short");

    uLong crc = crc32(0, nullptr, 0);
    std::uint64_t written = 0;
    const auto give = [&](const unsigned char* data, std::size_t count) {
        // Stopped before it can fill the disk
        if (written + count > entry.size)
            refuse("an entry inflates past its stated size");
        crc = crc32(crc, data, static_cast<uInt>(count));
        written += count;
        to(std::as_bytes(std::span(data, count)));
    };
    std::uint64_t left = entry.compressed;
    const auto piece = [&] {
        const std::uint64_t count = std::min<std::uint64_t>(left, kPiece);
        std::vector<unsigned char> out = bytes(at, count);
        at += count;
        left -= count;
        return out;
    };
    if (!entry.deflated) {
        while (left > 0) {
            const std::vector<unsigned char> raw = piece();
            give(raw.data(), raw.size());
        }
    } else {
        Inflater inflater;
        std::vector<unsigned char> out(kPiece);
        int state = Z_OK;
        while (state != Z_STREAM_END && left > 0) {
            std::vector<unsigned char> raw = piece();
            inflater.stream.next_in = raw.data();
            inflater.stream.avail_in = static_cast<uInt>(raw.size());
            do {
                inflater.stream.next_out = out.data();
                inflater.stream.avail_out = static_cast<uInt>(out.size());
                state = inflate(&inflater.stream, Z_NO_FLUSH);
                if (state != Z_OK && state != Z_STREAM_END && state != Z_BUF_ERROR)
                    refuse("damaged compressed data");
                give(out.data(), out.size() - inflater.stream.avail_out);
            } while (state != Z_STREAM_END && inflater.stream.avail_out == 0);
        }
        // Cut short, or with something after its end: the browser's DecompressionStream takes neither
        if (state != Z_STREAM_END || inflater.stream.avail_in > 0 || left > 0)
            refuse("damaged compressed data");
        if (written != entry.size)
            refuse("an entry is shorter than its stated size");
    }
    if (crc != entry.crc)
        refuse("checksum mismatch (the archive is damaged)");
}

bool isArchiveJunk(const std::string& path) {
    const auto lower = [](std::string s) {
        std::ranges::transform(s, s.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        return s;
    };
    if (path.starts_with("__MACOSX/") || path.find("/__MACOSX/") != std::string::npos)
        return true;
    const std::string name = path.substr(path.rfind('/') + 1);
    return name == ".DS_Store" || lower(name) == "thumbs.db";
}

} // namespace lcd
