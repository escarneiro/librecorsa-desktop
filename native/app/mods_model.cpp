#include "app/mods_model.hpp"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace lcd {

namespace {

namespace fs = std::filesystem;

/// Of a list of problems, the first few (the web's `SHOWN_ERRORS`)
constexpr std::size_t kShownErrors = 8;
/// Of a folder's zips or folders
constexpr int kMostOnShelf = 300;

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

/// How the game takes a file that is another game's or another archive
QString foreignTitle(const std::string& kind, const QString& name) {
    if (kind == "ac-car")
        return name + " is an Assetto Corsa car, not a LibreCorsa mod package.";
    if (kind == "ac-track")
        return name + " is an Assetto Corsa circuit, not a LibreCorsa mod package.";
    if (kind == "sd")
        return name + " is a Speed Dreams circuit or car, not a LibreCorsa mod package.";
    if (kind == "7z" || kind == "rar")
        return name + " is a ." + QString::fromStdString(kind) + " archive. Only .zip files can be imported.";
    return name + " contains another archive, not a mod package.";
}

} // namespace

ModsModel::~ModsModel() {
    // An import is finished first, or its folder would be left half written
    if (worker_.joinable())
        worker_.join();
}

void ModsModel::setPlaces(ContentPlaces places, const GameContent& found) {
    places_ = std::move(places);
    // Their sizes come when the panel first opens
    show({found.packages, std::vector<std::uintmax_t>(found.packages.size(), 0)});
}

ModsModel::Listed ModsModel::listed(const ContentPlaces& places) {
    Listed out{readGameContent(places).packages, {}};
    for (const ContentPackage& p : out.packages)
        out.bytes.push_back(p.source == ContentPackage::Source::BuiltIn ? 0 : bytesIn(p.folder));
    return out;
}

void ModsModel::show(const Listed& listed) {
    packages_.clear();
    removable_.clear();
    for (std::size_t i = 0; i < listed.packages.size(); i++) {
        const ContentPackage& p = listed.packages[i];
        // The game's own, as the web's own cars, aren't mods
        if (p.source == ContentPackage::Source::BuiltIn)
            continue;
        const QString id = QString::fromStdString(p.id);
        const bool own = p.source == ContentPackage::Source::Own;
        const bool removable = own && places_.own && isInFolder(p.folder, *places_.own);
        if (removable)
            removable_[id] = p.folder;
        QStringList detail{p.manifest ? QString::fromStdString(p.manifest->credit.author) : QString(), id,
                           p.manifest ? countsOf(*p.manifest) : QString(), sizeText(listed.bytes[i])};
        detail.removeAll(QString());
        packages_.append(QVariantMap{{"id", id},
                                     {"name", QString::fromStdString(p.name)},
                                     {"version", QString::fromStdString(p.version)},
                                     {"detail", detail.join(" · ")},
                                     {"source", own ? "Mods folder" : "Other folder"},
                                     {"on", !places_.off.contains(p.id)},
                                     {"usable", p.manifest.has_value()},
                                     {"removable", removable},
                                     {"errors", firstOf(p.errors)},
                                     {"more", moreThan(p.errors)}});
    }
    emit changed();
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
    if (!waiting_.empty())
        return;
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
    run([this, name, from = pathOf(path), places = places_] {
        InstallResult result = installPackageFrom(from, *places.own);
        return [this, name, result = std::move(result), found = listed(places)] {
            busy_.clear();
            if (result.manifest) {
                changed_ = true;
                const QString title = QString::fromStdString(result.manifest->name);
                const QString version = QString::fromStdString(result.manifest->version);
                emit done(result.replaced ? QString("Updated %1 to %2.").arg(title, version)
                                          : QString("Installed %1 %2.").arg(title, version));
            } else if (!result.foreign.empty()) {
                refuse(foreignTitle(result.foreign, name), {}, result.foreign);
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

QVariantList ModsModel::startingPoints() const {
    QVariantList out;
    QStringList seen;
    const auto add = [&](const QString& name, const QString& path) {
        if (path.isEmpty() || seen.contains(path) || !QFileInfo(path).isDir())
            return;
        seen << path;
        out.append(QVariantMap{{"name", name}, {"path", path}});
    };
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

void ModsModel::look(const QString& path, bool folders) {
    QString at = path;
    if (at.isEmpty()) {
        const QVariantList places = startingPoints();
        at = places.isEmpty() ? QDir::homePath() : places.first().toMap()["path"].toString();
    }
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
        for (const QFileInfo& file : dir.entryInfoList({"*.zip"}, QDir::Files | QDir::Readable, QDir::Time))
            add(file, "zip",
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
              {"more", more}};
    emit shelfChanged();
}

} // namespace lcd
