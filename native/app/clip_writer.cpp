#include "app/clip_writer.hpp"

#include "audio/output.hpp"

#include <QAudioBuffer>
#include <QAudioBufferInput>
#include <QCoreApplication>
#include <QFile>
#include <QMediaCaptureSession>
#include <QMediaFormat>
#include <QMediaRecorder>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoFrameInput>

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>

namespace lcd {

namespace {

constexpr int kChannels = 2;
/// As an AAC encoder takes them
constexpr std::size_t kSoundFrames = 1024;
constexpr std::int64_t kMicroseconds = 1'000'000;

struct Choice {
    QMediaFormat::FileFormat file;
    QMediaFormat::VideoCodec picture;
    QMediaFormat::AudioCodec sound;
    const char* extension;
};
constexpr std::array kChoices{
    Choice{QMediaFormat::MPEG4, QMediaFormat::VideoCodec::H264, QMediaFormat::AudioCodec::AAC, "mp4"},
    Choice{QMediaFormat::WebM, QMediaFormat::VideoCodec::VP9, QMediaFormat::AudioCodec::Opus, "webm"},
    Choice{QMediaFormat::WebM, QMediaFormat::VideoCodec::AV1, QMediaFormat::AudioCodec::Opus, "webm"},
};

QMediaFormat mediaOf(const Choice& choice, bool sound) {
    QMediaFormat media(choice.file);
    media.setVideoCodec(choice.picture);
    if (sound)
        media.setAudioCodec(choice.sound);
    return media;
}

} // namespace

// Destroyed the last first
struct ClipWriter::Machine : QObject {
    ~Machine() override {
        recorder.disconnect();
        session.setRecorder(nullptr);
        if (!unwanted.isEmpty())
            QFile::remove(unwanted);
    }

    /// The file to delete in the end
    QString unwanted;
    QVideoFrameFormat pictureFormat;
    QAudioFormat soundFormat;
    // Those that wait. The last of each is an empty one, which says so
    std::deque<QVideoFrame> waitingPictures;
    std::deque<QAudioBuffer> waitingSounds;
    QVideoFrameInput pictures;
    QAudioBufferInput sounds;
    QMediaRecorder recorder;
    QMediaCaptureSession session;
};

std::optional<ClipWriter::Format> ClipWriter::best() {
    std::optional<Format> silent;
    for (std::size_t i = 0; i < kChoices.size(); i++) {
        const Choice& choice = kChoices[i];
        if (!mediaOf(choice, false).isSupported(QMediaFormat::Encode))
            continue;
        if (mediaOf(choice, true).isSupported(QMediaFormat::Encode))
            return Format{i, choice.extension, true};
        if (!silent)
            silent = Format{i, choice.extension, false};
    }
    return silent;
}

ClipWriter::ClipWriter(const Wish& wish) : wish_(wish), machine_(std::make_unique<Machine>()) {
    machine_->pictureFormat =
        QVideoFrameFormat(QSize(wish.size.width, wish.size.height), QVideoFrameFormat::Format_YUV420P);
    machine_->pictureFormat.setStreamFrameRate(wish.fps);
    machine_->pictureFormat.setColorSpace(QVideoFrameFormat::ColorSpace_BT709);
    machine_->pictureFormat.setColorTransfer(QVideoFrameFormat::ColorTransfer_BT709);
    machine_->pictureFormat.setColorRange(QVideoFrameFormat::ColorRange_Video);
    machine_->soundFormat.setSampleRate(kSampleRate);
    machine_->soundFormat.setChannelCount(kChannels);
    machine_->soundFormat.setSampleFormat(QAudioFormat::Float);
    connect(&machine_->pictures, &QVideoFrameInput::readyToSendVideoFrame, this, &ClipWriter::pumpPictures);
    connect(&machine_->sounds, &QAudioBufferInput::readyToSendAudioBuffer, this, &ClipWriter::pumpSound);
    machine_->session.setVideoFrameInput(&machine_->pictures);
    if (wish.sound)
        machine_->session.setAudioBufferInput(&machine_->sounds);
    machine_->session.setRecorder(&machine_->recorder);

    machine_->recorder.setMediaFormat(mediaOf(kChoices.at(wish.format.choice), wish.sound));
    machine_->recorder.setOutputLocation(QUrl::fromLocalFile(wish.file));
    machine_->recorder.setVideoResolution(QSize(wish.size.width, wish.size.height));
    machine_->recorder.setVideoFrameRate(wish.fps);
    machine_->recorder.setEncodingMode(QMediaRecorder::AverageBitRateEncoding);
    machine_->recorder.setVideoBitRate(wish.bits);
    machine_->recorder.setAudioBitRate(clip::kSoundBits);
    machine_->recorder.setAudioSampleRate(kSampleRate);
    machine_->recorder.setAudioChannelCount(kChannels);
    // Once each input has said that it was all
    machine_->recorder.setAutoStop(true);
    connect(&machine_->recorder, &QMediaRecorder::errorOccurred, this,
            [this](QMediaRecorder::Error, const QString& why) { fail(why); });
    connect(&machine_->recorder, &QMediaRecorder::recorderStateChanged, this,
            [this](QMediaRecorder::RecorderState state) {
                if (state != QMediaRecorder::StoppedState || failed_)
                    return;
                if (!ended_ || !machine_->waitingPictures.empty()) {
                    fail(QStringLiteral("the encoder stopped"));
                    return;
                }
                whole_ = true;
                emit finished();
            });
    machine_->recorder.record();
}

ClipWriter::~ClipWriter() {
    if (whole_)
        return;
    machine_->unwanted = wish_.file;
    QMediaRecorder& recorder = machine_->recorder;
    recorder.disconnect(this);
    machine_->pictures.disconnect(this);
    machine_->sounds.disconnect(this);
    if (recorder.recorderState() == QMediaRecorder::StoppedState)
        return;
    // It goes once the file is closed, or with the program
    Machine* const machine = machine_.release();
    machine->setParent(QCoreApplication::instance());
    connect(
        &recorder, &QMediaRecorder::recorderStateChanged, machine,
        [machine](QMediaRecorder::RecorderState state) {
            if (state == QMediaRecorder::StoppedState)
                machine->deleteLater();
        },
        Qt::QueuedConnection);
    recorder.stop();
}

bool ClipWriter::behind() const {
    constexpr std::size_t kMost = 3;
    return machine_->waitingPictures.size() >= kMost;
}

void ClipWriter::picture(std::span<const std::byte> rgba) {
    if (failed_ || ended_)
        return;
    QVideoFrame frame(machine_->pictureFormat);
    if (!frame.map(QVideoFrame::WriteOnly)) {
        fail(QStringLiteral("no memory for a picture"));
        return;
    }
    const auto plane = [&frame](int i) { return clip::Plane{frame.bits(i), frame.bytesPerLine(i)}; };
    clip::toVideo(rgba, wish_.size, plane(0), plane(1), plane(2));
    frame.unmap();
    frame.setStartTime(picturesMade_ * kMicroseconds / wish_.fps);
    frame.setEndTime(++picturesMade_ * kMicroseconds / wish_.fps);
    machine_->waitingPictures.push_back(std::move(frame));
    pumpPictures();
}

void ClipWriter::sound(std::span<const float> stereo) {
    if (failed_ || ended_ || !wish_.sound)
        return;
    stereo_.insert(stereo_.end(), stereo.begin(), stereo.end());
    giveSound(false);
}

void ClipWriter::giveSound(bool rest) {
    constexpr std::size_t kFloats = kSoundFrames * kChannels;
    std::size_t given = 0;
    while (stereo_.size() - given >= kFloats || (rest && given < stereo_.size())) {
        const std::size_t count = std::min(kFloats, stereo_.size() - given);
        const QByteArray bytes(reinterpret_cast<const char*>(stereo_.data() + given),
                               static_cast<qsizetype>(count * sizeof(float)));
        machine_->waitingSounds.emplace_back(bytes, machine_->soundFormat,
                                             soundMade_ * kMicroseconds / kSampleRate);
        soundMade_ += static_cast<std::int64_t>(count / kChannels);
        given += count;
    }
    stereo_.erase(stereo_.begin(), stereo_.begin() + static_cast<std::ptrdiff_t>(given));
    pumpSound();
}

void ClipWriter::end() {
    if (failed_ || ended_)
        return;
    if (wish_.sound)
        giveSound(true);
    ended_ = true;
    machine_->waitingPictures.emplace_back();
    if (wish_.sound)
        machine_->waitingSounds.emplace_back();
    pumpPictures();
    pumpSound();
}

void ClipWriter::pumpPictures() {
    while (!failed_ && !machine_->waitingPictures.empty() &&
           machine_->pictures.sendVideoFrame(machine_->waitingPictures.front()))
        machine_->waitingPictures.pop_front();
}

void ClipWriter::pumpSound() {
    while (!failed_ && !machine_->waitingSounds.empty() &&
           machine_->sounds.sendAudioBuffer(machine_->waitingSounds.front()))
        machine_->waitingSounds.pop_front();
}

void ClipWriter::fail(const QString& why) {
    if (failed_ || whole_)
        return;
    failed_ = true;
    machine_->waitingPictures.clear();
    machine_->waitingSounds.clear();
    emit failed(why);
}

} // namespace lcd
