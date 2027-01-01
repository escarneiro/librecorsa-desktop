#pragma once

#include "content/content_catalogue.hpp"

#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>

class QNetworkReply;

namespace lcd {

/// The cars and circuits the content server offers (native/packaging/content-server): its signed catalogue,
/// kept in the downloads' folder so the browsers have it offline too, and the packages fetched one at a time,
/// resumed after a break, checked against the catalogue's sha256 and installed there by the Mods panel's
/// installer. It only fetches when asked; the owner reads the game's content anew on `installed`.
class ContentDownloads : public QObject {
    Q_OBJECT

public:
    struct Progress {
        enum class State { Queued, Downloading, Checking, Failed };
        State state = State::Queued;
        std::uint64_t got = 0;
        std::uint64_t total = 0;
        /// Why it failed, for the player
        QString error;
    };

    /// `key` is the one whose signatures it takes: by default the program's own (catalogue-key.txt's)
    explicit ContentDownloads(QObject* parent = nullptr);
    explicit ContentDownloads(PublicKey key, QObject* parent = nullptr);
    ~ContentDownloads() override;

    /// The downloads' folder (made when needed), where `.catalogue/` keeps the last good catalogue and
    /// `.parts/` what is half downloaded: its kept catalogue is read at once. Before anything is asked
    void setFolder(std::filesystem::path folder);
    const std::filesystem::path& folder() const { return folder_; }

    /// The server's address (no `/` at its end), and whether the game may ask it at all (Settings)
    void setServer(const QString& address, bool allowed);
    bool allowed() const { return allowed_; }
    const QString& server() const { return server_; }

    /// The newest good catalogue, from the server or kept from before; none before any
    const Catalogue* catalogue() const { return catalogue_ ? &*catalogue_ : nullptr; }
    /// Asks the server for its catalogue, unless it is asked already (`catalogueChanged` or
    /// `catalogueFailed`)
    void refresh();

    /// Downloads and installs a package of the catalogue, after those asked for before it
    /// @returns why it can't, or "" when it is queued (or is on its way already)
    QString download(const QString& packageId);
    /// Stops one (what came stays for a later try) or takes it out of the queue
    void cancel(const QString& packageId);
    /// A package asked for and not yet installed, or failed: none for others
    std::optional<Progress> progress(const QString& packageId) const;
    /// It was downloaded, and is the catalogue's version
    bool current(const QString& packageId) const;
    /// It was downloaded, and the catalogue has another version
    bool outdated(const QString& packageId) const;
    /// A catalogue taken without its signature or the server, for the self-test, which never asks it
    void pretendCatalogue(Catalogue catalogue) {
        catalogue_ = std::move(catalogue);
        emit catalogueChanged();
    }
    /// It is gone from the folder (the Mods panel removed it): downloaded again, it is new
    void forget(const QString& packageId);

signals:
    /// A refresh has ended, whatever came of it
    void answered();
    void catalogueChanged();
    void catalogueFailed(const QString& why);
    /// Its progress changed (or it has none now)
    void progressed(const QString& packageId);
    /// It is in the folder now
    void installed(const QString& packageId);
    void failed(const QString& packageId, const QString& why);

private:
    void keep(const std::string& text, const std::string& signature);
    void keepInstalled() const;
    void catalogueCame(QNetworkReply* reply);
    bool signatureCame(const std::string& text, QNetworkReply* reply);
    void next();
    void begin(const CataloguePackage& package);
    void bodyCame();
    void finished();
    void fail(const QString& id, const QString& why);
    /// After the whole file came: its sha256 and the install, off the window's thread
    void check(CataloguePackage package, std::filesystem::path part);
    QNetworkRequest request(const QString& path) const;
    std::filesystem::path partOf(const CataloguePackage& package) const;

    PublicKey key_;
    std::filesystem::path folder_;
    QString server_;
    bool allowed_ = false;
    QNetworkAccessManager network_;
    std::optional<Catalogue> catalogue_;
    std::string etag_;
    /// What was downloaded, by id: the sha256 of its zip (`.catalogue/installed.txt`)
    std::map<std::string, std::string> installed_;
    QPointer<QNetworkReply> asking_;

    std::deque<QString> queue_;
    std::map<QString, Progress> progress_;
    /// The one coming now
    QPointer<QNetworkReply> reply_;
    QString coming_;
    std::unique_ptr<QFile> file_;
    bool resumed_ = false;
    std::uint64_t startedAt_ = 0;
    /// The check and install of the last one, while they run
    std::jthread checking_;
};

} // namespace lcd
