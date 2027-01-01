#pragma once

#include "app/entry_list.hpp"
#include "app/online_session.hpp"
#include "app/package_hashes.hpp"
#include "content/game_content.hpp"
#include "content/player_settings.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// The Multiplayer page (the web's MultiplayerPanel): into a room and out of it, who is there, and what its
/// host has chosen. In QML as `scene.room`
class RoomModel : public QObject {
    Q_OBJECT
    /// This program was built with it
    Q_PROPERTY(bool possible READ possible CONSTANT)
    /// Where things stand: {state ("idle", "connecting", "waiting", "reconnecting", "connected", "failed"),
    /// words, code, hidden, hosts, protectedByPassword, players, joinFailed, asksPassword, byHand ("",
    /// "offer", "answer", "accepted"), token, inLobby, starting (s, 0 for none), startsQualifying,
    /// qualifying, racing, locked, blocked (why the host can't start), missing (the circuit isn't here as the
    /// host has it), watches (this player doesn't drive in the room, or won't in the next one)}
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    /// [{peer, name, code, colour, me, host, car, ready, lap, wrongCar, relayed, trip, loss, steps,
    /// computer, number, team, director}], the computer's drivers after the others
    Q_PROPERTY(QVariantList players READ players NOTIFY playersChanged)
    /// While this player directs the race that is on: {can, hosts, kind, drawn, words, neutral, ending,
    /// limits, stopGos}; the drivers then have {inRace, calls: [{number, at, text, open}], owes, penalty,
    /// disqualified}
    Q_PROPERTY(QVariantMap control READ control NOTIFY controlChanged)
    /// By the names that `set` takes, in its words; and what is only read: circuit, circuitQuality, distance,
    /// cars, carsHint
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY choicesChanged)
    /// {circuit, canSwitch, car}: what keeps this player from racing here; empty texts for nothing
    Q_PROPERTY(QVariantMap warnings READ warnings NOTIFY warningsChanged)
    /// Those that the room lets in: [{id, label}]
    Q_PROPERTY(QVariantList cars READ cars NOTIFY carsChanged)
    /// Why the player is out of a room: {title, body, todo}; empty for no reason to tell
    Q_PROPERTY(QVariantMap left READ left NOTIFY leftChanged)
    /// Before the first room: the made-up name is to be kept or changed
    Q_PROPERTY(bool asksName READ asksName NOTIFY asksNameChanged)

public:
    using Clock = std::chrono::steady_clock;

    struct Hooks {
        std::function<void(const OnlineSession::Wish&)> enter;
        std::function<void()> leave;
        /// None outside a room
        std::function<OnlineSession*()> session;
        std::function<const PlayerSettings&()> settings;
        std::function<void(const PlayerSettings&)> change;
        std::function<const GameContent*()> content;
        std::function<std::string()> car;
        std::function<std::string()> track;
        std::function<bool(const QString&)> chooseCar;
        std::function<bool(const QString&)> chooseTrack;
        /// The host has chosen other weather, or another hour
        std::function<void()> newDay;
    };
    explicit RoomModel(Hooks hooks, QObject* parent = nullptr);

    /// The last room of one's own is kept in this file, and its drivers' numbers and teams in "entries.json"
    /// beside
    void useFile(std::filesystem::path file);

    bool possible() const { return OnlineSession::possible(); }
    QVariantMap status() const { return status_; }
    QVariantList players() const { return players_; }
    QVariantMap control() const { return control_; }
    QVariantMap choices() const { return choices_; }
    QVariantMap warnings() const { return warnings_; }
    QVariantList cars() const { return cars_; }
    QVariantMap left() const { return left_; }
    bool asksName() const { return asked_.has_value(); }

    /// @param code of one's own choice, or "" for a new one
    Q_INVOKABLE void host(const QString& code, const QString& password);
    Q_INVOKABLE void join(const QString& code, const QString& password);
    Q_INVOKABLE void leave();
    Q_INVOKABLE void offerByHand();
    Q_INVOKABLE void answerByHand(const QString& offer);
    Q_INVOKABLE void takeAnswerByHand(const QString& answer);
    /// The answer to `asksName`: "" keeps it as it is
    Q_INVOKABLE void giveName(const QString& name);
    /// Instead: not into a room after all
    Q_INVOKABLE void dropName();
    /// Read, so not to be told again
    Q_INVOKABLE void dismissLeft();
    Q_INVOKABLE void copyCode() const;
    Q_INVOKABLE void copyToken() const;
    /// As a code is typed: capitals and digits
    Q_INVOKABLE QString codeOf(const QString& typed) const;
    Q_INVOKABLE bool isOwnCode(const QString& code) const;

    Q_INVOKABLE void setReady(bool ready);
    /// To see the room's races without a car in them: here, or in the next room that is joined
    Q_INVOKABLE void setWatching(bool on);
    Q_INVOKABLE void set(const QString& what, const QString& choice);
    Q_INVOKABLE void start();
    Q_INVOKABLE void callOff();
    /// Qualifying or the race, for everybody
    Q_INVOKABLE void end();
    Q_INVOKABLE void remove(const QString& peer);
    Q_INVOKABLE void switchCircuit();
    /// @returns why it can't be, or ""
    Q_INVOKABLE QString setEntry(const QString& peer, const QString& number, const QString& team);
    Q_INVOKABLE void setDirector(const QString& peer, bool on);
    // As the race's director: whether it can be done
    /// @param kind "time", "drive_through", "stop_go", "warning", "pits", "dq", "message" or "clear"
    /// @param number seconds; or the call that is cleared, 0 for all
    Q_INVOKABLE bool direct(const QString& peer, const QString& kind, int number, const QString& words);
    Q_INVOKABLE bool tellAll(const QString& words);
    /// @param kind "green", "fcy", "vsc", "red" or "chequered"
    Q_INVOKABLE bool wave(const QString& kind, int limit);
    /// The host's: another race, in the order the cars are in or from the grid
    Q_INVOKABLE void startAgain(bool inOrder);
    Q_INVOKABLE void switchCar(const QString& id);

    /// Each time the room has gone on. It may be over after that (`over`)
    void follow(Clock::time_point now);
    /// The session is of no more use: to be ended
    bool over() const { return over_; }
    /// It was; its last words stay
    void ended();
    /// This computer has the room's circuit, as the host has it
    bool hasTrack(const net::RoomSettings& settings);
    /// A driver's connection in five steps, 0 while it is measured; none for one that isn't in the room
    std::optional<int> steps(const std::string& peer) const;

signals:
    void statusChanged();
    void playersChanged();
    void controlChanged();
    void choicesChanged();
    void warningsChanged();
    void carsChanged();
    void leftChanged();
    void asksNameChanged();
    void failed(const QString& why);
    void done(const QString& what);

private:
    void enter(OnlineSession::Wish wish);
    void enterNow(OnlineSession::Wish wish);
    void hear(OnlineSession& session);
    void show(OnlineSession* session, Clock::time_point now);
    QVariantMap statusOf(const OnlineSession* session, Clock::time_point now);
    void showPlayers(const OnlineSession& session);
    void showControl(const OnlineSession& session);
    /// What its director sees of a driver in the race that is on
    void addCalls(QVariantMap& row, const std::string& peer, const net::RoomRace& race) const;
    void showChoices(const net::Room& room);
    void showWarnings(const net::Room& room);
    void keep(const net::Room& room);
    std::function<net::Room::Entry(const std::string&)> entriesOf() const;
    void tellLeft(const QString& title, const QString& body, const QString& todo);
    /// The host's settings, which are free to change
    bool isOpen(const net::Room& room) const;
    std::string hashOf(const std::string& track);
    QString nameOfTrack(const std::string& id) const;

    Hooks hooks_;
    PackageHashes hashes_;
    std::optional<std::filesystem::path> file_;
    std::string kept_;
    QVariantMap status_;
    QVariantList players_;
    QVariantMap control_;
    EntryList entries_;
    /// The one that has them
    const OnlineSession* hosted_ = nullptr;
    QVariantMap choices_;
    QVariantMap warnings_;
    QVariantList cars_;
    QVariantMap left_;
    /// Waits for the player's name
    std::optional<OnlineSession::Wish> asked_;

    /// What the session said last, after it too
    net::ConnectionStatus last_;
    /// The code that was joined
    std::string joined_;
    bool withPassword_ = false;
    /// The next room's
    bool watches_ = false;
    bool wasIn_ = false;
    bool over_ = false;
    std::string token_;
    bool accepted_ = false;
    /// The countdown to the start: what it said, and when
    std::optional<double> starting_;
    Clock::time_point startingSince_;
    std::string toldHash_;
    std::vector<net::Room::Quality> quality_;
};

} // namespace lcd
