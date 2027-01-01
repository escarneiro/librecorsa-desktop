#include "app/telemetry_sender.hpp"

#include "sim/car_data.hpp"
#include "sim/drive_state.hpp"

namespace lcd {

void TelemetrySender::frame(double nowMs, bool on, int port, const Frame& frame) {
    const bool live = frame.live && frame.state != nullptr && frame.car != nullptr;
    switch (scheduler_.step(nowMs, on, live)) {
    case TelemetryScheduler::Action::Live: {
        const DriveState& state = *frame.state;
        const TelemetryCar figures = telemetryCar(*frame.car);
        const ChassisAngles angles = chassisAngles(state.pose.orientation);
        const TelemetryPacket packet =
            telemetryPacket(telemetryIn(state, frame.lapLength), {.car = frame.car->model,
                                                                  .track = frame.track,
                                                                  .maxRpm = figures.maxRpm,
                                                                  .limiterRpm = figures.limiterRpm,
                                                                  .shiftRpm = figures.shiftRpm,
                                                                  .gearCount = figures.gearCount,
                                                                  .yawRate = state.place.turning,
                                                                  .pitch = angles.pitch,
                                                                  .roll = angles.roll,
                                                                  .nowMs = nowMs});
        send(packet, port);
        last_ = packet;
        break;
    }
    case TelemetryScheduler::Action::Resting:
        if (last_)
            send(restingPacket(*last_, nowMs), port);
        break;
    case TelemetryScheduler::Action::None:
        break;
    }
}

void TelemetrySender::send(const TelemetryPacket& packet, int port) {
    const std::string text = telemetryJson(packet);
    // Nobody listening is no fault: a datagram to a closed port is simply lost
    if (socket_.writeDatagram(text.data(), static_cast<qint64>(text.size()),
                              QHostAddress(QHostAddress::LocalHost), static_cast<quint16>(port)) >= 0)
        sent_++;
}

} // namespace lcd
