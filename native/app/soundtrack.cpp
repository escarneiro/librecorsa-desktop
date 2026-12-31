#include "app/soundtrack.hpp"

#include <QDesktopServices>
#include <QGuiApplication>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <set>
#include <utility>

namespace lcd {

namespace {

/// How long a new piece's notice stays (s), as the web's
constexpr double kAnnounced = 4.0;

QString textOf(const std::string& utf8) {
    return QString::fromStdString(utf8);
}

const char* nameOf(MusicPool pool) {
    switch (pool) {
    case MusicPool::Menu:
        return "menu";
    case MusicPool::Race:
        return "race";
    case MusicPool::Results:
        return "results";
    case MusicPool::Show:
        break;
    }
    return "show";
}

} // namespace

Soundtrack::Soundtrack(QObject* parent) : QObject(parent) {
    // The player may have been in the folder meanwhile
    if (auto* program = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(program, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState now) {
            if (now == Qt::ApplicationActive)
                refresh();
        });
}

Soundtrack::~Soundtrack() = default;

void Soundtrack::setFolder(std::filesystem::path folder) {
    folder_ = std::move(folder);
    if (available() && !player_)
        player_ = std::make_unique<MusicPlayer>(
            [this](const std::string& why) { emit failed(tr("The music can't be played: ") + textOf(why)); });
    follow(audio_);
    refresh();
}

void Soundtrack::follow(const AudioSettings& audio) {
    const AudioSettings before = std::exchange(audio_, audio);
    if (player_) {
        player_->setLevels({.volume = audio.volume,
                            .muted = audio.muted,
                            .off = audio.musicMuted,
                            .menu = audio.menuMusic,
                            .race = audio.raceMusicOn ? audio.raceMusic : 0.0,
                            .results = audio.replayMusic});
        player_->music().setOff({audio.musicOff.begin(), audio.musicOff.end()});
    }
    if (before.musicMuted != audio.musicMuted)
        emit offChanged();
    if (before.musicOff != audio.musicOff)
        emit tracksChanged();
}

void Soundtrack::update(double now, const MusicInputs& in) {
    if (!player_)
        return;
    player_->update(now);
    player_->music().setCue(director_.cue(in));
    const std::optional<NowPlaying>& current = player_->music().current();
    const QString title = current ? textOf(current->title) : QString();
    const QString composer = current ? textOf(current->composer) : QString();
    const bool fresh = current && current->number > number_;
    if (title != title_ || composer != composer_ || fresh) {
        title_ = title;
        composer_ = composer;
        if (fresh)
            number_ = current->number;
        emit playingChanged();
    }
    if (fresh) {
        until_ = now + kAnnounced;
        announce(true);
    } else if (announced_ && (!current || now >= until_)) {
        announce(false);
    }
}

void Soundtrack::announce(bool is) {
    if (std::exchange(announced_, is) != is)
        emit announcedChanged();
}

void Soundtrack::close() {
    player_.reset();
}

bool Soundtrack::showExpected() const {
    return player_ && player_->music().canPlay(MusicPool::Show);
}

std::optional<double> Soundtrack::showAt() const {
    return player_ ? player_->music().showAt() : std::nullopt;
}

void Soundtrack::jumpShow(double to) {
    if (player_)
        player_->music().jumpShow(to);
}

QString Soundtrack::folder() const {
    return QString::fromStdU16String(folder_.u16string());
}

QVariantList Soundtrack::tracks() const {
    QVariantList list;
    if (!player_)
        return list;
    for (const MusicFile& it : player_->files())
        list.append(QVariantMap{
            {"id", textOf(it.track.id)},
            {"title", textOf(it.track.title)},
            {"by", textOf(it.track.performer.empty() ? it.track.composer
                                                     : it.track.composer + ", " + it.track.performer)},
            {"pool", nameOf(it.track.pool)},
            {"on", std::ranges::find(audio_.musicOff, it.track.id) == audio_.musicOff.end()}});
    return list;
}

void Soundtrack::next() {
    if (player_)
        player_->music().next();
}

void Soundtrack::refresh() {
    if (!player_)
        return;
    std::vector<MusicFile> files = musicIn(folder_);
    if (files == player_->files())
        return;
    player_->setFiles(std::move(files));
    emit tracksChanged();
}

void Soundtrack::openFolder() {
    if (!makeMusicFolder(folder_) || !QDesktopServices::openUrl(QUrl::fromLocalFile(folder())))
        emit failed(tr("The folder can't be opened: ") + folder());
}

void Soundtrack::choose(const QString& id, bool on) {
    std::vector<std::string> off = audio_.musicOff;
    const std::string of = id.toStdString();
    std::erase(off, of);
    if (!on)
        off.push_back(of);
    if (off != audio_.musicOff)
        emit switchedOff(off);
}

} // namespace lcd
