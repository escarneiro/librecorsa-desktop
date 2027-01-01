#pragma once

#include "net/messages.hpp"
#include "net/race_grid.hpp"
#include "net/remote_cars.hpp"
#include "net/room_connection.hpp"
#include "net/room_drivers.hpp"
#include "net/state_relay.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lcd::net {

/// What happens in a room that the rest of the program has to know
namespace said {

struct StatusChanged {};
struct LobbyChanged {};
struct RaceStarted {
    RaceStart start;
};
/// Before its result: back to the lobby
struct RaceEnded {
    std::string race;
};
struct QualifyingStarted {
    RoomSession session;
};
struct QualifyingEnded {
    std::string session;
};
/// To the host: a car took the flag
struct CarFinished {
    std::string peer;
    Finished finish;
};
struct ResultCame {
    Result result;
};
struct CallCame {
    Called call;
};
/// To the host, by the one or the other of two cars
struct TouchReported {
    std::string peer;
    Touched touch;
};
/// To the host, by a race director
struct CallAsked {
    std::string peer;
    Directed order;
};
struct FlagWanted {
    std::string peer;
    FlagAsked flag;
};
/// To the host: a car's own breach of the race director's flag
struct FlagIgnored {
    std::string peer;
    FlagBroken breach;
};
/// To the host: somebody is back in the race and wants to know how their car stood (`sendRecord`)
struct BackAgain {
    std::string peer;
    std::string race;
};
/// And the answer
struct RecordCame {
    Resume record;
};
/// This player's car isn't one of the room's
struct CarRefused {
    CarRule rule;
    std::optional<std::string> track;
};
struct Removed {};
/// By hand: what to send to the other player
struct Token {
    std::string text;
};

} // namespace said
using RoomNews =
    std::variant<said::StatusChanged, said::LobbyChanged, said::RaceStarted, said::RaceEnded,
                 said::QualifyingStarted, said::QualifyingEnded, said::CarFinished, said::ResultCame,
                 said::CallCame, said::TouchReported, said::CallAsked, said::FlagWanted, said::FlagIgnored,
                 said::BackAgain, said::RecordCame, said::CarRefused, said::Removed, said::Token>;

/// A room and everybody in it: one of its computers is the host, whose settings hold, who starts the races
/// and through whom all goes; the others follow it (the web's `multiplayer-sync.ts`). Nothing here waits or
/// has a thread of its own
class Room {
public:
    struct Driver {
        std::string name = "Driver";
        std::string code = "DRV";
        std::string colour = "#E10600";

        bool operator==(const Driver&) const = default;
    };
    /// What a host's room starts with: the last one's, but for its circuit, weather and hour
    struct Kept {
        RoomSettings settings;
        /// The start was chosen, so a class doesn't settle it
        bool startChosen = false;
    };
    static std::optional<Kept> readKept(std::string_view json);
    static std::string writeKept(const RoomSettings& settings, bool startChosen);
    /// An id for this computer's driver. The same one back in a room is the same driver
    static std::string newPeer(const std::function<double()>& chance);

    /// @param physics the version of the cars' physics: rooms are for one
    Room(Wire& wire, RoomConnection& connection, std::string peer, int physics,
         std::function<double()> chance);

    // ---- What the program tells it ----

    void setDriver(const Driver& driver, const std::optional<std::string>& vehicle,
                   const std::optional<std::string>& track, const std::optional<ModReference>& mod);
    /// How many cars a circuit's grid takes
    void setSeats(std::function<int(const std::string& track)> seats) { seats_ = std::move(seats); }
    /// Whether this computer has the room's circuit, in the host's version
    void setHasTrack(std::function<bool(const RoomSettings&)> has) { hasTrack_ = std::move(has); }
    void setKept(std::optional<Kept> kept) { kept_ = std::move(kept); }
    /// The host's, for the others' to follow
    void setWeather(std::optional<RoomWeather> weather) { weather_ = std::move(weather); }
    /// Each packet of a human's car as it comes, with the host's time (ms)
    void setListener(std::function<void(const CarPacket&, double hostTime)> listener) {
        listener_ = std::move(listener);
    }
    /// What the computer's driver in that place wears
    void setComputerLiveries(std::function<std::optional<std::string>(int place)> livery) {
        livery_ = std::move(livery);
    }
    /// How often a second this computer's car is told
    void setPace(double hertz) { pace_ = hertz; }

    // ---- Getting in and out ----

    std::string host(std::string_view code, std::string_view password);
    void join(std::string_view code, std::string_view password);
    void offerByHand();
    void answerByHand(std::string_view offer);
    void takeAnswerByHand(std::string_view answer) { connection_.takeAnswerByHand(answer); }
    void leave();

    // ---- As time goes by. Times are of one clock (ms) that only goes forward ----

    /// What came in
    void hear(double now);
    /// Once a picture, or often enough without one: this computer's car goes out, and where the others' are
    /// now
    /// @param own nothing while there is none to show; the others then see it go
    /// @param computers the host's: those of the race's drivers
    const std::vector<const RemoteCar*>& frame(double now, const CarPacket* own,
                                               std::span<const CarPacket> computers = {});
    /// What happened since the last time
    std::vector<RoomNews> news() { return std::exchange(news_, {}); }

    // ---- The lobby ----

    void setReady(bool ready);
    /// To watch and not drive
    void setWatching(bool on);
    bool watching() const { return hosting_ ? hostWatches_ : watches_; }

    // The host's part. Nothing happens if this isn't the host
    /// @param startChosen the host picked how it starts just now
    void settle(const RoomSettings& settings, bool startChosen = false);
    bool startChosen() const { return startChosen_; }
    bool removePlayer(std::string_view peer);
    bool setDirector(std::string_view peer, bool on);
    /// A driver's car number and team, by their name: the host's own list
    struct Entry {
        std::optional<std::string> number{};
        std::optional<std::string> team{};
    };
    void setEntries(std::function<Entry(const std::string& name)> entries);
    /// Who else drives with that number
    std::optional<std::string> numberHolder(std::string_view peer, std::string_view number) const;
    /// Qualifying or the race, after a few seconds in which it can still be called off
    void start();
    bool starting() const { return launchAt_.has_value(); }
    bool callOff();
    void startRace();
    void startQualifying();
    /// Whatever is on: a start counted down, qualifying, the race
    void end();
    /// @param grid who starts where, or as the lobby has it
    void restart(const std::optional<std::vector<std::string>>& grid);
    void setFlag(std::optional<RaceFlagShown> flag);
    /// One of the race's computer drivers can't go on
    void setComputerOut(std::string_view id);
    /// Their laps in this qualifying (ms), by id
    void setComputerLaps(std::string_view session, const std::map<std::string, double>& laps);
    void sendResult(const Result& result);
    void sendCall(const Called& call, const std::optional<std::string>& to = {});
    void sendRecord(const std::string& to, const std::string& race, const std::optional<RejoinRecord>& car);

    // Everybody's
    void reportLap(double lap);
    void reportFinish(const Finished& finish);
    void reportTouch(const Touched& touch);
    /// Back in a race that goes on
    /// @param withCar there is a car of this driver's on its grid: asked until the answer comes
    void askForRecord(const std::string& race, bool withCar);
    bool sendOrder(const std::string& peer, const DirectorOrder& order);
    bool askForFlag(const FlagOrder& flag);
    bool reportBreach(int flag, std::string_view why);
    /// The host ends it for all, a guest drops out alone
    void leaveRace();

    // ---- How things stand ----

    const std::string& peer() const { return peer_; }
    bool isHost() const { return hosting_; }
    const std::string& hostPeer() const { return host_; }
    bool isDirector() const;
    const ConnectionStatus& status() const { return connection_.status(); }
    const std::optional<Lobby>& lobby() const { return lobby_; }
    /// Those of a room of one's own. In somebody else's they say nothing (`lobbySettings`)
    const RoomSettings& settings() const { return settings_; }
    /// The host's, whoever that is
    const RoomSettings& lobbySettings() const { return hosting_ || !lobby_ ? settings_ : lobby_->settings; }
    const std::optional<RaceStart>& race() const { return race_; }
    const std::optional<RoomSession>& qualifying() const { return qualifying_; }
    /// The host's clock, which every race goes by
    double hostTime(double now) const { return now + clock_; }
    /// The same as this computer's race runs on it: those who watch may see it later
    double raceTime(double now) const { return hostTime(now) - watchDelay(); }
    double watchDelay() const;
    /// Whether the host's clock has been measured
    bool knowsClock() const { return hosting_ || bestTrip_ < std::numeric_limits<double>::infinity(); }
    const RemoteCars& cars() const { return cars_; }

    struct Quality {
        std::string peer;
        std::string name;
        std::string code;
        /// To there and back (ms), once measured
        std::optional<double> trip;
        double loss = 0.0;
        double jitter = 0.0;
        /// By way of the host or the server
        bool relayed = false;
    };
    std::vector<Quality> quality() const;
    /// There and back to a player (ms), whether or not they drive; none for one without a link, or not known
    /// yet
    std::optional<double> trip(const std::string& peer) const;

private:
    static constexpr double kNever = -std::numeric_limits<double>::infinity();
    struct Late {
        double at = 0.0;
        std::string text;
        std::vector<std::uint8_t> cars;
    };
    struct Link {
        bool messages = false;
        /// The driver at its other end, by whose id alone it speaks from then on
        std::string peer;
        /// Told why, and let go in a moment
        bool refused = false;
        double closeAt = 0.0;
        double secondFrom = kNever;
        int statesInSecond = 0;
        int messagesInSecond = 0;
        double statesAt = kNever;
        double relayedAt = kNever;
        std::deque<Late> late;
    };
    using Links = std::map<std::string, Link, std::less<>>;

    void becomeHost();
    void becomeGuest();
    void forgetRace();
    void forgetServer();
    void timers();
    void tick();
    void take(const news::StatusChanged& e);
    void take(const news::Linked& e);
    void take(const news::Unlinked& e);
    void take(const news::Message& e);
    void take(const news::States& e);
    void take(const news::ServerStates& e);
    void take(const news::ServerSaid& e);
    void take(const news::ByServer& e);
    void take(const news::Welcomed& e);
    void take(const news::Kicked& e);
    void take(const news::Token& e);

    void take(const Envelope& envelope, Link* via, const std::string& link);
    void takeHello(const Hello& hello, const std::string& from, Link* via);
    void takeReady(bool ready, const std::string& from);
    void takePong(const Pong& pong, const std::string& from);
    void takeRefusal(const Refused& refusal);
    void takeLobby(const Lobby& lobby, const std::string& from, Link& via);
    void takeStart(const RaceStart& start);
    void takeAbort(const std::string& race);
    void follow(bool lobbyCame);

    /// A guest's link is held to the id it first spoke with
    bool binds(Link& link, const std::string& peer);
    bool withinRate(Link& link, bool states);
    void refuse(Link& link, Refused::Why why);
    void refuseVersion(const std::string& peer, Link* via);
    void refuseCar(const std::string& peer);
    void failVersion();
    Link* linkOf(std::string_view peer);

    void send(const Message& message, const std::optional<std::string>& to = {});
    void sendToHost(const Message& message);
    void sendLate(Link& link, const std::string& id);
    void sendCars(double now, const CarPacket& own, double interval);
    void sendComputers(double now, std::span<const CarPacket> cars, double interval);
    void passOn(double interval);
    void tellServer(std::string_view kind, const std::function<void(js::Writer&)>& rest);
    bool byServer() const;
    bool onFallback(const Link& link) const;
    bool anyOnFallback() const;
    double delayOf(const Link& link) const;
    double paceNow(const CarPacket* own) const;

    RoomPlayer* member(std::string_view peer);
    const RoomPlayer* member(std::string_view peer) const;
    void dropMember(const std::string& peer);
    void lapse(const std::string& peer);
    void heardOf(const std::string& peer, double at);
    std::vector<RoomPlayer> players() const;
    std::vector<std::string> racers() const;
    int seats() const;
    /// As many as the host wants, where the players leave them a place
    int computersWanted() const;
    /// Or those of the race, where that has more
    int computersHere() const;
    /// The race's while one is on
    std::vector<RoomDriver> computers() const;
    void tellLobby();
    Hello hello() const;
    CarRule rule() const;
    bool letsIn(CarPacket& packet) const;
    bool isListedComputer(const CarPacket& packet) const;
    void heardCar(const CarPacket& packet, double at);

    void launch();
    void startRace(const std::optional<std::vector<std::string>>& grid, bool tellServer);
    void endQualifying();
    bool recordLap(const std::string& peer, double lap);
    void classifyLaps();
    void mergeLaps(const js::Value* times);

    Wire& wire_;
    RoomConnection& connection_;
    std::string peer_;
    int physics_;
    std::function<double()> chance_;
    std::function<int(const std::string&)> seats_;
    std::function<bool(const RoomSettings&)> hasTrack_;
    std::function<std::optional<std::string>(int)> livery_;
    std::function<void(const CarPacket&, double)> listener_;
    std::function<Entry(const std::string&)> entries_;
    std::optional<Kept> kept_;
    std::optional<RoomWeather> weather_;

    Driver driver_;
    std::optional<std::string> vehicle_;
    std::optional<std::string> track_;
    std::optional<ModReference> mod_;

    double now_ = 0.0;
    std::vector<RoomNews> news_;
    Links links_;
    bool hosting_ = false;
    /// None before the first lobby
    std::string host_;
    std::optional<Lobby> lobby_;
    RoomSettings settings_;
    bool startChosen_ = false;
    bool ready_ = false;
    bool watches_ = false;
    bool hostWatches_ = false;
    std::optional<double> launchAt_;
    std::optional<RaceStart> race_;
    std::optional<RaceFlagShown> flag_;
    std::optional<RoomSession> qualifying_;
    BestLaps laps_;
    std::optional<double> lapSaid_;
    /// The race this guest has done with
    std::string done_;
    struct Asked {
        std::string race;
        double at = 0.0;
    };
    std::optional<Asked> asked_;
    std::map<std::string, double, std::less<>> answered_;

    // The host's: in the order they came
    std::vector<RoomPlayer> members_;
    std::vector<RoomPlayer> lapsed_;
    std::map<std::string, double, std::less<>> heardAt_;
    std::set<std::string, std::less<>> knowTimed_;
    std::map<std::string, int, std::less<>> mostComputers_;
    /// Those of the race that is on, as it began with them
    std::vector<RoomDriver> racing_;

    // The host's clock
    double clock_ = 0.0;
    double bestTrip_ = std::numeric_limits<double>::infinity();
    std::map<std::string, double, std::less<>> trips_;
    double lastPing_ = 0.0;
    double lastLobby_ = 0.0;
    double hostHeardAt_ = 0.0;

    // The cars
    double pace_ = 60.0;
    RemoteCars cars_;
    CarInfoMemory infos_;
    StateRelay relay_;
    SendTimes sendTimes_;
    SendTimes relayTimes_;
    InfoTimes infoTimes_;
    std::uint32_t number_ = 0;
    struct ComputerSends {
        std::uint32_t number = 0;
        InfoTimes info;
    };
    std::map<std::string, ComputerSends, std::less<>> computerSends_;
    SendTimes computerTimes_;
    double computersAt_ = kNever;
    std::optional<double> stillSince_;
};

} // namespace lcd::net
