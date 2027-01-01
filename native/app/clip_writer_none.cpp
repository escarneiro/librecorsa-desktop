#include "app/clip_writer.hpp"

// In place of clip_writer.cpp where Qt Multimedia is missing: no video can be written, and the replay offers
// none

namespace lcd {

struct ClipWriter::Machine {};

std::optional<ClipWriter::Format> ClipWriter::best() {
    return std::nullopt;
}

ClipWriter::ClipWriter(const Wish& wish) : wish_(wish) {
    fail(QStringLiteral("built without Qt Multimedia"));
}

ClipWriter::~ClipWriter() = default;

bool ClipWriter::behind() const {
    return false;
}

void ClipWriter::picture(std::span<const std::byte>) {}

void ClipWriter::sound(std::span<const float>) {}

void ClipWriter::end() {}

void ClipWriter::giveSound(bool) {}

void ClipWriter::pumpPictures() {}

void ClipWriter::pumpSound() {}

void ClipWriter::fail(const QString& why) {
    failed_ = true;
    emit failed(why);
}

} // namespace lcd
