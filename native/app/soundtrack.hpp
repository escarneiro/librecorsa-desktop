#pragma once

#include "audio/music_director.hpp"
#include "audio/music_player.hpp"
#include "content/player_settings.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// The music as the screens show it: what plays, what there is in the player's folder. No music comes with
/// the program: the web version's belongs to its own site.
class Soundtrack : public QObject {
    Q_OBJECT
    /// This program can read music
    Q_PROPERTY(bool available READ available CONSTANT)
    /// Where the player's music goes
    Q_PROPERTY(QString folder READ folder NOTIFY tracksChanged)
    /// {id, title, by, pool ("menu", "race" or "results"), on}
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    /// What plays: "" for nothing
    Q_PROPERTY(QString title READ title NOTIFY playingChanged)
    Q_PROPERTY(QString composer READ composer NOTIFY playingChanged)
    /// Counts the pieces, for their notice
    Q_PROPERTY(int number READ number NOTIFY playingChanged)
    /// The music alone is off (the title screen's button)
    Q_PROPERTY(bool off READ off NOTIFY offChanged)
    /// The last piece has only just begun, and hasn't been dismissed
    Q_PROPERTY(bool announced READ announced NOTIFY announcedChanged)

public:
    explicit Soundtrack(QObject* parent = nullptr);
    ~Soundtrack() override;

    bool available() const { return readsMusic(); }
    void setFolder(std::filesystem::path folder);
    void follow(const AudioSettings& audio);
    /// Each frame
    /// @param now s, on any clock
    void update(double now, const MusicInputs& in);
    /// Before the program ends: the sound device goes
    void close();

    /// The show's piece could sound, and where in it that is (s)
    bool showExpected() const;
    std::optional<double> showAt() const;
    void jumpShow(double to);

    QString folder() const;
    QVariantList tracks() const;
    QString title() const { return title_; }
    QString composer() const { return composer_; }
    int number() const { return number_; }
    bool off() const { return audio_.musicMuted; }
    bool announced() const { return announced_; }

    Q_INVOKABLE void next();
    /// Looks into the folder again
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openFolder();
    /// A piece to be played or not
    Q_INVOKABLE void choose(const QString& id, bool on);

signals:
    void tracksChanged();
    void playingChanged();
    void offChanged();
    void announcedChanged();
    /// The pieces switched off, to be kept
    void switchedOff(const std::vector<std::string>& ids);
    void failed(const QString& why);

private:
    void announce(bool is);

    std::filesystem::path folder_;
    AudioSettings audio_;
    std::unique_ptr<MusicPlayer> player_;
    MusicDirector director_;
    QString title_;
    QString composer_;
    int number_ = 0;
    bool announced_ = false;
    /// When its notice goes (s)
    double until_ = 0.0;
};

} // namespace lcd
