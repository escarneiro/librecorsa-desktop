#include "app/content_downloads.hpp"

#include "content/mod_store.hpp"

#include <QCryptographicHash>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>

#include <sstream>
#include <system_error>

namespace lcd {

namespace fs = std::filesystem;

namespace {

/// A catalogue is a few hundred kilobytes; more is no catalogue
constexpr qint64 kMostCatalogue = 32LL * 1024 * 1024;
/// A server that sends nothing for so long has stopped
constexpr int kSilentMs = 30'000;

QString textOf(const std::string& s) {
    return QString::fromStdString(s);
}

/// A reply is let go in its own `finished`: later, not there
struct Later {
    void operator()(QNetworkReply* reply) const { reply->deleteLater(); }
};
using Owned = std::unique_ptr<QNetworkReply, Later>;

std::string wholeFile(const fs::path& file) {
    QFile f(QString::fromStdU16String(file.u16string()));
    if (!f.open(QIODevice::ReadOnly) || f.size() > kMostCatalogue)
        return {};
    return f.readAll().toStdString();
}

bool writeWhole(const fs::path& file, const std::string& data) {
    QSaveFile f(QString::fromStdU16String(file.u16string()));
    return f.open(QIODevice::WriteOnly) &&
           f.write(data.data(), static_cast<qint64>(data.size())) == static_cast<qint64>(data.size()) &&
           f.commit();
}

/// What the player is told of a download or question that failed
QString whyOf(QNetworkReply* reply, bool timedOut) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    switch (status) {
    case 404:
        return "The content server doesn't have it (any more)";
    case 410:
        return "It is no longer handed out: its author asked for that";
    case 429:
        return "The content server has had too many downloads from this address: try again in a minute";
    default:
        break;
    }
    if (timedOut)
        return "The content server stopped answering: try again to go on from where it stopped";
    if (status >= 400)
        return QString("The content server answered %1").arg(status);
    return "The content server can't be reached: " + reply->errorString();
}

} // namespace

ContentDownloads::ContentDownloads(QObject* parent)
    : ContentDownloads(*publicKeyOf(LCD_CATALOGUE_KEY), parent) {}

ContentDownloads::ContentDownloads(PublicKey key, QObject* parent) : QObject(parent), key_(key) {}

void ContentDownloads::setFolder(fs::path folder) {
    folder_ = std::move(folder);
    catalogue_.reset();
    etag_.clear();
    // The last good one, checked again: it may be old, but it is the maintainer's
    const fs::path kept = folder_ / ".catalogue";
    const std::string text = wholeFile(kept / "catalogue.json");
    const std::string signature = wholeFile(kept / "catalogue.json.sig");
    if (!text.empty()) {
        CatalogueRead read = readCatalogue(text, std::as_bytes(std::span(signature)), key_);
        if (read.catalogue) {
            catalogue_ = std::move(read.catalogue);
            etag_ = wholeFile(kept / "etag");
        }
    }
    installed_.clear();
    std::istringstream lines(wholeFile(kept / "installed.txt"));
    for (std::string id, sha; lines >> id >> sha;)
        installed_[id] = sha;
}

void ContentDownloads::keepInstalled() const {
    std::error_code error;
    fs::create_directories(folder_ / ".catalogue", error);
    std::string text;
    for (const auto& [id, sha] : installed_)
        text += id + " " + sha + "\n";
    writeWhole(folder_ / ".catalogue" / "installed.txt", text);
}

bool ContentDownloads::current(const QString& packageId) const {
    const CataloguePackage* p = catalogue_ ? catalogue_->package(packageId.toStdString()) : nullptr;
    const auto it = installed_.find(packageId.toStdString());
    std::error_code error;
    return p && it != installed_.end() && it->second == p->sha256 && fs::is_directory(folder_ / p->id, error);
}

bool ContentDownloads::outdated(const QString& packageId) const {
    const CataloguePackage* p = catalogue_ ? catalogue_->package(packageId.toStdString()) : nullptr;
    const auto it = installed_.find(packageId.toStdString());
    std::error_code error;
    return p && it != installed_.end() && it->second != p->sha256 && fs::is_directory(folder_ / p->id, error);
}

ContentDownloads::~ContentDownloads() {
    if (reply_) {
        reply_->disconnect(this);
        reply_->abort();
        delete reply_.data();
    }
    if (asking_) {
        asking_->disconnect(this);
        asking_->abort();
        delete asking_.data();
    }
}

void ContentDownloads::setServer(const QString& address, bool allowed) {
    if (address != server_)
        etag_.clear();
    server_ = address;
    allowed_ = allowed;
}

QNetworkRequest ContentDownloads::request(const QString& path) const {
    QNetworkRequest r(QUrl(server_ + "/" + path));
    r.setHeader(QNetworkRequest::UserAgentHeader, QString("LibreCorsa-Desktop/%1").arg(LCD_VERSION));
    // Where the server moved, over https only if it was on https
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setTransferTimeout(kSilentMs);
    return r;
}

void ContentDownloads::refresh() {
    if (!allowed_ || server_.isEmpty() || folder_.empty() || asking_)
        return;
    QNetworkRequest r = request("catalogue.json");
    if (catalogue_ && !etag_.empty())
        r.setRawHeader("If-None-Match", QByteArray::fromStdString(etag_));
    asking_ = network_.get(r);
    connect(asking_, &QNetworkReply::finished, this,
            [this, reply = asking_.data()] { catalogueCame(reply); });
}

void ContentDownloads::catalogueCame(QNetworkReply* reply) {
    Owned owned(reply);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 304) {
        asking_ = nullptr;
        emit answered();
        return;
    }
    if (reply->error() != QNetworkReply::NoError || status != 200 ||
        reply->bytesAvailable() > kMostCatalogue) {
        asking_ = nullptr;
        emit catalogueFailed(reply->error() != QNetworkReply::NoError || status != 200
                                 ? whyOf(reply, reply->error() == QNetworkReply::OperationCanceledError)
                                 : QString("The content server's catalogue is too large"));
        emit answered();
        return;
    }
    const std::string text = reply->readAll().toStdString();
    const std::string etag = reply->rawHeader("ETag").toStdString();
    // Its signature straight after: the pair is taken together or not at all
    asking_ = network_.get(request("catalogue.json.sig"));
    connect(asking_, &QNetworkReply::finished, this, [this, text, etag, second = asking_.data()] {
        if (signatureCame(text, second) && !etag.empty()) {
            etag_ = etag;
            writeWhole(folder_ / ".catalogue" / "etag", etag);
        }
        emit answered();
    });
}

bool ContentDownloads::signatureCame(const std::string& text, QNetworkReply* reply) {
    Owned owned(reply);
    asking_ = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        emit catalogueFailed(whyOf(reply, reply->error() == QNetworkReply::OperationCanceledError));
        return false;
    }
    const std::string signature = reply->read(128).toStdString();
    CatalogueRead read = readCatalogue(text, std::as_bytes(std::span(signature)), key_,
                                       catalogue_ ? catalogue_->published : 0);
    if (!read.catalogue) {
        emit catalogueFailed(textOf(read.error));
        return false;
    }
    catalogue_ = std::move(read.catalogue);
    keep(text, signature);
    emit catalogueChanged();
    return true;
}

void ContentDownloads::keep(const std::string& text, const std::string& signature) {
    std::error_code error;
    fs::create_directories(folder_ / ".catalogue", error);
    // The signature first: a catalogue without its own is never kept
    fs::remove(folder_ / ".catalogue" / "catalogue.json", error);
    if (writeWhole(folder_ / ".catalogue" / "catalogue.json.sig", signature))
        writeWhole(folder_ / ".catalogue" / "catalogue.json", text);
}

QString ContentDownloads::download(const QString& packageId) {
    if (folder_.empty())
        return "There is no folder for downloads";
    if (!allowed_)
        return "Downloads are switched off in Settings";
    if (!catalogue_)
        return "The content server's catalogue hasn't come yet";
    const CataloguePackage* package = catalogue_->package(packageId.toStdString());
    if (package == nullptr)
        return "The content server doesn't offer " + packageId;
    if (const auto it = progress_.find(packageId);
        it != progress_.end() && it->second.state != Progress::State::Failed)
        return {};
    progress_[packageId] = {Progress::State::Queued, 0, package->bytes, {}};
    queue_.push_back(packageId);
    emit progressed(packageId);
    next();
    return {};
}

void ContentDownloads::cancel(const QString& packageId) {
    const auto it = progress_.find(packageId);
    if (it == progress_.end() || it->second.state == Progress::State::Checking)
        return;
    if (packageId == coming_ && reply_) {
        // `finished` comes at once, and takes it as the player's doing
        coming_.clear();
        reply_->abort();
    }
    std::erase(queue_, packageId);
    progress_.erase(packageId);
    emit progressed(packageId);
    next();
}

void ContentDownloads::forget(const QString& packageId) {
    if (installed_.erase(packageId.toStdString()) > 0)
        keepInstalled();
}

std::optional<ContentDownloads::Progress> ContentDownloads::progress(const QString& packageId) const {
    const auto it = progress_.find(packageId);
    return it == progress_.end() ? std::nullopt : std::optional(it->second);
}

fs::path ContentDownloads::partOf(const CataloguePackage& package) const {
    return folder_ / ".parts" / (package.sha256.substr(0, 16) + ".part");
}

void ContentDownloads::next() {
    if (reply_ || !coming_.isEmpty() || queue_.empty())
        return;
    const QString id = queue_.front();
    queue_.pop_front();
    const CataloguePackage* package = catalogue_ ? catalogue_->package(id.toStdString()) : nullptr;
    if (package == nullptr) {
        fail(id, "The content server doesn't offer it any more");
        next();
        return;
    }
    begin(*package);
}

void ContentDownloads::begin(const CataloguePackage& package) {
    const QString id = textOf(package.id);
    coming_ = id;
    const fs::path part = partOf(package);
    std::error_code error;
    fs::create_directories(part.parent_path(), error);
    file_ = std::make_unique<QFile>(QString::fromStdU16String(part.u16string()));
    if (!file_->open(QIODevice::ReadWrite)) {
        coming_.clear();
        fail(id, "The download can't be written: " + file_->errorString());
        next();
        return;
    }
    startedAt_ = static_cast<std::uint64_t>(file_->size());
    if (startedAt_ > package.bytes) {
        file_->resize(0);
        startedAt_ = 0;
    }
    file_->seek(static_cast<qint64>(startedAt_));
    progress_[id] = {Progress::State::Downloading, startedAt_, package.bytes, {}};
    emit progressed(id);
    if (startedAt_ == package.bytes) {
        // All of it came before: only the check is left
        file_->close();
        file_.reset();
        progress_[id].state = Progress::State::Checking;
        emit progressed(id);
        check(package, part);
        return;
    }
    QNetworkRequest r = request(textOf(package.file));
    if (startedAt_ > 0)
        r.setRawHeader("Range",
                       QByteArray("bytes=") + QByteArray::number(static_cast<qulonglong>(startedAt_)) + "-");
    resumed_ = false;
    reply_ = network_.get(r);
    connect(reply_, &QNetworkReply::readyRead, this, &ContentDownloads::bodyCame);
    connect(reply_, &QNetworkReply::finished, this, &ContentDownloads::finished);
}

void ContentDownloads::bodyCame() {
    if (!reply_ || !file_)
        return;
    const int status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 && status != 206) {
        // `finished` says why
        reply_->readAll();
        return;
    }
    if (!resumed_) {
        resumed_ = true;
        // A server that sends all of it again (200), or another range than asked: from the start
        const QByteArray range = reply_->rawHeader("Content-Range");
        const QByteArray wanted = "bytes " + QByteArray::number(static_cast<qulonglong>(startedAt_)) + "-";
        if (status == 200 || !range.startsWith(wanted)) {
            file_->resize(0);
            file_->seek(0);
            startedAt_ = 0;
            if (status != 200) {
                reply_->abort();
                return;
            }
        }
    }
    const QByteArray piece = reply_->readAll();
    Progress& p = progress_[coming_];
    if (file_->write(piece) != piece.size()) {
        const QString why = "The download can't be written: " + file_->errorString();
        reply_->disconnect(this);
        reply_->abort();
        reply_->deleteLater();
        reply_ = nullptr;
        file_.reset();
        const QString id = coming_;
        coming_.clear();
        fail(id, why);
        next();
        return;
    }
    p.got = static_cast<std::uint64_t>(file_->pos());
    emit progressed(coming_);
}

void ContentDownloads::finished() {
    Owned reply(reply_.data());
    reply_ = nullptr;
    if (reply)
        reply->disconnect(this);
    const QString id = coming_;
    coming_.clear();
    const std::uint64_t got = file_ ? static_cast<std::uint64_t>(file_->size()) : 0;
    file_.reset();
    // Cancelled by the player: what came stays for a later try
    if (id.isEmpty() || !reply) {
        next();
        return;
    }
    const CataloguePackage* package = catalogue_ ? catalogue_->package(id.toStdString()) : nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // It answered, and stopped on the way: what came is kept
    const bool brokeOff = (status == 200 || status == 206) && reply->error() != QNetworkReply::NoError;
    if (reply->error() != QNetworkReply::NoError || (status != 200 && status != 206) || package == nullptr) {
        fail(id, package == nullptr ? QString("The content server doesn't offer it any more")
                 : brokeOff ? QString("The download broke off (%1): try again to go on from where it stopped")
                                  .arg(reply->errorString())
                            : whyOf(reply.get(), reply->error() == QNetworkReply::OperationCanceledError));
        next();
        return;
    }
    if (got < package->bytes) {
        fail(id, "The download broke off: try again to go on from where it stopped");
        next();
        return;
    }
    progress_[id].state = Progress::State::Checking;
    emit progressed(id);
    check(*package, partOf(*package));
}

void ContentDownloads::check(CataloguePackage package, fs::path part) {
    coming_ = textOf(package.id);
    checking_ = std::jthread([this, package = std::move(package), part = std::move(part), folder = folder_] {
        QString why;
        QFile file(QString::fromStdU16String(part.u16string()));
        QCryptographicHash sha(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !sha.addData(&file)) {
            why = "The download can't be read back: " + file.errorString();
        } else if (file.close(), sha.result().toHex().toStdString() != package.sha256) {
            why = "The download came out damaged (its checksum is wrong) and was thrown away: try again";
            std::error_code error;
            fs::remove(part, error);
        } else {
            const InstallResult result = installPackageFrom(part, folder);
            if (result.manifest) {
                std::error_code error;
                fs::remove(part, error);
            } else {
                why = "It can't be installed:";
                for (const std::string& e : result.errors)
                    why += " " + textOf(e) + ";";
                why.chop(1);
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, id = textOf(package.id), sha = package.sha256, why] {
                coming_.clear();
                if (why.isEmpty()) {
                    installed_[id.toStdString()] = sha;
                    keepInstalled();
                    progress_.erase(id);
                    emit progressed(id);
                    emit installed(id);
                } else {
                    fail(id, why);
                }
                next();
            },
            Qt::QueuedConnection);
    });
}

void ContentDownloads::fail(const QString& id, const QString& why) {
    progress_[id] = {Progress::State::Failed, progress_[id].got, progress_[id].total, why};
    emit progressed(id);
    emit failed(id, why);
}

} // namespace lcd
