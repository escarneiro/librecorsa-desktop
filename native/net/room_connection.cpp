#include "net/room_connection.hpp"

#include "net/car_packet.hpp"
#include "net/checks.hpp"
#include "net/room_code.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <utility>

// Ported from the web version's src/lib/sim/multiplayer-sync.ts (hostRoom, connectHostServer, putRoomBack,
// joinRoom, joinRoomServer, createPeerConnection, losePeer, emitPeersStatus, bindDataChannel,
// takeRoomServerRelay, the manual offers). Not ported: the public PeerJS broker, and other tabs of a browser

namespace lcd::net {

namespace {

using js::Value;
using Status = ConnectionStatus;

/// The host as a guest calls its link, and a guest, by its number at the server, as the host does
constexpr std::string_view kHostLink = "room_host";
constexpr std::string_view kGuestLink = "room_guest_";
/// Pauses before a lost server is tried again (ms), the last one each time from then on
constexpr std::array kRetries{1000.0, 3000.0, 5000.0, 10'000.0};
/// An offer without an answer for so long: nobody is there (ms)
constexpr double kNobodyThere = 15'000.0;
/// A link that is cut off often comes back by itself within this (ms)
constexpr double kMayComeBack = 5000.0;
/// The server answers a "ping" without waking up
constexpr double kPingEvery = 30'000.0;
/// By hand: ways are looked for no longer than this (ms)
constexpr double kLookFor = 1800.0;
/// This computer's own last socket may still be there for a moment
constexpr double kIntroduceAgain = 50.0;
constexpr std::size_t kLongestServerText = 256 * 1024;
constexpr std::size_t kMostIceServers = 8;

std::optional<Value> parsed(std::string_view text) {
    if (text.size() > kLongestServerText)
        return std::nullopt;
    std::optional<Value> v = js::parseJson(fromUtf8(text));
    return v && v->isRecord() ? std::move(v) : std::nullopt;
}

std::string json(const std::function<void(js::Writer&)>& write) {
    js::Writer w(0);
    w.open();
    write(w);
    w.close();
    return toUtf8(w.done());
}

void put(js::Writer& w, std::string_view key, std::string_view text) {
    w.text(key, fromUtf8(text));
}

bool isIceAddress(const std::string& address) {
    std::string start = address.substr(0, 6);
    std::ranges::transform(start, start.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return address.size() <= 256 &&
           (start.starts_with("stun:") || start.starts_with("turn:") || start.starts_with("turns:"));
}
bool passesOn(const IceServer& server) {
    return std::ranges::any_of(server.addresses,
                               [](const std::string& a) { return a[0] == 't' || a[0] == 'T'; });
}

/// Those a server names, if they are any (`sanitizeIceServers`)
std::vector<IceServer> iceServersOf(const Value* from) {
    std::vector<IceServer> out;
    if (from == nullptr)
        return out;
    for (std::size_t i = 0; i < from->items.size() && i < kMostIceServers; i++) {
        const Value& one = from->items[i];
        IceServer server;
        const auto add = [&server](const Value& address) {
            if (address.type == Value::Type::String && isIceAddress(toUtf8(address.text)))
                server.addresses.push_back(toUtf8(address.text));
        };
        if (const Value* several = listAt(one, "urls"))
            for (const Value& address : several->items)
                add(address);
        else if (const Value* alone = one.at("urls"))
            add(*alone);
        if (server.addresses.empty())
            continue;
        server.user = cutTextAt(one, "username", 512).value_or("");
        server.password = cutTextAt(one, "credential", 512).value_or("");
        out.push_back(std::move(server));
    }
    return out;
}

std::optional<Description> descriptionOf(const Value* from) {
    const std::u16string* type = from != nullptr ? textAt(*from, "type") : nullptr;
    const std::u16string* sdp = from != nullptr ? textAt(*from, "sdp") : nullptr;
    if (type == nullptr || sdp == nullptr || (*type != u"offer" && *type != u"answer"))
        return std::nullopt;
    return Description{toUtf8(*type), toUtf8(*sdp)};
}
std::optional<Candidate> candidateOf(const Value* from) {
    const std::u16string* text = from != nullptr ? textAt(*from, "candidate") : nullptr;
    if (text == nullptr || text->empty())
        return std::nullopt;
    const std::u16string* channel = textAt(*from, "sdpMid");
    return Candidate{toUtf8(*text), channel != nullptr ? toUtf8(*channel) : "0"};
}

void put(js::Writer& w, const Description& d) {
    put(w, "type", d.type);
    put(w, "sdp", d.sdp);
}

/// 12 hexadecimal digits
bool isGuestNumber(std::string_view id) {
    return id.size() == 12 &&
           std::ranges::all_of(id, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

} // namespace

std::string wordsOf(const ConnectionStatus& s) {
    using enum ConnectionStatus::Words;
    const auto room = [&s](std::string_view before, std::string_view after) {
        return std::string(before) + s.code + std::string(after);
    };
    switch (s.words) {
    case Idle:
        return "Host a room and send the code, or join with a friend's code.";
    case Opening:
        return room("Opening room ", "…");
    case Reopening:
        return room("Reconnecting to room ", "…");
    case Open:
        return room("Room ", " is open · waiting for players");
    case OpenElsewhere:
        return "This room is already open on another computer. Join it to race in it, or host a new room.";
    case HostedAlready:
        return "This room is already open in another session. Wait a moment and try hosting again.";
    case Joining:
        return room("Joining room ", "…");
    case NotFound:
        return "Couldn't find that room. Check the code and make sure the host keeps the game open.";
    case InItAlready:
        return "You're already in this room. Wait a moment and try joining again.";
    case Full:
        return "That room is full.";
    case Connected:
        return s.links == 1 ? "Connected to 1 player"
                            : "Connected to " + std::to_string(s.links) + " players";
    case PeerFailed:
        return "Couldn't connect to the other player. Try again, or connect on the same Wi-Fi network.";
    case PeerBlocked:
        return "Couldn't connect: one of your networks blocks direct connections. Use the same Wi-Fi or try "
               "another network.";
    case LostHost:
        return "Lost connection to the host. Try joining again.";
    case PeerLeft:
        return "Player left. Create a new offer to reconnect.";
    case Kicked:
        return "The host removed you from the room.";
    case NoServer:
        return "There is no room server set. Enter its address, or connect by hand.";
    case Unreachable:
        return "Couldn't reach the room server. Check your connection and try again, or connect by hand.";
    case PasswordNeeded:
        return "That room has a password. Enter it and join again.";
    case PasswordWrong:
        return "That password is wrong. Passwords are case-sensitive: check the capital letters.";
    case OldServer:
        return "Room passwords need a newer room server. Try again without a password.";
    case OtherVersion:
        return "This room is running a different version of the game. Everyone needs the same one.";
    case MakingOffer:
        return "Creating offer…";
    case OfferReady:
        return "Offer ready. Send it to the other player, then paste their answer.";
    case AnswerReady:
        return "Answer ready. Send it back to the host.";
    case AnswerTaken:
        return "Answer accepted · connecting…";
    case BadToken:
        return "That isn't an offer or an answer. Copy the whole text and try again.";
    }
    return {};
}

RoomConnection::Tokens RoomConnection::newTokens() {
    std::random_device random;
    const auto token = [&random] {
        static constexpr std::string_view kHex = "0123456789abcdef";
        std::string out;
        while (out.size() < 36)
            out += kHex[random() & 15U];
        return out;
    };
    return {token(), token()};
}

RoomConnection::RoomConnection(Wire& wire, Tokens tokens, std::string server, std::function<double()> chance)
    : wire_(wire), tokens_(std::move(tokens)), server_(std::move(server)), chance_(std::move(chance)) {}

void RoomConnection::setServer(std::string server) {
    server_ = std::move(server);
}

// ---- What the player asks for ----

void RoomConnection::begin(Status::Mode mode, bool hosting) {
    closeSocket();
    // Another offer by hand is for one more player
    if (!(mode == Status::Mode::ByHand && hosting && status_.mode == mode && hosting_))
        clearLinks();
    setByServer(nullptr);
    hosting_ = hosting;
    status_.mode = mode;
    status_.code.clear();
    key_.reset();
    serverIce_.clear();
    attempt_ = 0;
}

std::string RoomConnection::host(std::string_view code, std::string_view password) {
    begin(Status::Mode::Host, true);
    const std::string picked = roomCode(code);
    status_.code = isRoomCode(picked) ? picked : newRoomCode(chance_);
    if (server_.empty()) {
        giveUp(Status::Words::NoServer);
        return {};
    }
    key_ = roomKey(status_.code, password);
    say(Status::State::Connecting, Status::Words::Opening);
    openSocket();
    return status_.code;
}

void RoomConnection::join(std::string_view code, std::string_view password, bool toWatch) {
    const std::string wanted = roomCode(code);
    if (wanted.empty())
        return;
    begin(Status::Mode::Guest, false);
    status_.code = wanted;
    watching_ = toWatch;
    if (server_.empty()) {
        giveUp(Status::Words::NoServer);
        return;
    }
    key_ = roomKey(wanted, password);
    say(Status::State::Connecting, Status::Words::Joining);
    openSocket();
}

void RoomConnection::offerByHand() {
    begin(Status::Mode::ByHand, true);
    // One that is still waiting for its answer gives way
    if (!byHand_.empty()) {
        wire_.drop(byHand_);
        links_.erase(byHand_);
    }
    byHand_ = "manual_" + newRoomCode(chance_);
    links_.emplace(byHand_, Link());
    tokenWanted_ = true;
    tokenAt_ = now_ + kLookFor;
    say(Status::State::Connecting, Status::Words::MakingOffer);
    wire_.offerTo(byHand_, ice());
}

void RoomConnection::answerByHand(std::string_view offer) {
    const std::optional<std::string> text = fromBase64(offer);
    const std::optional<Value> whole = text ? parsed(*text) : std::nullopt;
    const std::optional<Description> said = descriptionOf(whole ? &*whole : nullptr);
    begin(Status::Mode::ByHand, false);
    if (!said || said->type != "offer") {
        giveUp(Status::Words::BadToken);
        return;
    }
    byHand_ = "manual_host_" + newRoomCode(chance_);
    links_.emplace(byHand_, Link());
    tokenWanted_ = true;
    tokenAt_ = now_ + kLookFor;
    say(Status::State::Connecting, Status::Words::MakingOffer);
    wire_.answerTo(byHand_, *said, ice());
}

void RoomConnection::takeAnswerByHand(std::string_view answer) {
    if (byHand_.empty() || !hosting_)
        return;
    const std::optional<std::string> text = fromBase64(answer);
    const std::optional<Value> whole = text ? parsed(*text) : std::nullopt;
    const std::optional<Description> said = descriptionOf(whole ? &*whole : nullptr);
    if (!said || said->type != "answer") {
        // The offer stands: the right text may still come
        say(status_.state, Status::Words::BadToken);
        return;
    }
    wire_.takeAnswer(byHand_, *said);
    byHand_.clear();
    if (status_.links == 0)
        say(Status::State::Connecting, Status::Words::AnswerTaken);
}

void RoomConnection::leave() {
    begin(Status::Mode::None, false);
    say(Status::State::Idle, Status::Words::Idle);
}

void RoomConnection::fail(Status::Words why) {
    giveUp(why);
}

void RoomConnection::giveUp(Status::Words why) {
    closeSocket();
    clearLinks();
    setByServer(nullptr);
    hosting_ = false;
    status_.code.clear();
    say(Status::State::Failed, why);
}

void RoomConnection::drop(const std::string& link) {
    lose(link, false);
}

void RoomConnection::introduce(const std::string& peer, const std::optional<std::string>& vehicle) {
    introduction_ = json([&](js::Writer& w) {
        w.text("t", u"join");
        put(w, "peerId", peer);
        if (vehicle)
            put(w, "vehicle", *vehicle);
    });
    wire_.sendSocket(introduction_);
}

void RoomConnection::tellServer(std::string_view text) {
    if (wire_.socketIsOpen())
        wire_.sendSocket(text);
}

std::vector<std::string> RoomConnection::links() const {
    std::vector<std::string> out;
    for (const auto& [id, link] : links_)
        if (link.messages)
            out.push_back(id);
    return out;
}

// ---- The server ----

void RoomConnection::openSocket() {
    std::string address = server_ + "/rooms/" + status_.code + "?role=" + (hosting_ ? "host" : "guest") +
                          "&token=" + (hosting_ ? tokens_.host : tokens_.guest) +
                          "&v=" + std::to_string(kProtocol);
    if (key_)
        address += "&key=" + *key_;
    if (!hosting_ && watching_)
        address += "&watch=1";
    phase_ = Phase::Opening;
    answered_ = false;
    introducedAgain_ = false;
    introduceAt_.reset();
    giveUpAt_.reset();
    nextPing_ = now_ + kPingEvery;
    wire_.openSocket(address);
}

void RoomConnection::closeSocket() {
    phase_ = Phase::Off;
    retryAt_.reset();
    giveUpAt_.reset();
    introduceAt_.reset();
    wire_.closeSocket();
}

void RoomConnection::retry() {
    closeSocket();
    retryAt_ = now_ + kRetries.at(std::min(static_cast<std::size_t>(attempt_), kRetries.size() - 1));
}

bool RoomConnection::linkedToHost() const {
    const auto found = links_.find(kHostLink);
    return found != links_.end() && found->second.states;
}

void RoomConnection::setByServer(const Value* mode) {
    if (mode != nullptr &&
        (mode->type != Value::Type::String || (mode->text != u"server" && mode->text != u"direct")))
        return;
    const bool so = mode != nullptr && mode->text == u"server";
    if (so == byServer_)
        return;
    byServer_ = so;
    news_.emplace_back(news::ByServer{so});
}

void RoomConnection::take(const wire::SocketText& e) {
    // (After the socket was given up in this very step)
    if (phase_ == Phase::Off || e.text == "pong")
        return;
    const std::optional<Value> message = parsed(e.text);
    if (!message)
        return;
    if (message->at("ctl") != nullptr && textAt(*message, "from") != nullptr) {
        // In a big room the clocks' questions go this way, as the cars do
        news_.emplace_back(news::Message{"", e.text});
        return;
    }
    const std::string kind = cutTextAt(*message, "t", 40).value_or("");
    if (kind == "relay" || kind == "welcome")
        setByServer(message->at("relay") != nullptr ? message->at("relay") : message->at("mode"));
    if (kind == "relay" || kind.empty())
        return;
    if (kind == "error" && textAt(*message, "code") != nullptr &&
        *textAt(*message, "code") == u"peer_id_taken") {
        if (introducedAgain_) {
            giveUp(hosting_ ? Status::Words::HostedAlready : Status::Words::InItAlready);
            return;
        }
        introducedAgain_ = true;
        introduceAt_ = now_ + kIntroduceAgain;
        return;
    }
    if (hosting_)
        takeAsHost(*message, kind);
    else
        takeAsGuest(*message, kind);
}

void RoomConnection::takeAsHost(const Value& message, std::string_view kind) {
    if (kind == "welcome") {
        // One that knows no passwords would let anybody in
        if (key_ && !trueAt(message, "locked")) {
            giveUp(Status::Words::OldServer);
            return;
        }
        phase_ = Phase::Open;
        attempt_ = 0;
        introducedAgain_ = false;
        serverIce_ = iceServersOf(listAt(message, "iceServers"));
        if (status_.links == 0)
            say(Status::State::Connecting, Status::Words::Open);
        news_.emplace_back(news::Welcomed{});
    } else if (kind == "taken") {
        giveUp(Status::Words::OpenElsewhere);
    } else if (kind == "signal") {
        const std::string guest = cutTextAt(message, "from", 40).value_or("");
        const Value* data = objectAt(message, "data");
        if (!isGuestNumber(guest) || data == nullptr)
            return;
        const std::string link = std::string(kGuestLink) + guest;
        if (const std::optional<Description> offer = descriptionOf(objectAt(*data, "sdp"));
            offer && offer->type == "offer") {
            // Its offer anew: the link it had is over
            if (links_.contains(link))
                lose(link, false);
            links_.emplace(link, Link());
            wire_.answerTo(link, *offer, ice());
        } else if (const std::optional<Candidate> way = candidateOf(objectAt(*data, "candidate"));
                   way && links_.contains(link)) {
            wire_.takeCandidate(link, *way);
        }
    } else {
        news_.emplace_back(news::ServerSaid{message});
    }
}

void RoomConnection::takeAsGuest(const Value& message, std::string_view kind) {
    if (kind == "welcome") {
        phase_ = Phase::Open;
        introducedAgain_ = false;
        serverIce_ = iceServersOf(listAt(message, "iceServers"));
        news::Welcomed welcomed;
        if (const Value* settings = objectAt(message, "settings"))
            welcomed.settings = settingsFrom(*settings);
        news_.emplace_back(std::move(welcomed));
        if (linkedToHost()) {
            // Only the server was lost: there is nothing to offer
            answered_ = true;
            attempt_ = 0;
            return;
        }
        links_.insert_or_assign(std::string(kHostLink), Link());
        wire_.offerTo(std::string(kHostLink), ice());
        giveUpAt_ = now_ + kNobodyThere;
    } else if (kind == "kicked") {
        news_.emplace_back(news::Kicked{});
        giveUp(Status::Words::Kicked);
    } else if (kind == "nohost" || kind == "full") {
        // The host's own way to the server may be open again in a moment
        if (linkedToHost())
            retry();
        else
            giveUp(kind == "full" ? Status::Words::Full : Status::Words::NotFound);
    } else if (kind == "password") {
        const std::string code = status_.code;
        giveUp(trueAt(message, "wrong") ? Status::Words::PasswordWrong : Status::Words::PasswordNeeded);
        // To be asked for, and joined again
        status_.code = code;
    } else if (kind == "signal") {
        const Value* data = objectAt(message, "data");
        if (data == nullptr || !links_.contains(kHostLink))
            return;
        if (const std::optional<Description> answer = descriptionOf(objectAt(*data, "sdp"));
            answer && answer->type == "answer") {
            answered_ = true;
            giveUpAt_.reset();
            wire_.takeAnswer(std::string(kHostLink), *answer);
        } else if (const std::optional<Candidate> way = candidateOf(objectAt(*data, "candidate"))) {
            wire_.takeCandidate(std::string(kHostLink), *way);
        }
    } else {
        news_.emplace_back(news::ServerSaid{message});
    }
}

void RoomConnection::take(const wire::SocketBytes& e) {
    if (e.bytes.size() <= kLongestBundle)
        news_.emplace_back(news::ServerStates{e.bytes});
}

void RoomConnection::take(const wire::SocketClosed&) {
    if (phase_ == Phase::Off)
        return;
    if (hosting_) {
        if (phase_ == Phase::Opening && attempt_ == 0) {
            giveUp(Status::Words::Unreachable);
            return;
        }
        retry();
        if (status_.links == 0)
            say(Status::State::Connecting, Status::Words::Reopening);
        return;
    }
    if (linkedToHost()) {
        retry();
        return;
    }
    if (!answered_)
        giveUp(Status::Words::Unreachable);
    else
        // The link to the host may still come about
        closeSocket();
}

// ---- The links ----

std::vector<IceServer> RoomConnection::ice() const {
    // They tell a computer its address as seen from outside, and hear nothing else
    std::vector<IceServer> out{{{"stun:stun.l.google.com:19302"}, {}, {}},
                               {{"stun:stun1.l.google.com:19302"}, {}, {}}};
    out.insert(out.end(), serverIce_.begin(), serverIce_.end());
    if (ownRelay_)
        out.push_back(*ownRelay_);
    return out;
}

void RoomConnection::take(const wire::Described& e) {
    if (e.peer == byHand_ || !links_.contains(e.peer) || !wire_.socketIsOpen())
        return;
    wire_.sendSocket(json([&](js::Writer& w) {
        w.text("t", u"signal");
        if (e.peer.starts_with(kGuestLink))
            put(w, "to", std::string_view(e.peer).substr(kGuestLink.size()));
        w.inside("data");
        w.inside("sdp");
        put(w, e.description);
        w.close();
        w.close();
    }));
}

void RoomConnection::take(const wire::Found& e) {
    if (e.peer == byHand_ || status_.mode == Status::Mode::ByHand || !links_.contains(e.peer) ||
        !wire_.socketIsOpen())
        return;
    wire_.sendSocket(json([&](js::Writer& w) {
        w.text("t", u"signal");
        if (e.peer.starts_with(kGuestLink))
            put(w, "to", std::string_view(e.peer).substr(kGuestLink.size()));
        w.inside("data");
        w.inside("candidate");
        put(w, "candidate", e.candidate.text);
        put(w, "sdpMid", e.candidate.channel);
        w.number("sdpMLineIndex", 0);
        w.close();
        w.close();
    }));
}

void RoomConnection::take(const wire::Gathered& e) {
    if (e.peer == byHand_ && tokenWanted_)
        giveToken();
}

void RoomConnection::giveToken() {
    const Description whole = wire_.description(byHand_);
    if (whole.sdp.empty()) {
        // Not even begun: a little later
        tokenAt_ = now_ + kIntroduceAgain;
        return;
    }
    tokenWanted_ = false;
    tokenAt_.reset();
    news_.emplace_back(news::Token{base64(json([&](js::Writer& w) { put(w, whole); }))});
    say(Status::State::Connecting, hosting_ ? Status::Words::OfferReady : Status::Words::AnswerReady);
    // An answer is all a guest has to say
    if (!hosting_)
        byHand_.clear();
}

void RoomConnection::take(const wire::LinkState& e) {
    const auto found = links_.find(e.peer);
    if (found == links_.end())
        return;
    using enum wire::LinkState::State;
    switch (e.state) {
    case Connected:
        found->second.cutSince.reset();
        break;
    case Disconnected:
        if (!found->second.cutSince)
            found->second.cutSince = now_;
        break;
    case Failed:
        lose(e.peer, !found->second.states);
        break;
    case Closed:
        lose(e.peer, false);
        break;
    }
}

void RoomConnection::take(const wire::MessagesOpen& e) {
    const auto found = links_.find(e.peer);
    if (found == links_.end() || found->second.messages)
        return;
    found->second.messages = true;
    news_.emplace_back(news::Linked{e.peer});
}

void RoomConnection::take(const wire::StatesOpen& e) {
    const auto found = links_.find(e.peer);
    if (found == links_.end() || found->second.states)
        return;
    found->second.states = true;
    status_.links++;
    say(Status::State::Connected, Status::Words::Connected);
}

void RoomConnection::take(const wire::StatesClosed& e) {
    lose(e.peer, false);
}

void RoomConnection::take(const wire::PeerText& e) {
    if (e.text.size() <= kLongestMessage * 3 && links_.contains(e.peer))
        news_.emplace_back(news::Message{e.peer, e.text});
}

void RoomConnection::take(const wire::PeerBytes& e) {
    if (e.bytes.size() <= kLongestBundle && links_.contains(e.peer))
        news_.emplace_back(news::States{e.peer, e.bytes});
}

void RoomConnection::lose(const std::string& link, bool blocked) {
    const auto found = links_.find(link);
    if (found == links_.end())
        return;
    const Link was = found->second;
    // (`link` may be the key itself)
    const std::string id = link;
    links_.erase(found);
    wire_.drop(id);
    if (byHand_ == id) {
        byHand_.clear();
        tokenWanted_ = false;
        tokenAt_.reset();
    }
    if (was.states)
        status_.links--;
    news_.emplace_back(news::Unlinked{id});
    afterLoss(blocked);
}

void RoomConnection::afterLoss(bool blocked) {
    if (status_.links > 0) {
        say(Status::State::Connected, Status::Words::Connected);
    } else if (blocked) {
        const std::vector<IceServer> servers = ice();
        say(Status::State::Failed,
            std::ranges::any_of(servers, passesOn) ? Status::Words::PeerFailed : Status::Words::PeerBlocked);
    } else if (!hosting_) {
        // Its one link was to the host, and nothing dials it again
        closeSocket();
        say(Status::State::Failed, Status::Words::LostHost);
    } else if (status_.mode == Status::Mode::Host) {
        say(Status::State::Connecting,
            phase_ == Phase::Open ? Status::Words::Open : Status::Words::Reopening);
    } else {
        say(Status::State::Connecting, Status::Words::PeerLeft);
    }
}

void RoomConnection::clearLinks() {
    for (const auto& [id, link] : links_) {
        wire_.drop(id);
        news_.emplace_back(news::Unlinked{id});
    }
    links_.clear();
    byHand_.clear();
    tokenWanted_ = false;
    tokenAt_.reset();
    status_.links = 0;
}

void RoomConnection::say(Status::State state, Status::Words words) {
    status_.state = state;
    status_.words = words;
    news_.emplace_back(news::StatusChanged{});
}

std::vector<ConnectionNews> RoomConnection::step(double now) {
    now_ = now;
    for (const WireEvent& event : wire_.heard())
        std::visit([this](const auto& e) { take(e); }, event);

    if (phase_ != Phase::Off && now_ >= nextPing_) {
        nextPing_ = now_ + kPingEvery;
        tellServer("ping");
    }
    if (introduceAt_ && now_ >= *introduceAt_) {
        introduceAt_.reset();
        tellServer(introduction_);
    }
    if (giveUpAt_ && now_ >= *giveUpAt_)
        giveUp(Status::Words::NotFound);
    if (tokenAt_ && now_ >= *tokenAt_)
        giveToken();
    if (retryAt_ && now_ >= *retryAt_) {
        retryAt_.reset();
        attempt_++;
        if (hosting_ || linkedToHost())
            openSocket();
    }
    std::vector<std::string> gone;
    for (const auto& [id, link] : links_)
        if (link.cutSince && now_ - *link.cutSince >= kMayComeBack)
            gone.push_back(id);
    for (const std::string& id : gone)
        lose(id, false);
    return std::exchange(news_, {});
}

} // namespace lcd::net
