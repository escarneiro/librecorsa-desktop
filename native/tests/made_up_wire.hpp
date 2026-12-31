#pragma once

#include "net/wire.hpp"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lcd::test {

/// A network that does nothing by itself: it keeps what it was asked to do, and says what the test has it say
class MadeUpWire final : public net::Wire {
public:
    void openSocket(const std::string& address) override {
        opened.push_back(address);
        open = true;
    }
    void closeSocket() override { open = false; }
    bool socketIsOpen() const override { return open; }
    void sendSocket(std::string_view text) override { said.emplace_back(text); }
    void sendSocket(std::span<const std::uint8_t> bytes) override {
        states.emplace_back(bytes.begin(), bytes.end());
    }

    void offerTo(const std::string& peer, const std::vector<net::IceServer>& ice) override {
        offers.push_back(peer);
        links.insert(peer);
        lastIce = ice;
    }
    void answerTo(const std::string& peer, const net::Description& offer,
                  const std::vector<net::IceServer>& ice) override {
        answers.emplace_back(peer, offer.sdp);
        links.insert(peer);
        lastIce = ice;
    }
    void takeAnswer(const std::string& peer, const net::Description& answer) override {
        taken.emplace_back(peer, answer.sdp);
    }
    void takeCandidate(const std::string& peer, const net::Candidate& candidate) override {
        candidates.emplace_back(peer, candidate.text + "|" + candidate.channel);
    }
    net::Description description(const std::string& peer) const override {
        const auto found = descriptions.find(peer);
        return found != descriptions.end() ? found->second : net::Description();
    }
    void drop(const std::string& peer) override {
        links.erase(peer);
        dropped.push_back(peer);
    }
    bool isOpen(const std::string& peer) const override { return links.contains(peer); }
    bool isRelayed(const std::string&) const override { return false; }
    void sendMessage(const std::string& peer, std::string_view text) override {
        messages.emplace_back(peer, text);
    }
    void sendState(const std::string& peer, std::span<const std::uint8_t> bytes) override {
        cars.emplace_back(peer, std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    }
    std::vector<net::WireEvent> heard() override { return std::exchange(next, {}); }

    void say(net::WireEvent event) { next.push_back(std::move(event)); }
    void server(const std::string& text) { say(net::wire::SocketText{text}); }
    /// Both channels of a link
    void link(const std::string& peer) {
        say(net::wire::LinkState{net::wire::LinkState::State::Connected, peer});
        say(net::wire::MessagesOpen{peer});
        say(net::wire::StatesOpen{peer});
    }
    void state(const std::string& peer, net::wire::LinkState::State how) {
        say(net::wire::LinkState{how, peer});
    }

    bool open = false;
    std::vector<std::string> opened;
    std::vector<std::string> said;
    std::vector<std::vector<std::uint8_t>> states;
    std::vector<std::string> offers;
    std::vector<std::pair<std::string, std::string>> answers;
    std::vector<std::pair<std::string, std::string>> taken;
    std::vector<std::pair<std::string, std::string>> candidates;
    std::map<std::string, net::Description> descriptions;
    std::vector<std::string> dropped;
    std::vector<std::pair<std::string, std::string>> messages;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> cars;
    std::set<std::string> links;
    std::vector<net::IceServer> lastIce;
    std::vector<net::WireEvent> next;
};

} // namespace lcd::test
