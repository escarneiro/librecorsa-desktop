#include "app/mods_model.hpp"

#include "content/convertible.hpp"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>

#include <algorithm>

namespace lcd {

namespace {

namespace fs = std::filesystem;

/// Of a list of problems, the first few (the web's `SHOWN_ERRORS`)
constexpr std::size_t kShownErrors = 8;
/// Of a folder's zips or folders
constexpr int kMostOnShelf = 300;
/// Assetto Corsa's own folder of cars has hundreds
constexpr int kMostForGame = 1500;
/// The mark an import leaves in its package: the folder it came from
constexpr const char* kImportedFrom = "imported-from.txt";
/// The archives an import reads
const QStringList kArchives{"*.zip", "*.7z", "*.rar"};

fs::path pathOf(const QString& path) {
    return {path.toStdU16String()};
}
QString textOf(const fs::path& path) {
    return QString::fromStdU16String(path.generic_u16string());
}

/// The web's `formatSize`
QString sizeText(std::uintmax_t bytes) {
    if (bytes == 0)
        return {};
    const double mb = static_cast<double>(bytes) / 1024.0 / 1024.0;
    return mb >= 1.0 ? QString::number(mb, 'f', 1) + " MB"
                     : QString::number(std::max(1LL, qRound64(static_cast<double>(bytes) / 1024.0))) + " KB";
}

std::uintmax_t bytesIn(const fs::path& folder) {
    std::uintmax_t sum = 0;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (std::error_code none; it->is_regular_file(none))
            if (const std::uintmax_t size = it->file_size(none); !none)
                sum += size;
    return sum;
}

QString counted(std::size_t n, const char* one, const char* more) {
    return QString("%1 %2").arg(n).arg(QLatin1String(n == 1 ? one : more));
}

QString countsOf(const Manifest& m) {
    QStringList parts;
    if (m.tracks && !m.tracks->empty())
        parts << counted(m.tracks->size(), "circuit", "circuits");
    if (m.cars && !m.cars->empty())
        parts << counted(m.cars->size(), "car", "cars");
    if (m.skins && !m.skins->empty())
        parts << counted(m.skins->size(), "livery", "liveries");
    return parts.join(" · ");
}

QStringList firstOf(const std::vector<std::string>& errors) {
    QStringList out;
    for (std::size_t i = 0; i < errors.size() && i < kShownErrors; i++)
        out << QString::fromStdString(errors[i]);
    return out;
}
int moreThan(const std::vector<std::string>& errors) {
    return static_cast<int>(errors.size() - std::min(errors.size(), kShownErrors));
}

std::string toTrash(const fs::path& folder) {
    QFile file(textOf(folder));
    if (file.moveToTrash())
        return {};
    return "It can't be moved to the trash (" + file.errorString().toStdString() +
           "). Delete its folder yourself: " + textOf(folder).toStdString();
}

/// Steam's own folders, wherever it was installed
std::vector<fs::path> steamFolders() {
#ifdef Q_OS_WIN
    const QSettings steam("HKEY_CURRENT_USER\\Software\\Valve\\Steam", QSettings::NativeFormat);
    std::vector<fs::path> out{pathOf("C:/Program Files (x86)/Steam")};
    if (const QString path = steam.value("SteamPath").toString(); !path.isEmpty())
        out.push_back(pathOf(path));
    return out;
#else
    const fs::path home = pathOf(QDir::homePath());
    return {home / ".steam/steam", home / ".local/share/Steam",
            home / ".var/app/com.valvesoftware.Steam/data/Steam",
            home / "snap/steam/common/.local/share/Steam", home / "Library/Application Support/Steam"};
#endif
}

QString kindText(const QString& kind) {
    return kind == "ac-car"          ? "Assetto Corsa car"
           : kind == "ac-track"      ? "Assetto Corsa circuit"
           : kind == "sd-car"        ? "Speed Dreams car"
           : kind == "sd-track"      ? "Speed Dreams circuit"
           : kind == "blender-track" ? "Blender circuit"
                                     : "";
}

/// A file's text as a player's program wrote it: UTF-8, else Windows' own letters
QString looseText(const std::string& bytes) {
    const QString text = QString::fromStdString(bytes);
    return text.contains(QChar(QChar::ReplacementCharacter)) ? QString::fromLatin1(bytes) : text;
}

/// The picture a package shows itself with: its first car's
QString pictureOf(const ContentPackage& p) {
    if (!p.manifest || !p.manifest->cars)
        return {};
    for (const ManifestCar& car : *p.manifest->cars) {
        const fs::path thumb =
            (p.folder / fs::path(std::u8string(car.model.begin(), car.model.end()))).parent_path() /
            "thumb.webp";
        if (std::error_code none; fs::is_regular_file(thumb, none))
            return QUrl::fromLocalFile(textOf(thumb)).toString();
    }
    return {};
}
const char* kindOf(const Manifest& m) {
    return m.cars && !m.cars->empty() ? "car" : m.tracks && !m.tracks->empty() ? "circuit" : "livery";
}

/// How the game takes a file that is another game's or another archive
QString foreignTitle(const std::string& kind, const QString& name) {
    if (kind == "ac-car")
        return name + " is an Assetto Corsa car, not a LibreCorsa mod package.";
    if (kind == "ac-track")
        return name + " is an Assetto Corsa circuit, not a LibreCorsa mod package.";
    if (kind == "sd")
        return name + " is a Speed Dreams circuit or car, not a LibreCorsa mod package.";
    return name + " contains another archive, not a mod package.";
}

} // namespace

ModsModel::ModsModel(QObject* parent) : QObject(parent), converter_(this) {
    lookers_.setMaxThreadCount(1);
    connect(&converter_, &Converter::installed, this, [this] {
        changed_ = true;
        emit changed();
        refresh();
    });
}

ModsModel::~ModsModel() {
    // An import is finished first, or its folder would be left half written
    if (worker_.joinable())
        worker_.join();
}

namespace {

/// "By AHZA · CC BY 4.0. Map data ...", its author and licence links
QVariantMap creditRow(const ShippedCredit& c) {
    const auto linked = [](const std::string& words, const std::optional<std::string>& href) {
        const QString shown = QString::fromStdString(words).toHtmlEscaped();
        return href && !href->empty()
                   ? "<a href=\"" + QString::fromStdString(*href).toHtmlEscaped() + "\">" + shown + "</a>"
                   : shown;
    };
    QString lead = "By " + linked(c.credit.author, c.credit.authorUrl ? c.credit.authorUrl : c.credit.url) + " · " +
                   linked(c.credit.license, c.credit.licenseUrl) + ".";
    if (c.credit.note)
        lead += " " + QString::fromStdString(*c.credit.note).toHtmlEscaped();
    return {{"title", QString::fromStdString(c.name)}, {"lead", lead}, {"car", c.car}};
}

bool comesWithGame(const ContentPackage& p) {
    return p.source == ContentPackage::Source::BuiltIn || p.source == ContentPackage::Source::Shipped;
}

} // namespace

void ModsModel::setPlaces(ContentPlaces places, const GameContent& found, fs::path usual) {
    places_ = std::move(places);
    usual_ = std::move(usual);
    if (places_.own)
        converter_.setModFolder(*places_.own);
    shippedCredits_.clear();
    if (places_.shipped)
        for (const ShippedCredit& c : lcd::shippedCredits(*places_.shipped))
            shippedCredits_.append(creditRow(c));
    // Their sizes come when the panel first opens
    show({found.packages, std::vector<std::uintmax_t>(found.packages.size(), 0), {}});
}

ModsModel::Listed ModsModel::listed(const ContentPlaces& places) {
    Listed out{readGameContent(places).packages, {}, {}};
    for (const ContentPackage& p : out.packages) {
        out.bytes.push_back(comesWithGame(p) ? 0 : bytesIn(p.folder));
        if (QFile from(textOf(p.folder / kImportedFrom)); from.open(QIODevice::ReadOnly))
            out.imported.push_back(QString::fromUtf8(from.read(4096)).trimmed().toLower());
    }
    return out;
}

void ModsModel::show(const Listed& listed) {
    packages_.clear();
    removable_.clear();
    downloaded_.clear();
    imported_ = listed.imported;
    for (std::size_t i = 0; i < listed.packages.size(); i++) {
        const ContentPackage& p = listed.packages[i];
        // The game's own, as the web's own cars, aren't mods
        if (comesWithGame(p))
            continue;
        const QString id = QString::fromStdString(p.id);
        const bool own = p.source == ContentPackage::Source::Own;
        const bool downloaded = p.source == ContentPackage::Source::Downloaded;
        const bool removable =
            (own && places_.own && isInFolder(p.folder, *places_.own)) ||
            (downloaded && places_.downloaded && isInFolder(p.folder, *places_.downloaded));
        if (downloaded)
            downloaded_.insert(id);
        if (removable)
            removable_[id] = p.folder;
        QStringList detail{p.manifest ? QString::fromStdString(p.manifest->credit.author) : QString(), id,
                           p.manifest ? countsOf(*p.manifest) : QString(), sizeText(listed.bytes[i])};
        detail.removeAll(QString());
        packages_.append(QVariantMap{{"id", id},
                                     {"name", QString::fromStdString(p.name)},
                                     {"version", QString::fromStdString(p.version)},
                                     {"detail", detail.join(" · ")},
                                     {"source", own          ? "Mods folder"
                                                : downloaded ? "Downloaded"
                                                             : "Other folder"},
                                     {"downloaded", downloaded},
                                     {"on", !places_.off.contains(p.id)},
                                     {"usable", p.manifest.has_value()},
                                     {"removable", removable},
                                     {"errors", firstOf(p.errors)},
                                     {"more", moreThan(p.errors)},
                                     {"kind", p.manifest ? kindOf(*p.manifest) : ""},
                                     {"picture", pictureOf(p)}});
    }
    emit changed();
    emit updatesChanged();
}

void ModsModel::setDownloads(ContentDownloads* downloads) {
    downloads_ = downloads;
    for (const auto signal : {&ContentDownloads::progressed, &ContentDownloads::installed})
        connect(downloads_, signal, this, &ModsModel::updatesChanged);
    connect(downloads_, &ContentDownloads::catalogueChanged, this, &ModsModel::updatesChanged);
}

QVariantMap ModsModel::updates() const {
    QVariantMap out;
    if (!downloads_)
        return out;
    for (const QString& id : downloaded_) {
        const std::optional<ContentDownloads::Progress> p = downloads_->progress(id);
        if (!p && !downloads_->outdated(id))
            continue;
        const CataloguePackage* offered =
            downloads_->catalogue() ? downloads_->catalogue()->package(id.toStdString()) : nullptr;
        QVariantMap update{{"size", offered ? sizeText(offered->bytes) : QString()},
                           {"state", ""},
                           {"progress", 0.0},
                           {"error", ""}};
        if (p) {
            using State = ContentDownloads::Progress::State;
            update["state"] = p->state == State::Queued        ? "queued"
                              : p->state == State::Downloading ? "downloading"
                              : p->state == State::Checking    ? "checking"
                                                               : "failed";
            update["progress"] =
                p->total > 0 ? static_cast<double>(p->got) / static_cast<double>(p->total) : 0.0;
            update["error"] = p->error;
        }
        out[id] = update;
    }
    return out;
}

void ModsModel::updatePackage(const QString& id) {
    if (!downloads_)
        return;
    if (const QString why = downloads_->download(id); !why.isEmpty()) {
        refuse(QString("Couldn't update %1:").arg(id), {why.toStdString()});
        emit changed();
    }
}

void ModsModel::cancelUpdate(const QString& id) {
    if (downloads_)
        downloads_->cancel(id);
}

int ModsModel::on() const {
    return static_cast<int>(std::ranges::count_if(packages_, [](const QVariant& p) {
        const QVariantMap map = p.toMap();
        return map["on"].toBool() && map["usable"].toBool();
    }));
}

QString ModsModel::folder() const {
    return places_.own ? QDir::toNativeSeparators(textOf(*places_.own)) : QString();
}

void ModsModel::run(Work work) {
    waiting_.push_back(std::move(work));
    if (!working_)
        next();
}

void ModsModel::next() {
    if (waiting_.empty())
        return;
    working_ = true;
    worker_ = std::jthread([this, work = std::move(waiting_.front())] {
        std::function<void()> then = work();
        QMetaObject::invokeMethod(
            this,
            [this, then = std::move(then)] {
                working_ = false;
                then();
                if (!working_)
                    next();
            },
            Qt::QueuedConnection);
    });
    waiting_.pop_front();
}

void ModsModel::refresh() {
    // What waits reads them again itself
    if (waiting_.empty())
        readAnew();
}

void ModsModel::readAnew() {
    run([this, places = places_] { return [this, found = listed(places)] { show(found); }; });
}

void ModsModel::switchPackage(const QString& id, bool on) {
    const std::string key = id.toStdString();
    if (on)
        places_.off.erase(key);
    else
        places_.off.insert(key);
    for (QVariant& p : packages_) {
        QVariantMap map = p.toMap();
        if (map["id"] == id) {
            map["on"] = on;
            p = map;
        }
    }
    changed_ = true;
    emit switchedOff({places_.off.begin(), places_.off.end()});
    emit changed();
}

void ModsModel::refuse(const QString& title, const std::vector<std::string>& errors,
                       const std::string& foreign) {
    note_ = {{"title", title},
             {"errors", firstOf(errors)},
             {"more", moreThan(errors)},
             {"foreign", QString::fromStdString(foreign)}};
}

void ModsModel::forgetNote() {
    if (note_.isEmpty())
        return;
    note_.clear();
    emit changed();
}

void ModsModel::importFrom(const QString& path) {
    if (!busy_.isEmpty() || !places_.own)
        return;
    const QString name = QFileInfo(path).fileName();
    busy_ = "import";
    busyWith_ = name;
    note_.clear();
    emit changed();
    run([this, name, path, from = pathOf(path), places = places_] {
        InstallResult result = installPackageFrom(from, *places.own);
        return [this, name, path, result = std::move(result), found = listed(places)] {
            busy_.clear();
            if (result.manifest) {
                changed_ = true;
                const QString title = QString::fromStdString(result.manifest->name);
                const QString version = QString::fromStdString(result.manifest->version);
                emit done(result.replaced ? QString("Updated %1 to %2.").arg(title, version)
                                          : QString("Installed %1 %2.").arg(title, version));
            } else if (!result.foreign.empty()) {
                refuse(foreignTitle(result.foreign, name), {}, result.foreign);
                note_["path"] = path;
            } else {
                refuse(QString("Couldn't install %1:").arg(name), result.errors);
            }
            show(found);
        };
    });
}

void ModsModel::remove(const QString& id) {
    const auto found = removable_.find(id);
    if (!busy_.isEmpty() || found == removable_.end())
        return;
    QString name = id;
    for (const QVariant& p : std::as_const(packages_))
        if (p.toMap()["id"] == id)
            name = p.toMap()["name"].toString();
    busy_ = "remove";
    busyWith_ = name;
    note_.clear();
    emit changed();
    // Imported again later it starts switched on, as any new one does
    ContentPlaces after = places_;
    after.off.erase(id.toStdString());
    run([this, id, name, after, folder = found->second, remover = remover_ ? remover_ : toTrash] {
        const std::string problem = remover(folder);
        return [this, id, name, problem, left = listed(after)] {
            busy_.clear();
            if (problem.empty()) {
                changed_ = true;
                // Offered again, as new
                if (downloads_ && downloaded_.contains(id))
                    downloads_->forget(id);
                if (places_.off.erase(id.toStdString()) > 0)
                    emit switchedOff({places_.off.begin(), places_.off.end()});
            } else {
                refuse(QString("Couldn't remove %1:").arg(name), {problem});
            }
            show(left);
        };
    });
}

void ModsModel::openFolder() {
    if (!places_.own)
        return;
    const QString path = textOf(*places_.own);
    if (QDir().mkpath(path) && QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        return;
    refuse("Couldn't open folder:", {folder().toStdString()});
    emit changed();
}

bool ModsModel::folderThere() const {
    // The usual one is made when it is needed; another may be on a disk that isn't connected
    std::error_code none;
    return usualFolder() || fs::is_directory(*places_.own, none);
}

bool ModsModel::useFolder(const QString& path) {
    if (!busy_.isEmpty() || !converter_.running().isEmpty())
        return false;
    const fs::path folder = path.isEmpty() ? usual_ : pathOf(QDir::cleanPath(path));
    if (!path.isEmpty()) {
        const auto no = [&](const char* why) {
            refuse(QString("%1 can't be the mods folder:").arg(QDir::toNativeSeparators(path)), {why});
            emit changed();
            return false;
        };
        if (QFileInfo(path + "/mod.json").isFile())
            return no("It is a mod package itself: choose the folder that holds it.");
        // Being told that it can be written to isn't enough on Windows, or in a Flatpak
        QTemporaryFile trial(path + "/.librecorsa-XXXXXX");
        if (!trial.open())
            return no("Nothing can be written there.");
    }
    note_.clear();
    if (places_.own && *places_.own == folder) {
        emit changed();
        return true;
    }
    places_.own = folder;
    converter_.setModFolder(folder);
    changed_ = true;
    emit folderChosen(folder == usual_ ? std::nullopt : std::optional(QDir::cleanPath(path).toStdString()));
    emit changed();
    // Also when a reading waits: that one is of the folder before
    readAnew();
    return true;
}

QVariantList ModsModel::startingPoints(const QString& what) const {
    QVariantList out;
    QStringList seen;
    const auto add = [&](const QString& name, const QString& path) {
        if (path.isEmpty() || seen.contains(path) || !QFileInfo(path).isDir())
            return;
        seen << path;
        out.append(QVariantMap{{"name", name}, {"path", path}});
    };
    if (what == "game")
        for (const fs::path& game : assettoCorsaFolders(steamFolders())) {
            add("Assetto Corsa's cars", textOf(game / "content" / "cars"));
            add("Assetto Corsa's circuits", textOf(game / "content" / "tracks"));
        }
    if (what == "place" && places_.own)
        add("In use now", textOf(*places_.own));
    add("Downloads", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    add("Documents", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    add("Desktop", QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    add("Home", QDir::homePath());
    // Windows' drives; elsewhere the one root
    const QFileInfoList drives = QDir::drives();
    for (const QFileInfo& drive : drives)
        add(drives.size() == 1 && drive.absoluteFilePath() == "/"
                ? QString("Computer")
                : QDir::toNativeSeparators(drive.absoluteFilePath()),
            drive.absoluteFilePath());
    return out;
}

void ModsModel::look(const QString& path, const QString& what) {
    QString at = path;
    if (at.isEmpty()) {
        const QVariantList places = startingPoints(what);
        at = places.isEmpty() ? QDir::homePath() : places.first().toMap()["path"].toString();
    }
    looks_++;
    if (what == "game") {
        const QString above = QFileInfo(at).absolutePath();
        shelf_ = {{"path", at},
                  {"shown", QDir::toNativeSeparators(at)},
                  {"above", QDir(at).isRoot() ? QString() : above},
                  {"entries", QVariantList()},
                  {"more", false},
                  {"loading", true},
                  {"hint", QString()}};
        emit shelfChanged();
        // Its folders are each looked into: hundreds, perhaps on a slow disk
        lookers_.start([this, at, look = looks_, imported = imported_] {
            const QVariantMap found = lookForGame(at, imported);
            QMetaObject::invokeMethod(
                this,
                [this, look, found] {
                    if (look != looks_)
                        return;
                    shelf_["loading"] = false;
                    shelf_.insert(found);
                    emit shelfChanged();
                },
                Qt::QueuedConnection);
        });
        return;
    }
    const bool folders = what != "archive";
    QDir dir(at);
    QVariantList entries;
    bool more = false;
    const auto add = [&](const QFileInfo& info, const char* kind, const QString& detail) {
        if (entries.size() >= kMostOnShelf) {
            more = true;
            return;
        }
        entries.append(QVariantMap{{"name", info.fileName()},
                                   {"path", info.absoluteFilePath()},
                                   {"kind", kind},
                                   {"detail", detail}});
    };
    // The newest first: most likely the one just downloaded
    if (!folders)
        for (const QFileInfo& file : dir.entryInfoList(kArchives, QDir::Files | QDir::Readable, QDir::Time))
            add(file, "archive",
                sizeText(static_cast<std::uintmax_t>(file.size())) + " · " +
                    QLocale(QLocale::English).toString(file.lastModified().date(), "d MMM yyyy"));
    for (const QFileInfo& sub :
         dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name | QDir::IgnoreCase))
        if (folders && QFileInfo(sub.absoluteFilePath() + "/mod.json").isFile())
            add(sub, "package", "Mod package");
        else
            add(sub, "folder", {});
    QDir above = dir;
    const bool top = dir.isRoot() || !above.cdUp();
    shelf_ = {{"path", dir.absolutePath()},
              {"shown", QDir::toNativeSeparators(dir.absolutePath())},
              {"above", top ? QString() : above.absolutePath()},
              {"entries", entries},
              {"more", more},
              {"loading", false},
              {"hint", QString()}};
    emit shelfChanged();
}

QVariantMap ModsModel::lookForGame(const QString& path, const std::vector<QString>& imported) {
    QVariantList entries;
    bool more = false;
    const auto add = [&](const QVariantMap& entry) {
        if (entries.size() < kMostForGame)
            entries.append(entry);
        else
            more = true;
    };
    const auto convertible = [&](FolderTree& tree, const Convertible& item, const QString& from,
                                 bool archive) {
        const QString folder = QString::fromStdString(item.name);
        const QString kind = QString::fromStdString(item.kind);
        const QString own = looseText(ownNameOf(tree, item)).trimmed();
        const QString inside = QString::fromStdString(item.path);
        return QVariantMap{{"name", own.isEmpty() ? folder : own},
                           {"path", from},
                           {"kind", kind},
                           {"detail", own.isEmpty() ? kindText(kind) : kindText(kind) + " · " + folder},
                           {"inside", inside},
                           {"file", QString::fromStdString(item.file)},
                           {"archive", archive},
                           {"key", from + "\n" + inside},
                           {"imported", std::ranges::find(imported, folder.toLower()) != imported.end()}};
    };
    QString hint;
    try {
        const QFileInfo at(path);
        if (at.isFile()) {
            const std::unique_ptr<PackageSource> source = archiveSource(pathOf(path));
            const std::unique_ptr<FolderTree> tree = archiveTree(*source);
            for (const Convertible& item : convertiblesIn(*tree, at.completeBaseName().toStdString()))
                add(convertible(*tree, item, path, true));
            if (entries.isEmpty())
                hint = QString::fromStdString(whatElse(*tree));
            if (entries.isEmpty() && hint.isEmpty())
                hint = "No circuit or car was recognised in this archive.";
            return {{"entries", entries}, {"more", more}, {"hint", hint}};
        }
        const QDir dir(path);
        // The folder may be a car's or circuit's own
        const std::unique_ptr<FolderTree> own = diskTree(pathOf(path));
        if (Convertible item = convertibleAt(*own, ""); !item.kind.empty()) {
            item.name = at.fileName().toStdString();
            add(convertible(*own, item, at.absoluteFilePath(), false));
            return {{"entries", entries}, {"more", more}, {"hint", hint}};
        }
        for (const QFileInfo& sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable,
                                                      QDir::Name | QDir::IgnoreCase)) {
            const std::unique_ptr<FolderTree> tree = diskTree(pathOf(sub.absoluteFilePath()));
            Convertible item = convertibleAt(*tree, "");
            item.name = sub.fileName().toStdString();
            if (!item.kind.empty())
                add(convertible(*tree, item, sub.absoluteFilePath(), false));
            else
                add({{"name", sub.fileName()},
                     {"path", sub.absoluteFilePath()},
                     {"kind", "folder"},
                     {"detail", ""}});
        }
        for (const QFileInfo& file :
             dir.entryInfoList(kArchives, QDir::Files | QDir::Readable, QDir::Time)) {
            add({{"name", file.fileName()},
                 {"path", file.absoluteFilePath()},
                 {"kind", "archive"},
                 {"detail", sizeText(static_cast<std::uintmax_t>(file.size()))}});
        }
    } catch (const std::exception& why) {
        hint = QString::fromUtf8(why.what());
    }
    if (entries.isEmpty() && hint.isEmpty())
        hint = "Nothing in this folder.";
    return {{"entries", entries}, {"more", more}, {"hint", hint}};
}

void ModsModel::pick(const QString& key) {
    if (picked_.remove(key) == 0)
        for (const QVariant& e : shelf_["entries"].toList())
            if (const QVariantMap entry = e.toMap(); entry["key"] == key && !key.isEmpty())
                picked_[key] = entry;
    emit pickedChanged();
}

void ModsModel::pickAll(bool all) {
    picked_.clear();
    if (all)
        for (const QVariant& e : shelf_["entries"].toList())
            if (const QVariantMap entry = e.toMap(); entry.contains("key"))
                picked_[entry["key"].toString()] = entry;
    emit pickedChanged();
}

bool ModsModel::pickedCircuits() const {
    return std::ranges::any_of(
        picked_, [](const QVariantMap& e) { return isCircuitKind(e["kind"].toString().toStdString()); });
}

void ModsModel::convertPicked() {
    std::vector<Converter::Item> items;
    for (const QVariantMap& e : std::as_const(picked_))
        items.push_back({pathOf(e["path"].toString()), e["inside"].toString().toStdString(),
                         e["archive"].toBool(), e["kind"].toString().toStdString(),
                         e["file"].toString().toStdString(), e["name"].toString()});
    converter_.convert(std::move(items));
    // Kept when it didn't start, as without its tools
    if (!converter_.running().isEmpty()) {
        picked_.clear();
        emit pickedChanged();
    }
}

} // namespace lcd
