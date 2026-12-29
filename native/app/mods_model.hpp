#pragma once

#include "content/game_content.hpp"
#include "content/mod_store.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace lcd {

/// The Mods panel (the web's ModsPanel): the packages found, switched on and off, imported into the player's
/// own folder and removed from it, and the folders to choose one from. What changes shows in the game when it
/// starts again. In QML as `scene.mods`.
class ModsModel : public QObject {
    Q_OBJECT
    /// [{id, name, version, detail, source, on, usable, removable, errors, more}]
    Q_PROPERTY(QVariantList packages READ packages NOTIFY changed)
    /// How many are switched on
    Q_PROPERTY(int on READ on NOTIFY changed)
    /// Something changed since the program started
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    /// What is being done, "import" or "remove", and to what; "" for nothing
    Q_PROPERTY(QString busy READ busy NOTIFY changed)
    Q_PROPERTY(QString busyWith READ busyWith NOTIFY changed)
    /// What went wrong last: {title, errors, more, foreign}; empty for nothing
    Q_PROPERTY(QVariantMap note READ note NOTIFY changed)
    /// The player's own folder of packages, as the system writes it
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    /// The folder looked in for a package: its path, the one above ("" for none), its zips or folders [{name,
    /// path, kind, detail}] with kind "zip", "package" or "folder", and whether some were left out
    Q_PROPERTY(QVariantMap shelf READ shelf NOTIFY shelfChanged)

public:
    using QObject::QObject;
    ~ModsModel() override;

    /// Where packages are, and those found there at the start
    void setPlaces(ContentPlaces places, const GameContent& found);
    /// How a package's folder is taken away, and why it couldn't be ("" when it was): to the system's trash
    /// unless set
    void setRemover(std::function<std::string(const std::filesystem::path&)> remover) {
        remover_ = std::move(remover);
    }

    QVariantList packages() const { return packages_; }
    int on() const;
    bool restartNeeded() const { return changed_; }
    QString busy() const { return busy_; }
    QString busyWith() const { return busyWith_; }
    QVariantMap note() const { return note_; }
    QString folder() const;
    QVariantMap shelf() const { return shelf_; }

    /// Reads the packages again, as when the panel opens
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void switchPackage(const QString& id, bool on);
    /// A zip or a folder on the disk. On another thread; `busy` says while it runs.
    Q_INVOKABLE void importFrom(const QString& path);
    Q_INVOKABLE void remove(const QString& id);
    /// The player's own folder, made if there is none, in the system's file manager
    Q_INVOKABLE void openFolder();
    /// Places to start looking from: [{name, path}]
    Q_INVOKABLE QVariantList startingPoints() const;
    /// Looks in a folder ("" for the usual one) for zips, or for folders
    Q_INVOKABLE void look(const QString& path, bool folders);
    Q_INVOKABLE void forgetNote();

signals:
    void changed();
    void shelfChanged();
    /// Something went well, to say in passing
    void done(const QString& what);
    /// The packages switched off, to keep
    void switchedOff(const std::vector<std::string>& ids);

private:
    struct Listed {
        std::vector<ContentPackage> packages;
        std::vector<std::uintmax_t> bytes;
    };
    static Listed listed(const ContentPlaces& places);
    void show(const Listed& listed);
    /// What another thread does, and what is then done on this one
    using Work = std::function<std::function<void()>()>;
    /// One after the other
    void run(Work work);
    void next();
    void refuse(const QString& title, const std::vector<std::string>& errors,
                const std::string& foreign = {});

    ContentPlaces places_;
    std::map<QString, std::filesystem::path> removable_;
    std::function<std::string(const std::filesystem::path&)> remover_;
    QVariantList packages_;
    bool changed_ = false;
    QString busy_;
    QString busyWith_;
    QVariantMap note_;
    QVariantMap shelf_;
    std::jthread worker_;
    bool working_ = false;
    std::deque<Work> waiting_;
};

} // namespace lcd
