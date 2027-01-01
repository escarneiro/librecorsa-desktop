#pragma once

#include "input/telemetry_out.hpp"

#include <QHostAddress>
#include <QUdpSocket>

#include <optional>
#include <string>

namespace lcd {

struct CarData;
struct DriveState;

/// Sends the drive's telemetry over UDP to a bridge on this computer (the web's `telemetry-out.ts`, 13.1): a
/// packet of JSON each frame, no more than 60 a second, while switched on and driving; one with the motion at
/// rest when driving stops. Nothing goes anywhere but 127.0.0.1
class TelemetrySender {
public:
    /// What a frame of the drive says
    struct Frame {
        /// The newest state, or none outside a drive
        const DriveState* state = nullptr;
        /// Driving and stepping: not paused, in a menu or a replay
        bool live = false;
        const CarData* car = nullptr;
        std::string track;
        /// Of the circuit (m)
        double lapLength = 0.0;
    };

    /// @param nowMs a steady clock's
    void frame(double nowMs, bool on, int port, const Frame& frame);
    /// How many were sent, for the self-test
    int sent() const { return sent_; }

private:
    void send(const TelemetryPacket& packet, int port);

    TelemetryScheduler scheduler_;
    std::optional<TelemetryPacket> last_;
    QUdpSocket socket_;
    int sent_ = 0;
};

} // namespace lcd
