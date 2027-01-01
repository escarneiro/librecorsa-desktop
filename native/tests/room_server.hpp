#pragma once

#include "content/js_json.hpp"

#include <rtc/rtc.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace lcd::test {

/// A room server for the tests, as much of the web's own (`cloudflare/api/room.ts`) as introduces players to
/// each other
class RoomServer {
public:
    /// Its certificate and key, for "wss:"
    struct Papers {
        std::string certificate;
        std::string key;
    };
    explicit RoomServer(std::uint16_t port = 0, const std::optional<Papers>& papers = std::nullopt) {
        rtc::WebSocketServer::Configuration how;
        how.port = port;
        how.bindAddress = "127.0.0.1";
        if (papers) {
            how.enableTls = true;
            how.certificatePemFile = papers->certificate;
            how.keyPemFile = papers->key;
        }
        server_ = std::make_unique<rtc::WebSocketServer>(how);
        server_->onClient([this](std::shared_ptr<rtc::WebSocket> socket) { take(std::move(socket)); });
    }
    ~RoomServer() {
        server_->stop();
        std::map<int, One> last;
        {
            const std::scoped_lock lock(mutex_);
            last.swap(sockets_);
        }
        // Without the lock: taking a callback away waits for one that is running, which may want it
        for (auto& [number, one] : last) {
            one.socket->resetCallbacks();
            one.socket->close();
        }
    }

    std::uint16_t port() const { return server_->port(); }
    std::string address() const { return "ws://127.0.0.1:" + std::to_string(port()); }

    /// Every socket is lost at once, as when a server is started anew
    void cut() {
        std::vector<std::shared_ptr<rtc::WebSocket>> all;
        {
            const std::scoped_lock lock(mutex_);
            for (const auto& [number, one] : sockets_)
                all.push_back(one.socket);
        }
        for (const auto& socket : all)
            socket->close();
    }
    int connections() {
        const std::scoped_lock lock(mutex_);
        return made_;
    }

private:
    struct One {
        std::shared_ptr<rtc::WebSocket> socket;
        bool host = false;
        std::string room;
        std::string token;
        std::string key;
    };

    static std::string part(const std::string& path, const std::string& name) {
        const std::size_t at = path.find(name + "=");
        if (at == std::string::npos)
            return {};
        const std::size_t from = at + name.size() + 1;
        return path.substr(from, path.find('&', from) - from);
    }

    void take(std::shared_ptr<rtc::WebSocket> socket) {
        int number = 0;
        {
            const std::scoped_lock lock(mutex_);
            number = ++made_;
            sockets_[number] = {socket, false, {}, {}, {}};
        }
        // Weak, or the socket would keep itself
        std::weak_ptr<rtc::WebSocket> weak = socket;
        socket->onOpen([this, number, weak] {
            if (const auto open = weak.lock())
                admit(number, *open);
        });
        socket->onMessage([](const rtc::binary&) {},
                          [this, number](const std::string& text) { pass(number, text); });
        socket->onClosed([this, number] {
            const std::scoped_lock lock(mutex_);
            sockets_.erase(number);
        });
    }

    void admit(int number, rtc::WebSocket& socket) {
        const std::string path = socket.path().value_or("");
        const std::scoped_lock lock(mutex_);
        const auto found = sockets_.find(number);
        if (found == sockets_.end())
            return;
        One& one = found->second;
        const std::size_t at = path.find("/rooms/");
        one.room = at == std::string::npos ? "" : path.substr(at + 7, path.find('?') - at - 7);
        one.host = part(path, "role") == "host";
        one.token = part(path, "token");
        one.key = part(path, "key");
        const auto refuse = [&](const std::string& why) {
            one.room.clear();
            socket.send(why);
            socket.close();
        };
        const One* const host = hostOf(one.room, number);
        if (one.host) {
            if (host != nullptr && host->token != one.token)
                return refuse(R"({"t":"taken"})");
            if (host != nullptr)
                host->socket->close();
            socket.send(one.key.empty()
                            ? R"({"t":"welcome","iceServers":[],"relay":"direct"})"
                            : R"({"t":"welcome","iceServers":[],"relay":"direct","locked":true})");
            return;
        }
        if (host == nullptr)
            return refuse(R"({"t":"nohost"})");
        if (host->key != one.key)
            return refuse(one.key.empty() ? R"({"t":"password","wrong":false})"
                                          : R"({"t":"password","wrong":true})");
        socket.send(R"({"t":"welcome","id":")" + idOf(number) +
                    R"(","iceServers":[],"settings":{"trackId":"test_pad","laps":7}})");
    }

    void pass(int number, const std::string& text) {
        const std::scoped_lock lock(mutex_);
        const auto from = sockets_.find(number);
        if (from == sockets_.end())
            return;
        if (text == "ping") {
            from->second.socket->send("pong");
            return;
        }
        const std::optional<js::Value> message = js::parseJson(fromUtf8(text));
        const js::Value* kind = message ? message->at("t") : nullptr;
        const js::Value* data = message ? message->at("data") : nullptr;
        if (kind == nullptr || kind->text != u"signal" || data == nullptr)
            return;
        // As it came, but for who it is from
        const std::string body = text.substr(text.find("\"data\""));
        if (from->second.host) {
            const js::Value* to = message->at("to");
            for (const auto& [other, one] : sockets_)
                if (to != nullptr && !one.host && js::sameText(to->text, idOf(other)))
                    one.socket->send(R"({"t":"signal",)" + body);
        } else if (const One* const host = hostOf(from->second.room, number)) {
            host->socket->send(R"({"t":"signal","from":")" + idOf(number) + R"(",)" + body);
        }
    }

    static std::string idOf(int number) {
        std::string digits = std::to_string(number);
        return std::string(12 - digits.size(), '0') + digits;
    }
    const One* hostOf(const std::string& room, int but) const {
        for (const auto& [number, one] : sockets_)
            if (number != but && one.host && one.room == room && !room.empty())
                return &one;
        return nullptr;
    }

    std::mutex mutex_;
    std::map<int, One> sockets_;
    int made_ = 0;
    std::unique_ptr<rtc::WebSocketServer> server_;
};

} // namespace lcd::test
