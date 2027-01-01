#include "app/package_hashes.hpp"

#include <QCryptographicHash>
#include <QFile>

#include <chrono>
#include <system_error>
#include <vector>

namespace lcd {

std::string hashOfPackage(const std::filesystem::path& folder) {
    // In the order of the web's `sort`, which is that of the paths' UTF-16
    std::map<std::u16string, std::string> files;
    std::error_code error;
    for (auto it = std::filesystem::recursive_directory_iterator(folder, error);
         !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
        if (!it->is_regular_file(error))
            continue;
        QFile file(QString::fromStdU16String(it->path().u16string()));
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
            return {};
        files[it->path().lexically_relative(folder).generic_u16string()] =
            hash.result().toHex().toStdString();
    }
    if (error || files.empty())
        return {};
    QCryptographicHash whole(QCryptographicHash::Sha256);
    for (const auto& [path, hash] : files)
        whole.addData(QString::fromStdU16String(path).toUtf8() + '\t' + QByteArray::fromStdString(hash) +
                      '\n');
    return whole.result().toHex().toStdString();
}

std::string PackageHashes::of(const std::filesystem::path& folder) {
    if (const auto found = known_.find(folder); found != known_.end())
        return found->second;
    const auto coming = coming_.find(folder);
    if (coming == coming_.end()) {
        coming_.emplace(folder, std::async(std::launch::async, hashOfPackage, folder));
        return {};
    }
    if (coming->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return {};
    known_[folder] = coming->second.get();
    coming_.erase(coming);
    return known_[folder];
}

} // namespace lcd
