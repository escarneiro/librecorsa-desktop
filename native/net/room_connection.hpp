#pragma once

#include "content/js_json.hpp"
#include "net/messages.hpp"
#include "net/wire.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lcd::net {

/// How this computer stands with a room
struct ConnectionStatus {
    enum class Mode : std::uint8_t { None, Host, Guest, ByHand } mode = Mode::None;
    enum class State : std::uint8_t { Idle, Connecting, Connected, Failed } state = State::Idle;
    /// What there is to say of it (`wordsOf`)
    enum class Words : std::uint8_t {
        Idle,
        Opening,
        Reopening,
        Open,
        OpenElsewhere,
        HostedAlready,
        Joining,
        NotFound,
        InItAlready,
        Full,
        Connected,
        PeerFailed,
        PeerBlocked,
        LostHost,
        PeerLeft,
        Kicked,
        NoServer,
        Unreachable,
        PasswordNeeded,
        PasswordWrong,
        OldServer,
        OtherVersion,
        MakingOffer,
        OfferReady,
        AnswerReady,
        AnswerTaken,
        BadToken
    } words = Words::Idle;
    std::string code;
    /// Players linked straight to this one
    int links = 0;

    bool operator==(const ConnectionStatus&) const = default;
};
std::string wordsOf(const ConnectionStatus& status);

namespace news {

struct StatusChanged {};
/// A player's messages get through now
struct Linked {
    std::string link;
};
struct Unlinked {
    std::string link;
};
struct Message {
    std::string link;
    std::string text;
};
struct States {
    std::string link;
    std::vector<std::uint8_t> bytes;
};
/// Cars' states by way of the server, in a big room
struct ServerStates {
    std::vector<std::uint8_t> bytes;
};
/// What the server says that is the room's own affair
struct ServerSaid {
    js::Value message;
};
/// Whether states go by the server now
struct ByServer {
    bool so = false;
};
/// The server let this computer in: it wants to know who it is (`introduce`)
struct Welcomed {
    /// What a guest is told of the room
    std::optional<RoomSettings> settings;
};
struct Kicked {};
/// By hand: what to send to the other player
struct Token {
    std::string text;
};

} // namespace news
using ConnectionNews = std::variant<news::StatusChanged, news::Linked, news::Unlinked, news::Message,
                                    news::States, news::ServerStates, news::ServerSaid, news::ByServer,
                                    news::Welcomed, news::Kicked, news::Token>;

/// Gets players into a room and keeps them there: by a room server, which only introduces them, or by hand,
/// with what one sends the other. The host is linked to each guest, a guest to the host alone (the web's
/// `multiplayer-sync.ts`)
class RoomConnection {
public:
    /// The secrets by which a room server knows this computer again, and nobody else for it
    struct Tokens {
        std::string host;
        std::string guest;
    };
    static Tokens newTokens();

    /// @param server the room server's address as in `socketBase`; empty for none
    RoomConnection(Wire& wire, Tokens tokens, std::string server, std::function<double()> chance);

    void setServer(std::string server);
    /// A "turn:" server of the player's own
    void setOwnRelay(std::optional<IceServer> relay) { ownRelay_ = std::move(relay); }

    /// @param code one of the host's choice, or empty
    /// @returns the room's code
    std::string host(std::string_view code, std::string_view password);
    void join(std::string_view code, std::string_view password, bool toWatch = false);
    /// By hand: the host's offer comes as a `Token`, a guest answers it with one, which the host takes
    void offerByHand();
    void answerByHand(std::string_view offer);
    void takeAnswerByHand(std::string_view answer);
    void leave();

    /// Out of the room, for something the room found out itself
    void fail(ConnectionStatus::Words why);
    /// The host lets a guest go
    void drop(const std::string& link);

    /// To the server: who this is, once welcomed
    void introduce(const std::string& peer, const std::optional<std::string>& vehicle);
    void tellServer(std::string_view json);

    /// @param now any clock (ms) that only goes forward
    std::vector<ConnectionNews> step(double now);

    const ConnectionStatus& status() const { return status_; }
    bool isHost() const { return hosting_; }
    /// Those whose messages get through
    std::vector<std::string> links() const;
    bool byServer() const { return byServer_; }
    bool serverIsOpen() const { return wire_.socketIsOpen(); }

private:
    struct Link {
        bool messages = false;
        bool states = false;
        /// Since when it has been cut off
        std::optional<double> cutSince;
    };
    enum class Phase : std::uint8_t { Off, Opening, Open };

    void begin(ConnectionStatus::Mode mode, bool hosting);
    void say(ConnectionStatus::State state, ConnectionStatus::Words words);
    void openSocket();
    void closeSocket();
    void retry();
    void clearLinks();
    std::vector<IceServer> ice() const;
    void lose(const std::string& link, bool neverOpened);
    void afterLoss(bool blocked);
    void giveUp(ConnectionStatus::Words why);
    bool linkedToHost() const;

    void take(const wire::SocketText& e);
    void take(const wire::SocketBytes& e);
    void take(const wire::SocketClosed& e);
    void take(const wire::Described& e);
    void take(const wire::Found& e);
    void take(const wire::Gathered& e);
    void take(const wire::LinkState& e);
    void take(const wire::MessagesOpen& e);
    void take(const wire::StatesOpen& e);
    void take(const wire::StatesClosed& e);
    void take(const wire::PeerText& e);
    void take(const wire::PeerBytes& e);
    void takeAsHost(const js::Value& message, std::string_view kind);
    void takeAsGuest(const js::Value& message, std::string_view kind);
    void setByServer(const js::Value* mode);
    void giveToken();

    Wire& wire_;
    Tokens tokens_;
    std::string server_;
    std::function<double()> chance_;
    std::optional<IceServer> ownRelay_;
    std::vector<IceServer> serverIce_;

    double now_ = 0.0;
    std::vector<ConnectionNews> news_;
    ConnectionStatus status_;
    bool hosting_ = false;
    bool watching_ = false;
    std::optional<std::string> key_;
    bool byServer_ = false;
    std::map<std::string, Link, std::less<>> links_;

    Phase phase_ = Phase::Off;
    int attempt_ = 0;
    std::optional<double> retryAt_;
    double nextPing_ = 0.0;
    /// A guest's offer is waited for no longer
    std::optional<double> giveUpAt_;
    bool answered_ = false;
    bool introducedAgain_ = false;
    std::optional<double> introduceAt_;
    std::string introduction_;
    /// By hand: the link whose offer or answer is being made, and until when ways are looked for
    std::string byHand_;
    std::optional<double> tokenAt_;
    bool tokenWanted_ = false;
};

} // namespace lcd::net
