#include "app/sound_test.hpp"

#include <exception>

namespace lcd {

void SoundTest::setPlaying(bool playing) {
    if (playing == playing_)
        return;
    if (playing && !output_) {
        try {
            output_.emplace(tone_);
        } catch (const std::exception& e) {
            setStatus(QString::fromUtf8(e.what()));
            return;
        }
    }
    // Stays open once it is: closing would cut off the fading out
    tone_.setPlaying(playing);
    playing_ = playing;
    update();
    emit changed();
}

void SoundTest::update() {
    if (output_)
        setStatus(QString("Gaps in the sound: %1").arg(gaps()));
}

void SoundTest::setStatus(const QString& status) {
    if (status == status_)
        return;
    status_ = status;
    emit changed();
}

} // namespace lcd
