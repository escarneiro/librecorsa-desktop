#pragma once

#include "app/input_status.hpp"
#include "content/bindings.hpp"
#include "input/force_feedback.hpp"

#include <QElapsedTimer>
#include <QObject>

#include <memory>
#include <optional>

namespace lcd {

/// The force feedback test, for the interface to start: after a moment to let go, the wheel pulls gently
/// right, then left. The wheel is left alone until it is first asked for, and again after it.
class ForceTest : public QObject {
    Q_OBJECT
    /// Whether there is a wheel to try
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    /// What it is doing, or how it ended; empty before the first
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    /// @param input has to outlive this
    explicit ForceTest(const InputStatus& input) : input_(input) {}

    bool available() const { return available_; }
    bool running() const { return feedback_ != nullptr; }
    QString status() const { return status_; }

    /// @param invert the other way round, as the player's force is with `wheel.ffbInvert` (the web's test(invert))
    Q_INVOKABLE void start(bool invert = false);
    /// Lets go at once. Does nothing when it isn't running.
    void stop(const QString& why);
    /// Once a frame, after the input's
    /// @param axes the player's own, for the wheel that is driven with
    void update(const WheelAxes& axes);

signals:
    void changed();

private:
    void setStatus(const QString& status);

    const InputDevice* device(std::uint32_t id) const;

    const InputStatus& input_;
    /// The wheel there is to try, as of the last update()
    std::optional<std::uint32_t> wheel_;
    WheelAxes axes_;
    std::unique_ptr<ForceFeedback> feedback_;
    std::uint32_t deviceId_ = 0;
    QElapsedTimer time_;
    QElapsedTimer sinceUpdate_;
    /// Where the rim was, once it has said so
    std::optional<double> startSteer_;
    std::vector<bool> startButtons_;
    bool available_ = false;
    bool invert_ = false;
    QString status_;
};

} // namespace lcd
