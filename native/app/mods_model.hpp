#pragma once

#include "app/content_downloads.hpp"
#include "app/converter.hpp"
#include "content/game_content.hpp"
#include "content/mod_store.hpp"

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QVariantList>

#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace lcd {

/// The Mods panel (the web's ModsPanel): the packages found, switched on and off, imported into the player's
/// own folder and removed from it, and the folders to choose one from. What changes shows in the game when it
/// starts again. In QML as `scene.mods`.
class ModsModel : public QObject {
    Q_OBJECT
    /// [{id, name, version, detail, source, on, usable, removable, errors, more, kind, picture}]; `kind` is
    /// "car", "circuit" or "livery", `picture` a file's URL or ""
    Q_PROPERTY(QVariantList packages READ packages NOTIFY changed)
    /// How many are switched on
    Q_PROPERTY(int on READ on NOTIFY changed)
    /// Something changed since the program started
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    /// What is being done, "import" or "remove", and to what; "" for nothing
    Q_PROPERTY(QString busy READ busy NOTIFY changed)
    Q_PROPERTY(QString busyWith READ busyWith NOTIFY changed)
    /// What went wrong last: {title, errors, more, foreign, path}; empty for nothing. `foreign` is what
    /// `foreignContent` made of the file at `path`.
    Q_PROPERTY(QVariantMap note READ note NOTIFY changed)
    /// The player's own folder of packages, as the system writes it
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    /// It is the usual one; and it is there, or can be made when something is imported
    Q_PROPERTY(bool usualFolder READ usualFolder NOTIFY changed)
    Q_PROPERTY(bool folderThere READ folderThere NOTIFY changed)
    /// The folder looked in, for what `look` was asked to: {path, shown, above, entries, more, loading,
    /// hint}, `above` "" at the top. An entry is {name, path, kind, detail}; its kind "folder", "archive",
    /// "package", or a `Convertible`'s, which has {inside, file, archive, key, imported} too.
    Q_PROPERTY(QVariantMap shelf READ shelf NOTIFY shelfChanged)
    /// The keys of the cars and circuits picked for the converter
    Q_PROPERTY(QStringList picked READ picked NOTIFY pickedChanged)
    /// There is a circuit among them
    Q_PROPERTY(bool pickedCircuits READ pickedCircuits NOTIFY pickedChanged)
    Q_PROPERTY(QObject* converter READ converterPanel CONSTANT)
    /// Whose cars and circuits come with the game: [{title, lead}], for the Credits panel, `lead` in styled text
    Q_PROPERTY(QVariantList shippedCredits READ shippedCredits NOTIFY changed)
    /// The downloaded packages the content server has a newer version of, and those coming, by id: {size,
    /// state ("", "queued", "downloading", "checking", "failed"), progress 0 to 1, error}
    Q_PROPERTY(QVariantMap updates READ updates NOTIFY updatesChanged)

public:
    explicit ModsModel(QObject* parent = nullptr);
    ~ModsModel() override;

    QVariantList shippedCredits() const { return shippedCredits_; }

    /// Where packages are, and those found there at the start
    /// @param usual the player's own folder when none was chosen
    void setPlaces(ContentPlaces places, const GameContent& found, std::filesystem::path usual);
    /// How a package's folder is taken away, and why it couldn't be ("" when it was): to the system's trash
    /// unless set
    void setRemover(std::function<std::string(const std::filesystem::path&)> remover) {
        remover_ = std::move(remover);
    }

    /// What was downloaded, for its updates; what the panel removes of it is downloaded anew when asked
    void setDownloads(ContentDownloads* downloads);
    QVariantMap updates() const;
    /// Downloads the server's version of a downloaded package, or stops it
    Q_INVOKABLE void updatePackage(const QString& id);
    Q_INVOKABLE void cancelUpdate(const QString& id);

    QVariantList packages() const { return packages_; }
    int on() const;
    bool restartNeeded() const { return changed_; }
    QString busy() const { return busy_; }
    QString busyWith() const { return busyWith_; }
    QVariantMap note() const { return note_; }
    QString folder() const;
    bool usualFolder() const { return !places_.own || *places_.own == usual_; }
    bool folderThere() const;
    QVariantMap shelf() const { return shelf_; }
    QStringList picked() const { return picked_.keys(); }
    bool pickedCircuits() const;
    Converter& converter() { return converter_; }
    QObject* converterPanel() { return &converter_; }

    /// Reads the packages again, as when the panel opens
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void switchPackage(const QString& id, bool on);
    /// An archive or a folder on the disk. On another thread; `busy` says while it runs.
    Q_INVOKABLE void importFrom(const QString& path);
    Q_INVOKABLE void remove(const QString& id);
    /// The player's own folder, made if there is none, in the system's file manager
    Q_INVOKABLE void openFolder();
    /// Makes another folder the player's own, "" for the usual one. False when nothing can be written there,
    /// with `note` saying so. The packages in the one before stay there.
    Q_INVOKABLE bool useFolder(const QString& path);
    /// Places to start looking from: [{name, path}]; with "game", Assetto Corsa's own first
    Q_INVOKABLE QVariantList startingPoints(const QString& what) const;
    /// Looks in a folder ("" for the first starting point) for "archive" packages, a "folder" that is one, a
    /// "place" to keep packages in, or another "game"'s cars and circuits, for which it may be an archive too
    Q_INVOKABLE void look(const QString& path, const QString& what);
    /// Picks one of the shelf's cars and circuits for the converter, or puts it back; all of them, or none
    Q_INVOKABLE void pick(const QString& key);
    Q_INVOKABLE void pickAll(bool all);
    Q_INVOKABLE void convertPicked();
    Q_INVOKABLE void forgetNote();

signals:
    void changed();
    void shelfChanged();
    void pickedChanged();
    /// Something went well, to say in passing
    void done(const QString& what);
    /// The packages switched off, to keep
    void switchedOff(const std::vector<std::string>& ids);
    /// The player's own folder, to keep; none for the usual one
    void folderChosen(const std::optional<std::string>& folder);
    void updatesChanged();

private:
    ContentDownloads* downloads_ = nullptr;
    /// The downloaded packages listed
    std::set<QString> downloaded_;

    struct Listed {
        std::vector<ContentPackage> packages;
        std::vector<std::uintmax_t> bytes;
        std::vector<QString> imported;
    };
    static Listed listed(const ContentPlaces& places);
    void show(const Listed& listed);
    /// What another thread does, and what is then done on this one
    using Work = std::function<std::function<void()>()>;
    /// One after the other
    void run(Work work);
    void next();
    void readAnew();
    void refuse(const QString& title, const std::vector<std::string>& errors,
                const std::string& foreign = {});

    /// The shelf's entries for the converter, read on another thread
    static QVariantMap lookForGame(const QString& path, const std::vector<QString>& imported);

    ContentPlaces places_;
    std::filesystem::path usual_;
    /// Where the packages found were imported from: the folders' names
    std::vector<QString> imported_;
    /// Shelf entries by their key
    QMap<QString, QVariantMap> picked_;
    Converter converter_;
    /// Counts what was looked for: only the last answer is shown
    int looks_ = 0;
    std::map<QString, std::filesystem::path> removable_;
    std::function<std::string(const std::filesystem::path&)> remover_;
    QVariantList shippedCredits_;
    QVariantList packages_;
    bool changed_ = false;
    QString busy_;
    QString busyWith_;
    QVariantMap note_;
    QVariantMap shelf_;
    std::jthread worker_;
    bool working_ = false;
    std::deque<Work> waiting_;
    /// Last: it waits for what still looks
    QThreadPool lookers_;
};

} // namespace lcd
