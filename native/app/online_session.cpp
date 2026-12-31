#include "app/online_session.hpp"

#include "content/player_settings.hpp"
#include "core/jsmath.hpp"
#include "net/car_sign.hpp"
#ifdef LCD_ONLINE
#include "online/rtc_wire.hpp"
#endif

#include <cstdio>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace lcd {

namespace {

/// Of the cars' physics: the web's `PHYSICS_VERSION` that they were ported from. A room is for one of them
constexpr int kPhysics = 9;

std::function<double()> chance() {
    return [dice = std::mt19937_64(std::random_device{}())]() mutable {
        return std::uniform_real_distribution<>(0.0, 1.0)(dice);
    };
}

std::unique_ptr<net::Wire> openWire() {
#ifdef LCD_ONLINE
    return std::make_unique<online::RtcWire>();
#else
    throw std::runtime_error("This program was built without racing online");
#endif
}

/// Nobody is at its other end
class DeadWire : public net::Wire {
public:
    void openSocket(const std::string&) override {}
    void closeSocket() override {}
    bool socketIsOpen() const override { return false; }
    void sendSocket(std::string_view) override {}
    void sendSocket(std::span<const std::uint8_t>) override {}
    void offerTo(const std::string&, const std::vector<net::IceServer>&) override {}
    void answerTo(const std::string&, const net::Description&, const std::vector<net::IceServer>&) override {}
    void takeAnswer(const std::string&, const net::Description&) override {}
    void takeCandidate(const std::string&, const net::Candidate&) override {}
    net::Description description(const std::string&) const override { return {}; }
    void drop(const std::string&) override {}
    bool isOpen(const std::string&) const override { return false; }
    bool isRelayed(const std::string&) const override { return false; }
    void sendMessage(const std::string&, std::string_view) override {}
    void sendState(const std::string&, std::span<const std::uint8_t>) override {}
    std::vector<net::WireEvent> heard() override { return {}; }
};

} // namespace

bool OnlineSession::possible() {
#ifdef LCD_ONLINE
    return true;
#else
    return false;
#endif
}

OnlineSession::OnlineSession(const Wish& wish)
    : wire_(openWire()), connection_(*wire_, net::RoomConnection::newTokens(), wish.server, chance()),
      room_(*wire_, connection_, net::Room::newPeer(chance()), kPhysics, chance()) {
    if (wish.hosts)
        std::fprintf(stderr, "The room's code is %s\n", room_.host(wish.code, wish.password).c_str());
    else
        room_.join(wish.code, wish.password);
}

OnlineSession::OnlineSession()
    : wire_(std::make_unique<DeadWire>()), pretended_(std::in_place),
      connection_(*wire_, net::RoomConnection::newTokens(), {}, chance()),
      room_(*wire_, connection_, net::Room::newPeer(chance()), kPhysics, chance()) {}

OnlineSession::~OnlineSession() {
    room_.leave();
}

void OnlineSession::setRoad(const std::optional<Driven>& driven) {
    road_.reset();
    if (!driven)
        return;
    trackId_ = driven->trackId;
    carId_ = driven->carId;
    skin_ = driven->skin;
    vehicle_ = driven->car.model;
    road_ = std::make_unique<net::SharedRoad>(driven->track, driven->car, trackId_);
    room_.setDriver(driver_, vehicle_, trackId_, std::nullopt);
}

void OnlineSession::setDriver(const PlayerSettings& settings) {
    net::Room::Driver driver{
        .name = driver_.name, .code = settings.driverCode, .colour = settings.driverColour};
    if (driver == driver_)
        return;
    driver_ = std::move(driver);
    if (road_)
        room_.setDriver(driver_, vehicle_, trackId_, std::nullopt);
}

void OnlineSession::advance(Clock::time_point moment, const std::optional<Own>& own,
                            const net::SharedRoad::ModelOf& modelOf, Ground& ground) {
    const double now = timeOf(moment);
    if (!own || !road_) {
        room_.frame(now, nullptr);
    } else {
        const net::SharedRoad::Own mine{.car = own->car,
                                        .pose = own->pose,
                                        .now = now,
                                        .seconds = own->seconds,
                                        .parked = own->parked,
                                        .heldOnGrid = false};
        road_->setRules({.collisions = room_.lobby() ? room_.settings().collisions : net::Collisions::On,
                         .race = std::nullopt});
        net::CarPacket packet = road_->tell(mine);
        packet.info.code = driver_.code;
        packet.info.colour = driver_.colour;
        packet.info.name = driver_.name;
        packet.info.vehicle = vehicle_;
        packet.info.livery = net::liveryWord({net::signOf(carId_), skin_});
        if (room_.lobby()) {
            const LapTimes& times = own->car.times;
            net::RaceProgress& at = packet.info.race.emplace();
            at.race = "practice";
            at.distance = js::round(own->car.place.s * 10.0) / 10.0;
            at.best = times.best;
            at.compound = kCompoundSlotNames[static_cast<std::size_t>(own->car.compound)];
        }
        std::vector<const net::RemoteCar*> cars = room_.frame(now, &packet);
        if (pretended_)
            for (const net::RemoteCar& car : *pretended_)
                cars.push_back(&car);
        road_->see(cars, mine, modelOf, ground);
    }
    for (const net::RoomNews& news : room_.news())
        if (std::holds_alternative<net::said::StatusChanged>(news))
            std::fprintf(stderr, "Room: %s\n", net::wordsOf(room_.status()).c_str());
}

std::vector<std::optional<DriveThread::Other>> OnlineSession::others() const {
    std::vector<std::optional<DriveThread::Other>> out;
    if (road_)
        for (const net::SharedRoad::Seat& seat : road_->seats())
            out.push_back(seat.car
                              ? std::optional(DriveThread::Other{.state = &*seat.car, .pose = seat.car->pose})
                              : std::nullopt);
    return out;
}

std::vector<bool> OnlineSession::ghosts() const {
    std::vector<bool> out;
    if (road_)
        for (const net::SharedRoad::Seat& seat : road_->seats())
            out.push_back(seat.ghost);
    return out;
}

} // namespace lcd
