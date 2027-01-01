#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// The network as a room uses it: one socket to a room server and links straight to other players, each with
/// a channel for messages, which all arrive in order, and one for cars' states, which may get lost.
/// `online/rtc_wire` is the real one
namespace lcd::net {

/// One that finds a way between two players: "stun:" says what an address looks like from outside, "turn:"
/// passes on
struct IceServer {
    std::vector<std::string> addresses;
    std::string user;
    std::string password;
};

/// What the other side needs to know of a link: an offer or its answer
struct Description {
    /// "offer" or "answer"
    std::string type;
    std::string sdp;
};
/// A way by which a player may be reached
struct Candidate {
    std::string text;
    std::string channel;
};

namespace wire {

struct SocketText {
    std::string text;
};
struct SocketBytes {
    std::vector<std::uint8_t> bytes;
};
struct SocketClosed {};
/// An offer or answer of ours, to be sent to the other
struct Described {
    std::string peer;
    Description description;
};
struct Found {
    std::string peer;
    Candidate candidate;
};
/// No more ways are looked for
struct Gathered {
    std::string peer;
};
struct LinkState {
    enum class State : std::uint8_t { Connected, Disconnected, Failed, Closed } state = State::Connected;
    std::string peer;
};
/// The channel for messages opened
struct MessagesOpen {
    std::string peer;
};
struct StatesOpen {
    std::string peer;
};
struct StatesClosed {
    std::string peer;
};
struct PeerText {
    std::string peer;
    std::string text;
};
struct PeerBytes {
    std::string peer;
    std::vector<std::uint8_t> bytes;
};

} // namespace wire

using WireEvent = std::variant<wire::SocketText, wire::SocketBytes, wire::SocketClosed, wire::Described,
                               wire::Found, wire::Gathered, wire::LinkState, wire::MessagesOpen,
                               wire::StatesOpen, wire::StatesClosed, wire::PeerText, wire::PeerBytes>;

/// Nothing here waits, and nothing throws: what fails comes as an event. Once a socket or a link was closed
/// from this side, nothing more is heard of it
class Wire {
public:
    Wire() = default;
    Wire(const Wire&) = delete;
    Wire& operator=(const Wire&) = delete;
    virtual ~Wire() = default;

    /// In place of the last one
    virtual void openSocket(const std::string& address) = 0;
    virtual void closeSocket() = 0;
    virtual bool socketIsOpen() const = 0;
    virtual void sendSocket(std::string_view text) = 0;
    virtual void sendSocket(std::span<const std::uint8_t> bytes) = 0;

    /// A link from this side, or from the other's offer. What is said of it comes as `Described`
    virtual void offerTo(const std::string& peer, const std::vector<IceServer>& ice) = 0;
    virtual void answerTo(const std::string& peer, const Description& offer,
                          const std::vector<IceServer>& ice) = 0;
    virtual void takeAnswer(const std::string& peer, const Description& answer) = 0;
    virtual void takeCandidate(const std::string& peer, const Candidate& candidate) = 0;
    /// What is to be said of a link with all that has been found so far; empty if there is none
    virtual Description description(const std::string& peer) const = 0;
    virtual void drop(const std::string& peer) = 0;

    /// Whether its states get through
    virtual bool isOpen(const std::string& peer) const = 0;
    /// By way of a "turn:" server, which somebody pays for
    virtual bool isRelayed(const std::string& peer) const = 0;
    virtual void sendMessage(const std::string& peer, std::string_view text) = 0;
    virtual void sendState(const std::string& peer, std::span<const std::uint8_t> bytes) = 0;

    /// What happened since the last time, in its order
    virtual std::vector<WireEvent> heard() = 0;
};

} // namespace lcd::net
