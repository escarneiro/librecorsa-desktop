#include "online/rtc_wire.hpp"

#include <rtc/rtc.hpp>

#include <chrono>
#include <cstddef>
#include <exception>
#include <mutex>
#include <optional>
#include <utility>

namespace lcd::online {

namespace {

namespace wire = net::wire;
using namespace std::chrono_literals;

/// The web's names for the two channels
constexpr const char* kStates = "f1-telemetry";
constexpr const char* kMessages = "f1-control";
/// States that would only wait behind so many bytes are old by the time they leave: they aren't sent
constexpr std::size_t kMostWaiting = 64 * 1024;

std::vector<std::uint8_t> bytesOf(const rtc::binary& from) {
    std::vector<std::uint8_t> out(from.size());
    for (std::size_t i = 0; i < from.size(); i++)
        out[i] = std::to_integer<std::uint8_t>(from[i]);
    return out;
}

rtc::Configuration configurationOf(const std::vector<net::IceServer>& ice) {
    rtc::Configuration out;
    for (const net::IceServer& server : ice)
        for (const std::string& address : server.addresses) {
            try {
                rtc::IceServer one(address);
                if (!server.user.empty()) {
                    one.username = server.user;
                    one.password = server.password;
                }
                out.iceServers.push_back(std::move(one));
            } catch (const std::exception&) {
                // An address it can't read: the others may do
            }
        }
    return out;
}

} // namespace

/// What libdatachannel's threads leave for ours. Each thing carries the number of the socket or link it is
/// from, so that what a closed one still says is told from what the next one does
struct RtcWire::Mail {
    struct Item {
        std::uint64_t from = 0;
        net::WireEvent event;
        std::shared_ptr<rtc::DataChannel> channel;
    };
    std::mutex mutex;
    std::vector<Item> items;

    void put(std::uint64_t from, net::WireEvent event, std::shared_ptr<rtc::DataChannel> channel = nullptr) {
        const std::scoped_lock lock(mutex);
        items.push_back({from, std::move(event), std::move(channel)});
    }
};

struct RtcWire::Socket {
    std::uint64_t number = 0;
    std::shared_ptr<rtc::WebSocket> socket;

    ~Socket() {
        socket->resetCallbacks();
        socket->close();
    }
};

struct RtcWire::Link {
    std::uint64_t number = 0;
    std::string peer;
    std::shared_ptr<Mail> mail;
    std::shared_ptr<rtc::PeerConnection> connection;
    std::shared_ptr<rtc::DataChannel> states;
    std::shared_ptr<rtc::DataChannel> messages;

    ~Link() {
        for (const auto& channel : {states, messages})
            if (channel) {
                channel->resetCallbacks();
                channel->close();
            }
        connection->resetCallbacks();
        connection->close();
    }

    /// (On any thread: it keeps nothing of the link's)
    static void listen(const std::shared_ptr<rtc::DataChannel>& channel, const std::shared_ptr<Mail>& mail,
                       std::uint64_t number, const std::string& peer) {
        if (channel->label() == kMessages) {
            channel->onMessage([](const rtc::binary&) {},
                               [mail, number, peer](std::string text) {
                                   mail->put(number, wire::PeerText{peer, std::move(text)});
                               });
            channel->onOpen([mail, number, peer] { mail->put(number, wire::MessagesOpen{peer}); });
            return;
        }
        channel->onMessage(
            [mail, number, peer](const rtc::binary& bytes) {
                mail->put(number, wire::PeerBytes{peer, bytesOf(bytes)});
            },
            [](const std::string&) {});
        channel->onOpen([mail, number, peer] { mail->put(number, wire::StatesOpen{peer}); });
        channel->onClosed([mail, number, peer] { mail->put(number, wire::StatesClosed{peer}); });
    }

    void failed() const { mail->put(number, wire::LinkState{wire::LinkState::State::Failed, peer}); }
};

RtcWire::RtcWire(std::string certificates)
    : certificates_(std::move(certificates)), mail_(std::make_shared<Mail>()) {
    // It says what went wrong through its callbacks: nothing on the terminal but what must not happen. Once only:
    // the threads of an earlier connection read it
    static std::once_flag quiet;
    std::call_once(quiet, [] { rtc::InitLogger(rtc::LogLevel::Fatal); });
}

RtcWire::~RtcWire() = default;

// ---- The socket ----

void RtcWire::openSocket(const std::string& address) {
    socket_.reset();
    const std::uint64_t number = ++made_;
    rtc::WebSocket::Configuration how;
    how.connectionTimeout = 10s;
    if (!certificates_.empty())
        how.caCertificatePemFile = certificates_;
    try {
        auto made = std::make_unique<Socket>();
        made->number = number;
        made->socket = std::make_shared<rtc::WebSocket>(how);
        made->socket->onMessage(
            [mail = mail_, number](const rtc::binary& bytes) {
                mail->put(number, wire::SocketBytes{bytesOf(bytes)});
            },
            [mail = mail_, number](std::string text) {
                mail->put(number, wire::SocketText{std::move(text)});
            });
        made->socket->onClosed([mail = mail_, number] { mail->put(number, wire::SocketClosed{}); });
        made->socket->onError(
            [mail = mail_, number](const std::string&) { mail->put(number, wire::SocketClosed{}); });
        socket_ = std::move(made);
        socket_->socket->open(address);
    } catch (const std::exception&) {
        mail_->put(number, wire::SocketClosed{});
    }
}

void RtcWire::closeSocket() {
    socket_.reset();
}

bool RtcWire::socketIsOpen() const {
    return socket_ && socket_->socket->isOpen();
}

void RtcWire::sendSocket(std::string_view text) {
    if (!socketIsOpen())
        return;
    try {
        socket_->socket->send(std::string(text));
    } catch (const std::exception&) {
        // Closed meanwhile: that is told apart
    }
}

void RtcWire::sendSocket(std::span<const std::uint8_t> bytes) {
    if (!socketIsOpen() || socket_->socket->bufferedAmount() > kMostWaiting)
        return;
    try {
        socket_->socket->send(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    } catch (const std::exception&) {
        // As above
    }
}

// ---- Links ----

RtcWire::Link* RtcWire::link(const std::string& peer) const {
    const auto found = links_.find(peer);
    return found != links_.end() ? found->second.get() : nullptr;
}

RtcWire::Link& RtcWire::begin(const std::string& peer, const std::vector<net::IceServer>& ice) {
    links_.erase(peer);
    auto made = std::make_unique<Link>();
    const std::uint64_t number = ++made_;
    made->number = number;
    made->peer = peer;
    made->mail = mail_;
    made->connection = std::make_shared<rtc::PeerConnection>(configurationOf(ice));
    rtc::PeerConnection& connection = *made->connection;
    connection.onLocalDescription([mail = mail_, number, peer](const rtc::Description& said) {
        mail->put(number, wire::Described{peer, {said.typeString(), std::string(said)}});
    });
    connection.onLocalCandidate([mail = mail_, number, peer](const rtc::Candidate& way) {
        mail->put(number, wire::Found{peer, {way.candidate(), way.mid()}});
    });
    connection.onGatheringStateChange(
        [mail = mail_, number, peer](rtc::PeerConnection::GatheringState state) {
            if (state == rtc::PeerConnection::GatheringState::Complete)
                mail->put(number, wire::Gathered{peer});
        });
    connection.onStateChange([mail = mail_, number, peer](rtc::PeerConnection::State state) {
        using enum wire::LinkState::State;
        std::optional<wire::LinkState::State> said;
        switch (state) {
        case rtc::PeerConnection::State::Connected:
            said = Connected;
            break;
        case rtc::PeerConnection::State::Disconnected:
            said = Disconnected;
            break;
        case rtc::PeerConnection::State::Failed:
            said = Failed;
            break;
        case rtc::PeerConnection::State::Closed:
            said = Closed;
            break;
        default:
            break;
        }
        if (said)
            mail->put(number, wire::LinkState{*said, peer});
    });
    return *(links_[peer] = std::move(made));
}

void RtcWire::offerTo(const std::string& peer, const std::vector<net::IceServer>& ice) {
    Link& made = begin(peer, ice);
    try {
        rtc::DataChannelInit loose;
        loose.reliability.unordered = true;
        loose.reliability.maxRetransmits = 0;
        made.states = made.connection->createDataChannel(kStates, loose);
        made.messages = made.connection->createDataChannel(kMessages);
        for (const auto& channel : {made.states, made.messages})
            Link::listen(channel, mail_, made.number, peer);
    } catch (const std::exception&) {
        made.failed();
    }
}

void RtcWire::answerTo(const std::string& peer, const net::Description& offer,
                       const std::vector<net::IceServer>& ice) {
    Link& made = begin(peer, ice);
    made.connection->onDataChannel(
        [mail = mail_, number = made.number, peer](const std::shared_ptr<rtc::DataChannel>& channel) {
            // It is handed over first, or it would be gone at once
            mail->put(number, wire::Gathered{peer}, channel);
            Link::listen(channel, mail, number, peer);
        });
    try {
        made.connection->setRemoteDescription(rtc::Description(offer.sdp, offer.type));
    } catch (const std::exception&) {
        made.failed();
    }
}

void RtcWire::takeAnswer(const std::string& peer, const net::Description& answer) {
    const Link* const with = link(peer);
    if (with == nullptr)
        return;
    try {
        with->connection->setRemoteDescription(rtc::Description(answer.sdp, answer.type));
    } catch (const std::exception&) {
        with->failed();
    }
}

void RtcWire::takeCandidate(const std::string& peer, const net::Candidate& candidate) {
    const Link* const with = link(peer);
    if (with == nullptr)
        return;
    try {
        with->connection->addRemoteCandidate(rtc::Candidate(candidate.text, candidate.channel));
    } catch (const std::exception&) {
        // One way less
    }
}

net::Description RtcWire::description(const std::string& peer) const {
    const Link* const with = link(peer);
    const std::optional<rtc::Description> said =
        with != nullptr ? with->connection->localDescription() : std::nullopt;
    return said ? net::Description{said->typeString(), std::string(*said)} : net::Description();
}

void RtcWire::drop(const std::string& peer) {
    if (const auto found = links_.find(peer); found != links_.end())
        links_.erase(found);
}

bool RtcWire::isOpen(const std::string& peer) const {
    const Link* const with = link(peer);
    return with != nullptr && with->states && with->states->isOpen();
}

bool RtcWire::isRelayed(const std::string& peer) const {
    const Link* const with = link(peer);
    rtc::Candidate here;
    rtc::Candidate there;
    if (with == nullptr || !with->connection->getSelectedCandidatePair(&here, &there))
        return false;
    return here.type() == rtc::Candidate::Type::Relayed || there.type() == rtc::Candidate::Type::Relayed;
}

void RtcWire::sendMessage(const std::string& peer, std::string_view text) {
    const Link* const with = link(peer);
    if (with == nullptr || !with->messages || !with->messages->isOpen())
        return;
    try {
        with->messages->send(std::string(text));
    } catch (const std::exception&) {
        // Closed meanwhile: that is told apart
    }
}

void RtcWire::sendState(const std::string& peer, std::span<const std::uint8_t> bytes) {
    const Link* const with = link(peer);
    if (with == nullptr || !with->states || !with->states->isOpen() ||
        with->states->bufferedAmount() > kMostWaiting)
        return;
    try {
        with->states->send(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    } catch (const std::exception&) {
        // As above
    }
}

std::vector<net::WireEvent> RtcWire::heard() {
    std::vector<Mail::Item> items;
    {
        const std::scoped_lock lock(mail_->mutex);
        items.swap(mail_->items);
    }
    std::vector<net::WireEvent> out;
    std::uint64_t closed = 0;
    for (Mail::Item& item : items) {
        const bool ofSocket = std::holds_alternative<wire::SocketText>(item.event) ||
                              std::holds_alternative<wire::SocketBytes>(item.event) ||
                              std::holds_alternative<wire::SocketClosed>(item.event);
        if (ofSocket) {
            if (!socket_ || socket_->number != item.from || closed == item.from)
                continue;
            // (An error and the closing after it are one)
            if (std::holds_alternative<wire::SocketClosed>(item.event))
                closed = item.from;
            out.push_back(std::move(item.event));
            continue;
        }
        Link* known = nullptr;
        for (const auto& [peer, one] : links_)
            if (one->number == item.from)
                known = one.get();
        if (known == nullptr)
            continue;
        if (item.channel) {
            (item.channel->label() == kMessages ? known->messages : known->states) = std::move(item.channel);
            continue;
        }
        out.push_back(std::move(item.event));
    }
    if (closed != 0 && socket_ && socket_->number == closed)
        socket_.reset();
    return out;
}

} // namespace lcd::online
