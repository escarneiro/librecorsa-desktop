#include "app/clip_model.hpp"

#include "audio/output.hpp"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace lcd {

static_assert(kSampleRate % clip::kFps == 0, "each picture has as much sound");

ClipModel::~ClipModel() = default;

void ClipModel::useSound(std::shared_ptr<const CarSoundFiles> files, CarSoundSource source) {
    soundFiles_ = std::move(files);
    soundSource_ = source;
    emit offered();
}

void ClipModel::open(Rerun& rerun, std::string circuit) {
    rerun_ = &rerun;
    circuit_ = std::move(circuit);
    if (!std::exchange(asked_, true))
        format_ = ClipWriter::best();
    go(Stage::Setup);
    emit offered();
}

void ClipModel::close() {
    if (busy()) {
        writer_.reset();
        trial_.reset();
        sound_.reset();
        go(Stage::Stopped);
    }
    rerun_ = nullptr;
}

QString ClipModel::place() const {
    if (!ownFolder_.isEmpty())
        return ownFolder_;
    const QString videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    return videos.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : videos;
}

void ClipModel::prepare() {
    if (!rerun_ || busy())
        return;
    rerun_->player.stop();
    end_ = rerun_->player.time();
    size_ = clip::sizeOf(shown_);
    go(Stage::Setup);
    emit offered();
}

QVariantList ClipModel::lengths() const {
    QVariantList out;
    if (!rerun_ || size_.height == 0)
        return out;
    // The folder may not be there yet: its disk is asked for by the nearest one that is
    QDir folder(place());
    while (!folder.exists() && folder.cdUp()) {
    }
    const double room = static_cast<double>(QStorageInfo(folder).bytesAvailable());
    const int most = clip::longest(clip::pictureBits(size_, clip::kFps), withSound_ && canSound(), room);
    for (const clip::Length& length : clip::lengths(end_ - rerun_->player.start(), most))
        out.append(QVariantMap{{"seconds", length.seconds}, {"whole", length.whole}});
    return out;
}

double ClipModel::bytes(double seconds) const {
    return clip::bytes(clip::pictureBits(size_, clip::kFps), withSound_ && canSound(), seconds);
}

std::unique_ptr<ClipWriter> ClipModel::writer(const ClipWriter::Wish& wish, std::function<void()> done) {
    auto out = std::make_unique<ClipWriter>(wish);
    // Later, as it is the writer that says so, and it goes then
    connect(
        out.get(), &ClipWriter::failed, this,
        [this](const QString& why) {
            qWarning("The clip couldn't be written: %s", qPrintable(why));
            finish(Stage::Failed);
        },
        Qt::QueuedConnection);
    connect(out.get(), &ClipWriter::finished, this, std::move(done), Qt::QueuedConnection);
    return out;
}

void ClipModel::tryRate(int seconds) {
    using Trial = clip::RateTrial;
    trial_ = std::make_unique<QTemporaryDir>();
    const QString file = trial_->filePath(QStringLiteral("trial.mp4"));
    writer_ =
        writer({.file = file, .format = *format_, .size = Trial::kSize, .bits = Trial::kBits, .sound = false},
               [this, file, seconds] {
                   rateShare_ = Trial::share(static_cast<double>(QFileInfo(file).size()), clip::kFps);
                   writer_.reset();
                   trial_.reset();
                   go(Stage::Setup);
                   begin(seconds);
               });
    left_ = -1.0;
    taken_ = 0;
    go(Stage::Trying);
    for (int i = 0; i < Trial::kPictures; i++)
        writer_->picture(clip::noise(Trial::kSize, static_cast<std::uint32_t>(i)));
    writer_->end();
}

void ClipModel::begin(int seconds) {
    if (!rerun_ || !format_ || busy())
        return;
    if (!rateShare_ && format_->extension == QLatin1String("mp4")) {
        tryRate(seconds);
        return;
    }
    ReplayPlayer& player = rerun_->player;
    const double start = std::max(player.start(), end_ - seconds);
    const double from = std::max(player.start(), start - clip::kBefore);
    before_ = static_cast<int>(std::lround((start - from) * clip::kFps));
    wantedPictures_ = clip::pictures(start, end_, clip::kFps);
    drawn_ = taken_ = 0;
    left_ = -1.0;
    const bool heard = withSound_ && canSound();
    const QString folder = place();
    QDir().mkpath(folder);
    const QString when = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmm"));
    const auto named = [&](int again) {
        const QString stamp = again < 2 ? when : when + '-' + QString::number(again);
        return folder + '/' +
               QString::fromStdString(
                   clip::fileName(circuit_, stamp.toStdString(), format_->extension.toStdString()));
    };
    int again = 1;
    while (QFileInfo::exists(named(again)))
        again++;
    file_ = named(again);
    try {
        sound_ =
            heard ? std::make_unique<ClipSound>(*soundFiles_, soundSource_, std::random_device{}()) : nullptr;
    } catch (const std::exception& e) {
        qWarning("The clip has no sound: %s", e.what());
        finish(Stage::Failed);
        return;
    }
    const int bits = clip::pictureBits(size_, clip::kFps);
    writer_ = writer({.file = file_,
                      .format = *format_,
                      .size = size_,
                      .bits = static_cast<int>(std::lround(bits * rateShare_.value_or(1.0))),
                      .sound = heard},
                     [this] {
                         fileSize_ = static_cast<double>(QFileInfo(file_).size());
                         finish(fileSize_ > 0.0 ? Stage::Ready : Stage::Failed);
                     });
    rerun_->leaveHighlights();
    saved_ = {end_, player.speed()};
    player.playFrom(from);
    began_ = Clock::now();
    go(Stage::Recording);
    emit cut();
}

std::optional<clip::Size> ClipModel::wanted() const {
    return running() && drawn_ >= before_ && drawn_ < total() ? std::optional(size_) : std::nullopt;
}

void ClipModel::wasDrawn(const CarSoundInputs& car) {
    if (!running())
        return;
    if (sound_) {
        constexpr std::size_t kFloats = 2 * std::size_t{kSampleRate / clip::kFps};
        stereo_.resize(kFloats);
        sound_->set(car);
        sound_->render(stereo_);
        if (drawn_ >= before_)
            writer_->sound(stereo_);
    }
    drawn_++;
    if (drawn_ == before_)
        began_ = Clock::now();
}

void ClipModel::wasLost() {
    if (running() && rerun_)
        rerun_->player.advance(-step());
}

void ClipModel::take(std::span<const std::byte> rgba) {
    if (!running() || taken_ >= wantedPictures_)
        return;
    writer_->picture(rgba);
    taken_++;
    if (taken_ >= clip::kFps) {
        const double took = std::chrono::duration<double>(Clock::now() - began_).count();
        left_ = took / taken_ * (wantedPictures_ - taken_);
    }
    if (taken_ < wantedPictures_) {
        // Often enough for a bar
        if (taken_ % 6 == 0)
            emit changed();
        return;
    }
    writer_->end();
    putBack();
    go(Stage::Finishing);
}

void ClipModel::putBack() {
    sound_.reset();
    if (rerun_) {
        rerun_->player.setSpeed(saved_.speed);
        rerun_->player.seek(saved_.time);
        rerun_->player.stop();
    }
    emit cut();
}

void ClipModel::cancel() {
    if (running())
        putBack();
    writer_.reset();
    trial_.reset();
    go(Stage::Setup);
}

void ClipModel::finish(Stage stage) {
    if (running())
        putBack();
    writer_.reset();
    trial_.reset();
    sound_.reset();
    go(stage);
}

void ClipModel::go(Stage stage) {
    stage_ = stage;
    emit changed();
}

QString ClipModel::stage() const {
    constexpr std::array kNames{"setup", "recording", "recording", "finishing", "ready", "stopped", "failed"};
    return kNames[static_cast<std::size_t>(stage_)];
}

double ClipModel::progress() const {
    if (stage_ == Stage::Trying)
        return 0.0;
    return running() ? static_cast<double>(taken_) / std::max(1, wantedPictures_) : 1.0;
}

QString ClipModel::file() const {
    return QFileInfo(file_).fileName();
}

QString ClipModel::folder() const {
    return QDir::toNativeSeparators(QFileInfo(file_).absolutePath());
}

void ClipModel::openFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file_).absolutePath()));
}

} // namespace lcd
