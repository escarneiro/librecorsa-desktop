#pragma once

#include "audio/tone.hpp"

#include <QObject>

#include <optional>

namespace lcd {

/// The test tone, for the interface to switch on and off. Nothing is opened before it is first asked for.
class SoundTest : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY changed)
    /// What there is to say about it, or empty
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    bool playing() const { return playing_; }
    void setPlaying(bool playing);
    QString status() const { return status_; }
    int gaps() const { return output_ ? output_->gaps() : 0; }

    /// Once a frame: looks for new gaps
    void update();

signals:
    void changed();

private:
    void setStatus(const QString& status);

    Tone tone_;
    std::optional<AudioOutput> output_;
    bool playing_ = false;
    QString status_;
};

} // namespace lcd
