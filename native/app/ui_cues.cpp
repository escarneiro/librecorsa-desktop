#include "app/ui_cues.hpp"

#include "audio/sound_file.hpp"

#include <QFile>
#include <QQuickWindow>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace lcd {

namespace {

/// The most a cue leans to its part's side of the window
constexpr double kMostPan = 0.3;

double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::vector<std::byte> fileOf(const std::string& name) {
    QFile file(QStringLiteral(":/ui-sounds/") + QString::fromStdString(name));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = file.readAll();
    const auto* from = reinterpret_cast<const std::byte*>(bytes.constData());
    return {from, from + bytes.size()};
}

double panOf(const QQuickItem* item) {
    if (item == nullptr || item->window() == nullptr || item->window()->width() <= 0)
        return 0.0;
    const double middle = item->mapToScene(QPointF(item->width() / 2, 0)).x();
    return std::clamp(middle / item->window()->width() * 2.0 - 1.0, -1.0, 1.0) * kMostPan;
}

} // namespace

UiCues& UiCues::instance() {
    static UiCues cues;
    return cues;
}

UiCues::UiCues()
    : player_(std::make_unique<UiSoundPlayer>(fileOf, [](const std::string& problem) {
          std::fprintf(stderr, "The menus stay silent: %s\n", problem.c_str());
      })) {}

bool UiCues::available() const {
    return readsOpus();
}

void UiCues::cue(const QString& name, QQuickItem* from, double value) {
    const auto cue = uiCueNamed(name.toStdString());
    if (!cue) {
        qWarning("No such sound of the menus: %s", qPrintable(name));
        return;
    }
    UiCueGatherer::Candidate candidate{.cue = *cue};
    if (value >= 0.0)
        candidate.value = value;
    add(candidate, from);
}

void UiCues::moved(QQuickItem* to, bool byMouse) {
    add({.cue = UiCue::Move, .hover = byMouse}, to);
}

void UiCues::backPressed(QQuickWindow* window) {
    if (window == nullptr || !listening())
        return;
    QQuickItem* focus = window->activeFocusItem();
    back_ = Back{window, focus, focus != nullptr};
    later();
}

void UiCues::add(const UiCueGatherer::Candidate& candidate, QQuickItem* from) {
    // While it is off too: the switch that turns it on is then heard
    if (!listening())
        return;
    gatherer_.add(candidate);
    from_.push_back({from});
    later();
}

void UiCues::later() {
    // Once the press and all it brings about are done
    if (!std::exchange(waiting_, true))
        QMetaObject::invokeMethod(this, [this] { flush(); }, Qt::QueuedConnection);
}

void UiCues::flush() {
    waiting_ = false;
    if (const auto back = std::exchange(back_, std::nullopt); back && back->window) {
        QQuickItem* now = back->window->activeFocusItem();
        const bool gone = back->hadFocus && (!back->focus || !back->focus->isVisible());
        if (gone || now != back->focus) {
            gatherer_.add({.cue = UiCue::Back});
            from_.push_back({now});
        }
    }
    if (gatherer_.empty())
        return;
    const std::vector<From> from = std::exchange(from_, {});
    const double now = nowMs();
    UiCueGatherer::Result result = gatherer_.take(now);
    if (!on_ || !player_)
        return;
    for (const auto& steal : result.steals)
        player_->steal(steal.cue, steal.within);
    const auto play = [&](UiCue cue, const UiPlay& how) {
        player_->play(cue, how, now);
        count_++;
        last_ = QString::fromLatin1(nameOf(cue).data(), static_cast<qsizetype>(nameOf(cue).size()));
    };
    if (result.played) {
        result.how.pan = panOf(from[*result.played].item);
        play(result.cue, result.how);
    }
    if (result.notify)
        play(UiCue::Notify, *result.notify);
}

void UiCues::follow(const AudioSettings& audio) {
    on_ = audio.uiSound && available();
    if (player_)
        player_->set(on_, uiSoundSetNamed(audio.uiSoundSet).value_or(UiSoundSet::Felt),
                     audio.muted ? 0.0 : audio.volume * audio.uiSoundVolume);
}

void UiCues::update() {
    if (player_)
        player_->update(nowMs());
}

} // namespace lcd
