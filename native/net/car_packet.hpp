#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// A car's state as it goes to the others some sixty times a second, about 90 bytes, and the checks on one
/// that comes in: whatever is read here is from somebody else's computer. The web version's format
/// (`state-codec.ts`), byte for byte
namespace lcd::net {

/// Goes up with each change to what is sent; another one is refused
inline constexpr std::uint8_t kProtocol = 7;
inline constexpr std::size_t kLongestPacket = 1024;
/// A message with several cars' packets, from whoever passes them on
inline constexpr std::size_t kLongestBundle = 12 * 1024;

/// How far a car is in a race
struct RaceProgress {
    std::string race;
    /// From the start line, laps included (m)
    double distance = 0.0;
    /// From lights out (s), once it has finished
    std::optional<double> finish;
    /// Those done at the finish
    std::optional<int> laps;
    // Lap times (ms)
    std::optional<double> best;
    std::optional<double> last;
    /// Time penalties taken at the flag (s)
    std::optional<double> penalty;
    /// "supersoft", "soft", "medium", "hard", "intermediate" or "wet"
    std::optional<std::string> compound;
    /// In a race over a time: the laps it had done when that was up
    std::optional<int> lapsAtTimeUp;
    bool retired = false;

    bool operator==(const RaceProgress&) const = default;
};

struct LiveryColours {
    std::string primary;
    std::string secondary;
    std::string accent;

    bool operator==(const LiveryColours&) const = default;
};

/// What seldom changes: sent now and then and when it does, and kept by whoever gets it (`CarInfoMemory`)
struct CarInfo {
    /// Three letters
    std::string code = "DRV";
    std::string colour = "#E10600";
    /// A livery's id, or word that there is none
    std::optional<std::string> livery;
    bool saidNoLivery = false;
    std::optional<LiveryColours> ownColours;
    std::optional<std::string> name;
    /// The web's id of the car model
    std::optional<std::string> vehicle;
    std::optional<std::string> track;
    /// Without its distance, which comes with each packet
    std::optional<RaceProgress> race;

    bool operator==(const CarInfo&) const = default;
};

/// The web's cars turn their front wheels as far (rad): what is told is their angle, and full lock is the
/// same for all
inline constexpr double kToldLock = 0.36;

/// One car at one moment. Vectors are x, y, z in the web's axes
struct CarPacket {
    /// Its driver's id in the room
    std::string peer;
    std::uint32_t number = 0;
    /// When, on the sender's clock, and how much later it left (ms)
    double at = 0.0;
    std::optional<double> delay;
    /// (m)
    std::array<double, 3> position{};
    std::array<double, 4> turn{0.0, 0.0, 0.0, 1.0};
    /// (m/s), (rad/s)
    std::array<double, 3> velocity{};
    std::array<double, 3> spin{};
    /// The front wheels' (rad)
    double steering = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    /// Front right, front left, rear right, rear left (rpm)
    std::array<double, 4> wheelSpeeds{};
    /// Along the lap (m)
    double along = 0.0;
    double speedKmh = 0.0;
    /// A danger to the others, by its own judgement: they pass through it
    bool hazard = false;
    bool flashing = false;
    bool inPits = false;
    bool offTrack = false;
    CarInfo info;
};

/// @param withInfo the seldom changing part too
std::vector<std::uint8_t> encodePacket(const CarPacket& packet, bool withInfo);

/// The last each car said of itself. At most 64 cars': made-up ids can't fill it up
class CarInfoMemory {
public:
    const CarInfo* of(std::string_view peer) const;
    void keep(const std::string& peer, CarInfo info);
    void forget(std::string_view peer);

private:
    std::map<std::string, CarInfo, std::less<>> cars_;
};

struct DecodedPacket {
    enum class Result {
        Good,
        /// Of another version of the game
        OtherProtocol,
        Malformed,
        /// A car that hasn't said yet who it is
        Unknown,
        /// Read, but with values no car has
        Unusable
    } result = Result::Malformed;
    CarPacket packet;
    /// The seldom changing part, if it came along: to be kept once it is known that the sender is who it
    /// says. Its race is there even when this packet's distance is no good
    std::optional<CarInfo> brought;
};
DecodedPacket decodePacket(std::span<const std::uint8_t> bytes, const CarInfoMemory& memory);

/// Packets in as few messages as they fit in, without those nobody would take
std::vector<std::vector<std::uint8_t>> encodeBundles(const std::vector<std::vector<std::uint8_t>>& packets);
bool isBundle(std::span<const std::uint8_t> bytes);
/// The packets in a message, a bundle or one alone (then itself), each still to be decoded. None from a
/// bundle that is malformed or of another version
std::vector<std::span<const std::uint8_t>> packetsIn(std::span<const std::uint8_t> bytes);

/// A room's driver ids: 1 to 64 letters, digits, "_" and "-"
bool isPeerId(std::string_view text);

} // namespace lcd::net
