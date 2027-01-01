#pragma once

// The other cars on the circuit, each heard from where it is (the web's `opponent-audio.ts`): the nearest
// ones through a fixed set of voices, each with the outside of that car's own bank, its skids and its
// touches, quieter and duller with distance and with the pitch of a car that comes or goes.

#include "audio/car_sound.hpp"
#include "audio/nodes.hpp"
#include "audio/panner.hpp"
#include "audio/sound_bank.hpp"
#include "audio/sound_graph.hpp"
#include "audio/sound_random.hpp"
#include "core/quaternion.hpp"
#include "core/vector3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// One of the other cars, as it is heard at one moment
struct HeardCar {
    /// Always the same for the same car
    int id = 0;
    /// Which of the sounds it has
    std::size_t sound = 0;
    Vector3 position;
    /// m/s
    Vector3 velocity;
    /// From its own axes to the world's: + z ahead
    Quaternion orientation;
    double throttle = 0.0;
    /// Turns a minute: front left, front right, rear left, rear right
    std::array<double, 4> wheelRpms{};
    /// Its engine's revs; 0 where nobody knows them: worked out from its speed
    double rpm = 0.0;
    int gear = 0;
    /// Another car touches it
    bool touched = false;
};

/// All of them, and who hears them
struct HeardCars {
    static constexpr std::size_t kMost = 64;
    std::array<HeardCar, kMost> cars{};
    std::size_t count = 0;
    /// Otherwise none is heard
    bool on = false;
    /// The camera, and its own directions in the world: it looks along -back
    Vector3 ears;
    Vector3 right{1.0, 0.0, 0.0};
    Vector3 up{0.0, 1.0, 0.0};
    Vector3 back{0.0, 0.0, 1.0};
    /// They are heard from inside a car
    bool inside = false;
    /// Fewer of them, and only by the loudness of each side (the Low graphics quality)
    bool plain = false;
};

/// What cars of one model sound like. The other cars are heard by the outside of its bank, and are silent
/// without one
struct ModelSound {
    std::shared_ptr<const CarSoundFiles> files;
    CarSoundSource source;
};

/// The web's `nominalGearRpm`: a gear and revs for a car of which only the speed is known
struct NominalGear {
    int gear = 1;
    double rpm = 0.0;
};
/// @param speed m/s
/// @param gear the last one worked out
NominalGear nominalGear(double speed, double limiterRpm, int gear);

class OtherCarsSound {
public:
    static constexpr std::size_t kVoices = 8;
    /// The nearest, which are heard as a head hears them; the others only by the loudness of each side
    static constexpr std::size_t kHeadVoices = 4;
    static constexpr std::size_t kPlainVoices = 3;

    /// Builds its nodes into `graph`, before that starts
    OtherCarsSound(SoundGraph& graph, SoundNode& destination, std::vector<ModelSound> sounds,
                   std::uint32_t seed);
    ~OtherCarsSound();
    OtherCarsSound(const OtherCarsSound&) = delete;
    OtherCarsSound& operator=(const OtherCarsSound&) = delete;

    /// On the sound thread, between quanta
    /// @param seconds since the last one
    void frame(const HeardCars& now, double seconds) noexcept;

private:
    struct Sound;
    class Voice;

    SoundGraph& graph_;
    SoundRandom random_;
    std::vector<std::unique_ptr<Sound>> sounds_;
    std::vector<std::unique_ptr<Voice>> voices_;
    BiquadNode* cabin_ = nullptr;
    GainNode* bus_ = nullptr;
    double inside_ = 0.0;
    std::optional<Vector3> ears_;
    /// m/s
    Vector3 earsMove_;
};

} // namespace lcd
