#include "app/online_session.hpp"

#include "net/room_code.hpp"

#include "content/player_settings.hpp"
#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "net/car_sign.hpp"
#ifdef LCD_ONLINE
#include "online/rtc_wire.hpp"
#endif

#include "sim/other_physics.hpp"
#include <QSslCertificate>
#include <QSslConfiguration>
#include <algorithm>
#include <cstdio>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace lcd {

namespace {

/// Of the cars' physics: what the web's rooms say of the one they were ported from, which is the LC26's
/// number
/// (`simVersion`: its `PHYSICS_VERSION` and that car's own 530). A room is for one of them
constexpr int kPhysics = 9 + 530;
/// The desktop's own on physics V4 (`--physics v4`): not the web's V4 rooms' (its revision, 900010) until its
/// owner agrees to rooms with both (14.9), nor V3's, so that players on one physics only meet each other
constexpr int kPhysicsV4 = 7'900'010;

int physicsOfRooms() {
    return otherPhysicsInUse() ? kPhysicsV4 : kPhysics;
}

std::function<double()> chance() {
    return [dice = std::mt19937_64(std::random_device{}())]() mutable {
        return std::uniform_real_distribution<>(0.0, 1.0)(dice);
    };
}

std::function<std::unique_ptr<net::Wire>()>& madeUpWires() {
    static std::function<std::unique_ptr<net::Wire>()> none;
    return none;
}

/// Those this computer trusts to vouch for a server. Qt knows where each system keeps them
const std::string& trusted() {
    static const std::string all = [] {
        std::string out;
        for (const QSslCertificate& one : QSslConfiguration::systemCaCertificates())
            out += one.toPem().toStdString();
        if (out.empty())
            std::fprintf(stderr, "Room: this computer's certificates weren't found\n");
        return out;
    }();
    return all;
}

std::unique_ptr<net::Wire> openWire() {
    if (madeUpWires())
        return madeUpWires()();
#ifdef LCD_ONLINE
    return std::make_unique<online::RtcWire>(trusted());
#else
    throw std::runtime_error("This program was built without racing online");
#endif
}

/// This computer's player, for as long as the program runs: back in a room it is the same one
struct Identity {
    std::string peer = net::Room::newPeer(chance());
    net::RoomConnection::Tokens tokens = net::RoomConnection::newTokens();
};
const Identity& identity() {
    static const Identity one;
    return one;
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

void OnlineSession::setWires(std::function<std::unique_ptr<net::Wire>()> wires) {
    madeUpWires() = std::move(wires);
}

OnlineSession::OnlineSession(const Wish& wish)
    : wire_(openWire()), connection_(*wire_, identity().tokens, net::socketBase(wish.server), chance()),
      room_(*wire_, connection_, identity().peer, physicsOfRooms(), chance()) {
    connection_.setOwnRelay(wish.relay);
    room_.setKept(wish.kept);
    // In the host's car, but none in the host's own livery while there are others
    room_.setComputerLiveries([this](int place) -> std::optional<std::string> {
        if (carId_.empty())
            return std::nullopt;
        const std::size_t others = std::max<std::size_t>(skins_, 2) - 1;
        const std::size_t skin = skin_ + 1 + static_cast<std::size_t>(place) % others;
        return net::liveryWord({net::signOf(carId_), skin % std::max<std::size_t>(skins_, 1)});
    });
    room_.setWatching(wish.watches);
    if (wish.byHand && wish.hosts)
        room_.offerByHand();
    else if (wish.byHand)
        room_.answerByHand(wish.offer);
    else if (wish.hosts)
        std::fprintf(stderr, "The room's code is %s\n", room_.host(wish.code, wish.password).c_str());
    else
        room_.join(wish.code, wish.password);
}

OnlineSession::OnlineSession()
    : wire_(std::make_unique<DeadWire>()), pretended_(std::in_place),
      connection_(*wire_, net::RoomConnection::newTokens(), {}, chance()),
      room_(*wire_, connection_, net::Room::newPeer(chance()), physicsOfRooms(), chance()) {}

OnlineSession::~OnlineSession() {
    room_.leave();
}

void OnlineSession::setRoad(const std::optional<Driven>& driven) {
    road_.reset();
    desk_.setRoad(driven ? &driven->track : nullptr, driven ? driven->trackId : std::string(),
                  driven && driven->pitLane);
    touches_.clear();
    if (!driven)
        return;
    trackId_ = driven->trackId;
    carId_ = driven->carId;
    skin_ = driven->skin;
    skins_ = driven->skins;
    vehicle_ = driven->car.model;
    road_ = std::make_unique<net::SharedRoad>(driven->track, driven->car, trackId_);
    desk_.setUsual(
        [road = road_.get()](const std::string& vehicle, double s) { return road->usualOf(vehicle, s); });
    mod_.reset();
    room_.setDriver(driver_, vehicle_, trackId_, std::nullopt);
    if (wantedTrack_ == trackId_) {
        desk_.take(*held_);
        held_.reset();
        wantedTrack_.reset();
    }
}

void OnlineSession::setTrackMod(const std::optional<net::ModReference>& mod) {
    mod_ = mod;
    if (road_)
        room_.setDriver(driver_, vehicle_, trackId_, mod_);
    // It takes the package only with another circuit
    if (room_.isHost() && room_.settings().track == trackId_ &&
        room_.settings().trackMod.has_value() != mod_.has_value()) {
        net::RoomSettings settings = room_.settings();
        settings.trackMod = mod_;
        room_.settle(settings);
    }
}

bool OnlineSession::holds(const net::RoomNews& news) {
    if (std::holds_alternative<net::said::RaceEnded>(news) ||
        std::holds_alternative<net::said::QualifyingEnded>(news)) {
        held_.reset();
        wantedTrack_.reset();
        return false;
    }
    std::string track;
    if (const auto* race = std::get_if<net::said::RaceStarted>(&news))
        track = race->start.track;
    else if (std::holds_alternative<net::said::QualifyingStarted>(news))
        track = room_.lobbySettings().track;
    else
        return false;
    held_.reset();
    wantedTrack_.reset();
    if (track == trackId_ && road_)
        return false;
    held_ = news;
    wantedTrack_ = track;
    return true;
}

void OnlineSession::setDriver(const PlayerSettings& settings) {
    net::Room::Driver driver{
        .name = settings.driverName, .code = settings.driverCode, .colour = settings.driverColour};
    if (driver == driver_)
        return;
    driver_ = std::move(driver);
    if (road_)
        room_.setDriver(driver_, vehicle_, trackId_, mod_);
}

void OnlineSession::hear() {
    for (const net::RoomNews& news : room_.news()) {
        if (!holds(news))
            desk_.take(news);
        news_.push_back(news);
        if (std::holds_alternative<net::said::StatusChanged>(news))
            std::fprintf(stderr, "Room: %s\n", net::wordsOf(room_.status()).c_str());
    }
    if (planned_ && room_.isHost() && room_.lobby() && room_.lobby()->players.size() >= planned_->first) {
        room_.settle(planned_->second, true);
        room_.start();
        planned_.reset();
    }
}

void OnlineSession::tellResult() {
    const RaceState* const race = desk_.state().get();
    const bool final = race != nullptr && race->closed && race->official;
    if (std::exchange(told_, final) || !final)
        return;
    const std::vector<net::RoomRace::Driver> drivers = desk_.race()->drivers();
    std::string told;
    for (const RaceResult& result : race->results)
        told += " " + drivers[result.car].code + " " + (result.time ? js::toFixed(*result.time, 3) : "-");
    std::fprintf(stderr, "Room: official result%s\n", told.c_str());
}

void OnlineSession::advance(Clock::time_point moment, const std::optional<Own>& own,
                            const net::SharedRoad::ModelOf& modelOf, Ground& ground) {
    const double now = timeOf(moment);
    room_.hear(now);
    hear();
    if (!own || !road_) {
        desk_.follow(now, nullptr);
        desk_.see(room_.frame(now, nullptr));
        return;
    }
    const net::RaceDesk::Own player{
        .car = own->car,
        .autopilot = own->autopilot,
        .usual = desk_.drives() && desk_.race()->flag() ? road_->usual(own->car.place.s) : std::nullopt};
    desk_.follow(now, &player);
    std::vector<net::ComputerCar> computers;
    std::vector<net::CarPacket> theirs;
    std::vector<RoomComputers::Reading> readings;
    // Those of another start are still on their way out
    if (desk_.race() != nullptr && own->car.ownRace && own->car.ownRace->run == desk_.run() &&
        own->computers.size() == desk_.computers().size())
        for (std::size_t i = 0; i < own->computers.size(); i++) {
            const DriveThread::Computer& computer = own->computers[i];
            readings.push_back(computer.race);
            if (!computer.car)
                continue;
            computers.push_back({.driver = desk_.computers()[i],
                                 .place = i,
                                 .car = *computer.car->state,
                                 .pose = computer.car->pose,
                                 .race = computer.race});
            theirs.push_back(net::packetOf(computers.back(), trackId_, desk_.race()->start().id));
        }
    const net::SharedRoad::Own mine{.car = own->car,
                                    .pose = own->pose,
                                    .now = now,
                                    .seconds = own->seconds,
                                    .parked = own->parked,
                                    .heldOnGrid = desk_.heldOnGrid(),
                                    .computers = computers};
    const net::Collisions touches = desk_.drives()  ? desk_.race()->start().collisions
                                    : room_.lobby() ? room_.lobbySettings().collisions
                                                    : net::Collisions::On;
    road_->setRules({.collisions = touches, .race = desk_.rules()});
    net::CarPacket packet = road_->tell(mine);
    packet.info.code = driver_.code;
    packet.info.colour = driver_.colour;
    packet.info.name = driver_.name;
    packet.info.vehicle = vehicle_;
    packet.info.livery = net::liveryWord({net::signOf(carId_), skin_});
    packet.info.race = desk_.progress(own->car);
    if (room_.lobby() && !packet.info.race) {
        const LapTimes& times = own->car.times;
        net::RaceProgress& at = packet.info.race.emplace();
        at.race = "practice";
        at.distance = js::round(own->car.place.s * 10.0) / 10.0;
        at.best = times.best;
        at.compound = kCompoundSlotNames[static_cast<std::size_t>(own->car.compound)];
    }
    const bool seen = !watches();
    std::vector<const net::RemoteCar*> cars = room_.frame(now, seen ? &packet : nullptr, theirs);
    std::vector<net::RemoteCar> run;
    for (const net::CarPacket& car : theirs)
        run.push_back(net::seenAs(car));
    for (const net::RemoteCar& car : run)
        cars.push_back(&car);
    if (pretended_)
        for (const net::RemoteCar& car : *pretended_)
            cars.push_back(&car);
    desk_.see(cars, seen ? &packet : nullptr);
    if (!seen)
        focus_.follow(cars, desk_.race() != nullptr ? desk_.race()->start().id : std::string(), now);
    for (std::size_t i = 0; i < theirs.size(); i++)
        desk_.heard(theirs[i]);
    desk_.report(readings);
    if (own->car.usualLap && desk_.wantsUsualLap())
        desk_.takeUsualLap(*own->car.usualLap / js::max(0.5, own->car.weatherPace));
    tellResult();
    road_->see(cars, mine, modelOf, ground);
    tellTouches(readings);
}

void OnlineSession::tellTouches(std::span<const RoomComputers::Reading> readings) {
    // Softer than this nobody asks about one with the computer's (m/s)
    constexpr double kSoft = 0.5;
    const std::vector<net::RoomDriver>& drivers = desk_.computers();
    if (const std::optional<net::SharedRoad::Touch>& touch = road_->touch())
        if (touch->speed > kSoft ||
            std::ranges::find(drivers, touch->peer, &net::RoomDriver::id) == drivers.end())
            desk_.touched(room_.peer(), touch->peer, touch->speed);
    touches_.resize(readings.size());
    for (std::size_t i = 0; i < readings.size(); i++) {
        const RoomComputers::Reading& is = readings[i];
        if (std::exchange(touches_[i], is.touches) >= is.touches || !(is.touchSpeed > 0.0))
            continue;
        const std::size_t seat = static_cast<std::size_t>(is.touched) - 1;
        if (seat < road_->seats().size() && !road_->seats()[seat].peer.empty())
            desk_.touched(road_->seats()[seat].peer, drivers[i].id, is.touchSpeed);
    }
}

bool OnlineSession::watches() const {
    if (!room_.lobby())
        return false;
    return desk_.race() != nullptr ? desk_.race()->watches() : room_.watching();
}

std::optional<std::size_t> OnlineSession::watched() const {
    if (!road_ || !focus_.followed())
        return std::nullopt;
    const std::vector<net::SharedRoad::Seat>& seats = road_->seats();
    const auto at = std::ranges::find(seats, *focus_.followed(), &net::SharedRoad::Seat::peer);
    return at != seats.end() && at->car ? std::optional(static_cast<std::size_t>(at - seats.begin()))
                                        : std::nullopt;
}

std::vector<std::size_t> OnlineSession::numbers() const {
    // As many seats as have a number of their own
    constexpr std::size_t kSeats = kNumbers / 2;
    std::vector<std::size_t> out;
    if (desk_.race() == nullptr)
        return out;
    const std::vector<net::RoomRace::Driver> drivers = desk_.race()->drivers();
    out.push_back(kNumbers - 1);
    for (std::size_t i = 1; i < drivers.size(); i++) {
        std::size_t number = std::min(kSeats + i - 1, kNumbers - 2);
        for (std::size_t seat = 0; road_ && seat < std::min(road_->seats().size(), kSeats); seat++)
            if (road_->seats()[seat].peer == drivers[i].peer)
                number = seat;
        out.push_back(number);
    }
    return out;
}

std::optional<OnlineSession::ForDrive> OnlineSession::raceForDrive() {
    if (!desk_.drives() && desk_.computers().empty())
        return std::nullopt;
    if (numberedFrom_ != desk_.state()) {
        numberedFrom_ = desk_.state();
        numbered_ = numberedFrom_ != nullptr
                        ? std::make_shared<const RaceState>(net::renumbered(*numberedFrom_, numbers()))
                        : nullptr;
    }
    const net::RoomRace& race = *desk_.race();
    return ForDrive{.now = {.lights = std::nullopt,
                            .starts = std::nullopt,
                            .race = numbered_,
                            .over = race.hasFinished(),
                            .out = race.hasRetired() || race.watches(),
                            .flag = race.flagIsOut(),
                            .lastLap = race.lastLap(),
                            .lets = road_ && road_->lets() != OwnSafety::Why::None,
                            .safetyCar = race.safetyCarIsOut()},
                    .lights = momentOf(desk_.lightsAt()),
                    .starts = momentOf(desk_.startsAt())};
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
