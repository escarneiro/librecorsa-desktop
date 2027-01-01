#pragma once

#include "content/mod_store.hpp"

#include <filesystem>
#include <memory>

namespace lcd {

/// A .7z or .rar (RAR 4 and 5) archive, read by libarchive. Such an archive is one long stream: a file that comes
/// before the last one read takes another pass, so ask for them in `files()`' order. Small files passed on the way
/// are kept for later. Throws a ZipError, as `read` does.
std::unique_ptr<PackageSource> packedSource(const std::filesystem::path& archive);

/// What a file is by its first bytes, whatever its name: "7z", "rar", or "" for neither
std::string packedKind(const std::filesystem::path& file);

} // namespace lcd
