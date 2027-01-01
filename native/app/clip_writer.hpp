#pragma once

#include "core/clip_plan.hpp"

#include <QObject>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// Writes a video file from pictures and sound as they come, each at its own time by its number, however long
/// it took to make. Through Qt Multimedia, whose encoders are FFmpeg's; a build without it writes none
class ClipWriter : public QObject {
    Q_OBJECT

public:
    struct Format {
        /// Among those that are tried
        std::size_t choice = 0;
        /// Without the dot
        QString extension;
        /// It can have sound
        bool sound = false;
    };
    /// The best this computer writes: H.264 with AAC in an MP4, which plays everywhere, else VP9 or AV1 with
    /// Opus in a WebM. None if it writes no video. Slow the first time
    static std::optional<Format> best();

    struct Wish {
        QString file;
        Format format;
        clip::Size size;
        int fps = clip::kFps;
        /// For the pictures, a second
        int bits = 0;
        bool sound = true;
    };
    /// Starts at once
    explicit ClipWriter(const Wish& wish);
    /// What isn't finished is deleted
    ~ClipWriter() override;

    /// So many pictures wait for the encoder that no more should be drawn
    bool behind() const;
    /// @param rgba as `PictureTaker::Give`
    void picture(std::span<const std::byte> rgba);
    /// left, right, left, right at kSampleRate
    void sound(std::span<const float> stereo);
    /// That was all of it: `finished` comes once the file is whole
    void end();

    const QString& file() const { return wish_.file; }

signals:
    void finished();
    void failed(const QString& why);

private:
    void giveSound(bool rest);
    void pumpPictures();
    void pumpSound();
    void fail(const QString& why);

    Wish wish_;
    /// Outlasts this for a moment where it is given up: the file is still open then
    struct Machine;
    std::unique_ptr<Machine> machine_;
    std::vector<float> stereo_;
    std::int64_t picturesMade_ = 0;
    std::int64_t soundMade_ = 0;
    bool ended_ = false;
    bool whole_ = false;
    bool failed_ = false;
};

} // namespace lcd
