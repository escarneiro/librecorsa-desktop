#include "app/force_test.hpp"

#include "input/controls.hpp"
#include "input/direction_test.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace lcd {

namespace {

constexpr double kLeadInSeconds = 3.0;
constexpr qint64 kStalledMs = 250;
/// The test asks for less than this. 0.1 s from nothing to the limit.
constexpr ForceLimits kLimits{0.3, 3.0};
/// Of the way from the middle to the end: 90 degrees on a wheel that turns 900. With nobody holding it, a
/// wheel would otherwise run up to its end stop.
constexpr double kFarthestTurn = 0.2;

} // namespace

const InputDevice* ForceTest::device(std::uint32_t id) const {
    const auto& all = input_.all();
    const auto found = std::ranges::find(all, id, &InputDevice::id);
    return found != all.end() ? &*found : nullptr;
}

void ForceTest::start(bool invert) {
    const InputDevice* wheel = wheel_ ? device(*wheel_) : nullptr;
    if (running() || wheel == nullptr)
        return;
    const std::uint32_t id = wheel->id;
    startButtons_ = wheel->buttons;
    startSteer_.reset();
    try {
        feedback_ = std::make_unique<ForceFeedback>(id, kLimits);
    } catch (const std::exception& e) {
        setStatus(QString::fromUtf8(e.what()));
        return;
    }
    deviceId_ = id;
    invert_ = invert;
    time_.start();
    sinceUpdate_.start();
    update(axes_);
    emit changed();
}

void ForceTest::stop(const QString& why) {
    if (!running())
        return;
    feedback_->stop();
    const ForceStats stats = feedback_->stats();
    feedback_.reset();
    status_ = why;
    if (stats.seconds > 0.0)
        status_ += QString("\n%1 forces a second, longest gap %2 ms, slowest to send %3 ms")
                       .arg(stats.sent / stats.seconds, 0, 'f', 0)
                       .arg(stats.longestGapMs, 0, 'f', 1)
                       .arg(stats.slowestSendMs, 0, 'f', 1);
    emit changed();
}

void ForceTest::update(const WheelAxes& axes) {
    axes_ = axes;
    const std::optional<WheelReading> reading = readWheel(input_.all(), axes);
    wheel_ = reading ? std::optional(reading->device) : std::nullopt;
    if (available_ != wheel_.has_value()) {
        available_ = wheel_.has_value();
        emit changed();
    }
    if (!running())
        return;
    // The pull has ended by itself; it shouldn't come back as a surprise
    if (sinceUpdate_.restart() > kStalledMs)
        return stop("Stopped: the program stalled");
    const InputDevice* pulled = wheel_ == deviceId_ ? device(deviceId_) : nullptr;
    if (pulled == nullptr || feedback_->failed())
        return stop("Stopped: the wheel is gone");
    for (std::size_t i = 0; i < pulled->buttons.size(); i++) {
        if (pulled->buttons[i] && !startButtons_[i])
            return stop("Stopped by a button on the wheel");
        startButtons_[i] = pulled->buttons[i];
    }
    const double t = static_cast<double>(time_.elapsed()) / 1000.0 - kLeadInSeconds;
    if (t >= kDirectionTestSeconds)
        return stop("Done");
    // Only the test's own turning counts, not the player's before it
    if (t < 0.0)
        startSteer_.reset();
    else if (!startSteer_ && reading->steerHeard)
        startSteer_ = reading->steer;
    if (startSteer_ && std::fabs(reading->steer - *startSteer_) > kFarthestTurn)
        return stop("Stopped: the wheel turned far enough");

    const double force = invert_ ? -directionTestForce(t) : directionTestForce(t);
    feedback_->set(force);
    if (t < 0.0)
        setStatus(QString("Hands clear of the spokes: pulls in %1").arg(std::ceil(-t), 0, 'f', 0));
    else if (force != 0.0)
        setStatus(force > 0.0 ? "Pulling RIGHT" : "Pulling LEFT");
}

void ForceTest::setStatus(const QString& status) {
    if (status == status_)
        return;
    status_ = status;
    emit changed();
}

} // namespace lcd
