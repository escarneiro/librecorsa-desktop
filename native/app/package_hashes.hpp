#pragma once

#include <filesystem>
#include <future>
#include <map>
#include <string>

namespace lcd {

/// By what two copies of a mod package are the same: the SHA-256 of its files' paths and theirs, as 64 digits
/// (the web's `packageHash`); empty if they can't be read
std::string hashOfPackage(const std::filesystem::path& folder);

/// Those of the packages asked for, each worked out once, on another thread
class PackageHashes {
public:
    /// Empty while it is worked out
    std::string of(const std::filesystem::path& folder);

private:
    std::map<std::filesystem::path, std::string> known_;
    std::map<std::filesystem::path, std::future<std::string>> coming_;
};

} // namespace lcd
