#pragma once

#include "net/wire.hpp"

#include <map>
#include <memory>
#include <string>

namespace lcd::online {

/// The network, by libdatachannel. It works on threads of its own: what they have to say waits for `heard`
class RtcWire final : public net::Wire {
public:
    /// @param certificates who is trusted to vouch for a server ("wss:"), as PEM. Empty: those the library
    /// finds by itself, which are none where it was built for another system than this one
    explicit RtcWire(std::string certificates = {});
    ~RtcWire() override;

    void openSocket(const std::string& address) override;
    void closeSocket() override;
    bool socketIsOpen() const override;
    void sendSocket(std::string_view text) override;
    void sendSocket(std::span<const std::uint8_t> bytes) override;

    void offerTo(const std::string& peer, const std::vector<net::IceServer>& ice) override;
    void answerTo(const std::string& peer, const net::Description& offer,
                  const std::vector<net::IceServer>& ice) override;
    void takeAnswer(const std::string& peer, const net::Description& answer) override;
    void takeCandidate(const std::string& peer, const net::Candidate& candidate) override;
    net::Description description(const std::string& peer) const override;
    void drop(const std::string& peer) override;

    bool isOpen(const std::string& peer) const override;
    bool isRelayed(const std::string& peer) const override;
    void sendMessage(const std::string& peer, std::string_view text) override;
    void sendState(const std::string& peer, std::span<const std::uint8_t> bytes) override;

    std::vector<net::WireEvent> heard() override;

private:
    struct Mail;
    struct Socket;
    struct Link;

    Link* link(const std::string& peer) const;
    Link& begin(const std::string& peer, const std::vector<net::IceServer>& ice);

    std::string certificates_;
    std::shared_ptr<Mail> mail_;
    std::unique_ptr<Socket> socket_;
    std::map<std::string, std::unique_ptr<Link>, std::less<>> links_;
    std::uint64_t made_ = 0;
};

} // namespace lcd::online
