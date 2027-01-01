#pragma once

#include "app/clip_writer.hpp"
#include "app/rerun.hpp"
#include "audio/clip_sound.hpp"

#include <QObject>
#include <QTemporaryDir>
#include <QVariantList>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

/// A stretch of the open replay as a video file (the web's ClipExport.tsx and `recordClip`): what its dialog
/// shows, and how the replay goes on picture by picture meanwhile. In one pass, as the sound is worked out
/// beside each picture; the web plays the stretch once more for it
class ClipModel : public QObject {
    Q_OBJECT
    /// The computer can write a video
    Q_PROPERTY(bool available READ available NOTIFY offered)
    /// The dialog is there, and has the keys
    Q_PROPERTY(bool open MEMBER open_ NOTIFY openChanged)
    /// {seconds, whole}, each up to the moment shown as the dialog opened
    Q_PROPERTY(QVariantList lengths READ lengths NOTIFY offered)
    Q_PROPERTY(bool canSound READ canSound NOTIFY offered)
    Q_PROPERTY(bool sound MEMBER withSound_ NOTIFY offered)
    Q_PROPERTY(int height READ height NOTIFY offered)
    Q_PROPERTY(int fps READ fps CONSTANT)
    Q_PROPERTY(QString container READ container NOTIFY offered)
    /// "setup", "recording", "finishing", "ready", "stopped" or "failed"
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    /// 0 to 1
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    /// About how long it still takes (s), -1 while nobody knows
    Q_PROPERTY(double left READ left NOTIFY changed)
    /// The finished file, its folder, and its size (bytes)
    Q_PROPERTY(QString file READ file NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    Q_PROPERTY(double size READ size NOTIFY changed)

public:
    ClipModel() = default;
    ~ClipModel() override;

    /// What the cars are heard with, as CarSoundPlayer takes it; none without sound
    void useSound(std::vector<ModelSound> sounds);
    /// Which of them the watched car has
    void hearAs(std::size_t sound) { heardAs_ = sound; }
    /// Where the files go, in place of the player's folder for videos
    void useFolder(const QString& folder) { ownFolder_ = folder; }
    /// @param rerun has to last until `close`
    void open(Rerun& rerun, std::string circuit);
    /// The replay goes: what is being written goes too
    void close();

    bool available() const { return format_.has_value(); }
    /// The dialog has the keys
    bool opened() const { return open_; }
    QVariantList lengths() const;
    bool canSound() const { return format_ && format_->sound && !sounds_.empty(); }
    int height() const { return size_.height; }
    int fps() const { return clip::kFps; }
    QString container() const { return format_ ? format_->extension.toUpper() : QString(); }
    QString stage() const;
    double progress() const;
    double left() const { return left_; }
    QString file() const;
    QString folder() const;
    double size() const { return fileSize_; }

    /// The dialog opens on what is shown now
    Q_INVOKABLE void prepare();
    /// About how large the file will be (bytes)
    Q_INVOKABLE double bytes(double seconds) const;
    Q_INVOKABLE void begin(int seconds);
    /// Nothing is left of it. Also puts a finished one aside, which stays on the disk
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openFolder();

    /// The window's picture is so high (pixels)
    void setShown(int height) { shown_ = height; }
    /// Pictures are being drawn for it, and nothing else moves the replay
    bool running() const { return stage_ == Stage::Recording; }
    bool busy() const { return running() || stage_ == Stage::Trying || stage_ == Stage::Finishing; }
    /// None is to be drawn now, as the encoder is behind
    bool waits() const { return running() && (drawn_ >= total() || (writer_ && writer_->behind())); }
    /// How far the replay goes on for the next one (s)
    double step() const { return drawn_ == 0 ? 0.0 : 1.0 / clip::kFps; }
    /// The next one is to be kept, this large
    std::optional<clip::Size> wanted() const;
    /// It was drawn, with the car and the others like this
    void wasDrawn(const CarSoundInputs& car, const HeardCars& others);
    /// It wasn't, though the replay went on for it
    void wasLost();
    /// All are drawn, and some may still be on the card
    bool drawnAll() const { return running() && drawn_ >= total(); }
    /// Each kept one, in their order. After the last the file is finished
    void take(std::span<const std::byte> rgba);

signals:
    void offered();
    void openChanged();
    void changed();
    /// The replay is elsewhere than it would have been
    void cut();

private:
    enum class Stage : std::uint8_t { Setup, Trying, Recording, Finishing, Ready, Stopped, Failed };
    using Clock = std::chrono::steady_clock;

    int total() const { return before_ + wantedPictures_; }
    void tryRate(int seconds);
    /// @param done once the file is whole
    std::unique_ptr<ClipWriter> writer(const ClipWriter::Wish& wish, std::function<void()> done);
    void go(Stage stage);
    void finish(Stage stage);
    void putBack();
    QString place() const;

    std::vector<ModelSound> sounds_;
    std::size_t heardAs_ = 0;
    QString ownFolder_;
    std::string circuit_;
    std::optional<ClipWriter::Format> format_;
    bool asked_ = false;
    Rerun* rerun_ = nullptr;
    bool open_ = false;
    bool withSound_ = true;
    int shown_ = clip::kHeight;
    clip::Size size_{};
    /// Where the clip ends (s, as the player's)
    double end_ = 0.0;

    Stage stage_ = Stage::Setup;
    std::unique_ptr<ClipWriter> writer_;
    /// See clip::RateTrial. Known from the first clip on
    std::optional<double> rateShare_;
    std::unique_ptr<QTemporaryDir> trial_;
    std::unique_ptr<ClipSound> sound_;
    std::vector<float> stereo_;
    struct Player {
        double time = 0.0;
        double speed = 1.0;
    };
    Player saved_;
    /// Pictures before the clip, which aren't kept, and in it
    int before_ = 0;
    int wantedPictures_ = 0;
    int drawn_ = 0;
    int taken_ = 0;
    Clock::time_point began_;
    double left_ = -1.0;
    QString file_;
    double fileSize_ = 0.0;
};

} // namespace lcd
