#include "content/packed_archive.hpp"

#include <archive.h>
#include <archive_entry.h>
#include <zlib.h>

#include <algorithm>
#include <fstream>
#include <optional>
#include <string_view>
#include <unordered_map>

#ifndef _WIN32
#include <locale.h>
#endif

namespace lcd {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kPiece = 256 * 1024;
/// Files kept while passing them, and how much of them in all
constexpr std::uint64_t kSmall = 64 * 1024;
constexpr std::uint64_t kMostKept = 64 * 1024 * 1024;
/// What an archive may unpack to: these, and a multiple of its own size (the web's launcher's)
constexpr std::uint64_t kMostUnpacked = 48ULL << 30;
constexpr std::uint64_t kUsualUnpacked = 2ULL << 30;
constexpr std::uint64_t kMostTimes = 200;
constexpr std::size_t kMostFiles = 200'000;

constexpr std::string_view kRar4{"Rar!\x1a\x07\x00", 7};
constexpr std::string_view kRar5{"Rar!\x1a\x07\x01\x00", 8};
constexpr std::string_view k7z{"7z\xbc\xaf\x27\x1c", 6};
constexpr const char* kUnpackIt = ": unpack it with another program, then choose its folder";

/// libarchive gives names in the thread's character set, which has to have them all
class Utf8Names {
public:
#ifdef _WIN32
    Utf8Names() = default;
#else
    Utf8Names() {
        static const locale_t utf8 = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
        if (utf8 != nullptr)
            before_ = uselocale(utf8);
    }
    ~Utf8Names() {
        if (before_ != nullptr)
            uselocale(before_);
    }

private:
    locale_t before_ = nullptr;

public:
#endif
    Utf8Names(const Utf8Names&) = delete;
    Utf8Names& operator=(const Utf8Names&) = delete;
};

std::string headOf(const fs::path& file, std::size_t most) {
    std::ifstream in(file, std::ios::binary);
    std::string out(most, '\0');
    in.read(out.data(), static_cast<std::streamsize>(most));
    out.resize(static_cast<std::size_t>(in.gcount()));
    return out;
}

/// The numbers of a RAR block's header, one after the other, the lowest byte first
class Header {
public:
    explicit Header(std::string_view bytes) : bytes_(bytes) {}
    /// RAR 5's: seven bits a byte
    std::uint64_t number() {
        std::uint64_t out = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            const std::uint64_t byte = fixed(1);
            out |= (byte & 0x7f) << shift;
            if ((byte & 0x80) == 0)
                return out;
        }
        throw ZipError("the archive's directory is damaged");
    }
    std::uint64_t fixed(int bytes) {
        std::uint64_t out = 0;
        for (int i = 0; i < bytes; i++) {
            if (at_ >= bytes_.size())
                throw ZipError("the archive's directory is damaged");
            out |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes_[at_++])) << (8 * i);
        }
        return out;
    }
    std::size_t at() const { return at_; }

private:
    std::string_view bytes_;
    std::size_t at_ = 0;
};

using Checksums = std::vector<std::optional<std::uint32_t>>;

/// The CRC-32 that a RAR archive has for each of its files and folders, in its order; none for one with another kind of
/// checksum. libarchive itself doesn't look at those of files that are stored as they are.
Checksums checksumsIn(const fs::path& archive) {
    /// A block's header up to a file's checksum, at the longest
    constexpr std::size_t kStart = 80;
    std::ifstream in(archive, std::ios::binary);
    std::string bytes(kStart, '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(kRar5.size()));
    const bool five = bytes.starts_with(kRar5);
    std::uint64_t from = five ? kRar5.size() : kRar4.size();
    Checksums out;
    for (;;) {
        in.clear();
        in.seekg(static_cast<std::streamoff>(from));
        in.read(bytes.data(), static_cast<std::streamsize>(kStart));
        if (in.gcount() < 7)
            return out;
        Header header(std::string_view(bytes).substr(0, static_cast<std::size_t>(in.gcount())));
        std::uint64_t data = 0;
        if (five) {
            header.fixed(4);
            const std::uint64_t size = header.number();
            from += header.at() + size;
            const std::uint64_t type = header.number();
            const std::uint64_t flags = header.number();
            if (type == 5)
                return out;
            if ((flags & 1) != 0)
                header.number();
            if ((flags & 2) != 0)
                data = header.number();
            if (type == 2) {
                const std::uint64_t has = header.number();
                header.number(); // unpacked size
                header.number(); // attributes
                if ((has & 2) != 0)
                    header.fixed(4); // time
                out.push_back((has & 4) != 0 ? std::optional(static_cast<std::uint32_t>(header.fixed(4)))
                                             : std::nullopt);
            }
        } else {
            header.fixed(2);
            const std::uint64_t type = header.fixed(1);
            const std::uint64_t flags = header.fixed(2);
            const std::uint64_t size = header.fixed(2);
            if (type == 0x7b || size < 7)
                return out;
            from += size;
            if ((flags & 0x8000) != 0 || type == 0x74)
                data = header.fixed(4);
            if (type == 0x74) {
                header.fixed(4); // unpacked size
                header.fixed(1); // system
                out.emplace_back(static_cast<std::uint32_t>(header.fixed(4)));
                header.fixed(4 + 1 + 1 + 2); // time, version, method, name's length
                header.fixed(4);             // attributes
                if ((flags & 0x100) != 0)
                    data |= header.fixed(4) << 32;
            }
        }
        from += data;
    }
}

class PackedSource final : public PackageSource {
public:
    explicit PackedSource(fs::path archive) : archive_(std::move(archive)), kind_(packedKind(archive_)) {
        refuseParts();
        std::error_code error;
        const std::uint64_t size = fs::file_size(archive_, error);
        const std::uint64_t most = std::min(kMostUnpacked, std::max(kUsualUnpacked, size * kMostTimes));
        if (kind_ == "rar")
            checksums_ = checksumsIn(archive_);
        const Utf8Names names;
        open();
        std::uint64_t total = 0;
        while (archive_entry* entry = next()) {
            const char* name = archive_entry_pathname_utf8(entry);
            if (name == nullptr)
                throw ZipError("a file's name in the archive can't be read");
            const std::string path = name;
            if (archive_entry_is_encrypted(entry) != 0)
                throw ZipError(path + " is encrypted: archives with a password can't be read");
            if (archive_entry_hardlink(entry) != nullptr)
                throw ZipError(path + " is only a reference to another file" + kUnpackIt);
            const auto bytes = static_cast<std::uint64_t>(std::max<la_int64_t>(archive_entry_size(entry), 0));
            total += bytes;
            if (total > most || sizes_.size() >= kMostFiles)
                throw ZipError("the archive would unpack to more than any mod needs");
            if (!places_.emplace(path, sizes_.size()).second)
                throw ZipError(path + " is in the archive twice");
            sizes_.push_back(bytes);
            if (!isArchiveJunk(path))
                files_.emplace_back(path, bytes);
        }
        if (all_ != checksums_.size())
            checksums_.clear();
        reader_.reset();
    }

    void read(const std::string& path, const ByteSink& to) override {
        const std::size_t wanted = places_.at(path);
        if (const auto it = kept_.find(wanted); it != kept_.end()) {
            to(std::as_bytes(std::span(it->second)));
            return;
        }
        const Utf8Names names;
        if (!reader_ || at_ > wanted)
            open();
        while (archive_entry* entry = next()) {
            const std::size_t now = at_++;
            if (now == wanted) {
                give(path, sizes_[now], to);
                return;
            }
            if (sizes_[now] <= kSmall && keptBytes_ + sizes_[now] <= kMostKept && !kept_.contains(now))
                keep(now, archive_entry_pathname_utf8(entry));
        }
        throw ZipError(path + ": the archive is cut short");
    }

private:
    struct Close {
        void operator()(archive* a) const { archive_read_free(a); }
    };

    /// Archives in several parts and those whose very list has a password say so at their start
    void refuseParts() const {
        constexpr const char* kParts = "it is one part of an archive in several";
        constexpr const char* kPassword = "archives with a password can't be read";
        const std::string head = headOf(archive_, 64);
        if (head.starts_with(kRar4) && head.size() > 12) {
            const unsigned flags = static_cast<unsigned char>(head[10]);
            if ((flags & 0x01) != 0)
                throw ZipError(std::string(kParts) + kUnpackIt);
            if ((flags & 0x80) != 0)
                throw ZipError(kPassword);
        } else if (head.starts_with(kRar5)) {
            Header header(std::string_view(head).substr(kRar5.size()));
            header.fixed(4);
            header.number();
            const std::uint64_t type = header.number();
            if (type == 4)
                throw ZipError(kPassword);
            if ((header.number() & 1) != 0)
                header.number();
            if (type == 1 && (header.number() & 1) != 0)
                throw ZipError(std::string(kParts) + kUnpackIt);
        }
    }

    void open() {
        reader_.reset(archive_read_new());
        at_ = 0;
        all_ = 0;
        archive* a = reader_.get();
        if (a == nullptr)
            throw ZipError("the file can't be read");
        if (kind_ == "7z") {
            archive_read_support_format_7zip(a);
        } else {
            archive_read_support_format_rar(a);
            archive_read_support_format_rar5(a);
        }
#ifdef _WIN32
        const int done = archive_read_open_filename_w(a, archive_.c_str(), kPiece);
#else
        const int done = archive_read_open_filename(a, archive_.c_str(), kPiece);
#endif
        if (done != ARCHIVE_OK)
            throw ZipError(reason());
    }

    /// The next file, folders and links passed by; none at the end
    archive_entry* next() {
        archive_entry* entry = nullptr;
        for (;;) {
            const int done = archive_read_next_header(reader_.get(), &entry);
            if (done == ARCHIVE_EOF)
                return nullptr;
            if (done != ARCHIVE_OK && done != ARCHIVE_WARN) {
                const std::string why = reason();
                reader_.reset();
                throw ZipError(why);
            }
            all_++;
            if (archive_entry_filetype(entry) == AE_IFREG)
                return entry;
        }
    }

    /// The bytes of the file that `next` came to. Never more than it is said to have
    void give(const std::string& path, std::uint64_t size, const ByteSink& to) {
        std::vector<unsigned char> piece(kPiece);
        std::uint64_t given = 0;
        uLong crc = crc32(0, nullptr, 0);
        const std::optional<std::uint32_t> checksum =
            checksums_.empty() ? std::nullopt : checksums_[all_ - 1];
        for (;;) {
            const la_ssize_t count = archive_read_data(reader_.get(), piece.data(), piece.size());
            if (count == 0)
                break;
            if (count < 0) {
                const std::string why = reason();
                // libarchive (3.8.10) finds fault with what follows some files' last byte (sound banks in RAR 5):
                // the checksum tells
                if (given == size && checksum == crc)
                    break;
                reader_.reset();
                throw ZipError(path + ": " + why);
            }
            const auto bytes = static_cast<std::size_t>(count);
            if (given + bytes > size)
                throw ZipError(path + ": the file is longer than the archive says");
            crc = crc32(crc, piece.data(), static_cast<uInt>(bytes));
            given += bytes;
            to(std::as_bytes(std::span(piece.data(), bytes)));
        }
        if (given != size)
            throw ZipError(path + ": the file is shorter than the archive says");
        if (checksum && *checksum != crc)
            throw ZipError(path + ": checksum mismatch (the archive is damaged)");
    }

    void keep(std::size_t place, const char* name) {
        std::vector<char> bytes;
        try {
            give(name == nullptr ? "" : name, sizes_[place], [&](std::span<const std::byte> piece) {
                const auto* from = reinterpret_cast<const char*>(piece.data());
                bytes.insert(bytes.end(), from, from + piece.size());
            });
        } catch (const ZipError&) {
            // Said when that file itself is asked for
            if (!reader_)
                throw;
            return;
        }
        keptBytes_ += bytes.size();
        kept_.emplace(place, std::move(bytes));
    }

    /// Why libarchive stopped, in words for the player where it is a known limit of it
    std::string reason() const {
        const char* text = archive_error_string(reader_.get());
        const std::string why = text == nullptr ? "the archive is damaged" : text;
        const auto says = [&why](const char* what) { return why.find(what) != std::string::npos; };
        if (says("solid archive support"))
            return std::string("this kind of RAR archive (solid, RAR 4) can't be read") + kUnpackIt;
        if (says("ictionary size"))
            return std::string("this RAR archive was packed with a dictionary too large to be read") + kUnpackIt;
        if (says("ncrypt") || says("assphrase") || says("assword"))
            return "archives with a password can't be read";
        return "the archive can't be read (" + why + ")";
    }

    fs::path archive_;
    std::string kind_;
    std::unique_ptr<archive, Close> reader_;
    /// The place of the next file in `reader_`
    std::size_t at_ = 0;
    /// How many files, folders and links of `reader_` were passed
    std::size_t all_ = 0;
    /// A RAR's, of all those; empty when they aren't known
    Checksums checksums_;
    std::vector<std::uint64_t> sizes_;
    std::unordered_map<std::string, std::size_t> places_;
    std::unordered_map<std::size_t, std::vector<char>> kept_;
    std::uint64_t keptBytes_ = 0;
};

} // namespace

std::string packedKind(const fs::path& file) {
    const std::string head = headOf(file, kRar5.size());
    return head.starts_with(k7z) ? "7z" : head.starts_with(kRar4) || head.starts_with(kRar5) ? "rar" : "";
}

std::unique_ptr<PackageSource> packedSource(const fs::path& archive) {
    return std::make_unique<PackedSource>(archive);
}

} // namespace lcd
