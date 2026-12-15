#include "app/self_test.hpp"

#include <QGuiApplication>

#include <array>
#include <cstdio>

namespace lcd {

namespace {

constexpr int kFramesPerSize = 12;
constexpr int kDeadlineMs = 30'000;
constexpr std::array<QSize, 6> kSizes{QSize(960, 540), QSize(640, 360), QSize(1100, 700),
                                      QSize(333, 777), QSize(1, 1),     QSize(1280, 720)};

} // namespace

SelfTest::SelfTest(RenderWindow& window, const int& validationMessages)
    : window_(window), validationMessages_(validationMessages) {
    window_.onFrame = [this] { frameShown(); };
    QObject::connect(&deadline_, &QTimer::timeout, &window_, [this] { finish("took too long"); });
    deadline_.setSingleShot(true);
    deadline_.start(kDeadlineMs);
}

void SelfTest::frameShown() {
    const VkExtent2D drawn = window_.renderer()->extent();
    timings_.add(window_.renderer()->gpuMilliseconds());
    sizes_.emplace(drawn.width, drawn.height);
    // A new size on every frame for a while, as when a person drags the window's edge, then each size for a
    // moment
    constexpr int dragFrames = 60;
    constexpr int sizesEnd = dragFrames + kFramesPerSize * static_cast<int>(kSizes.size());
    const int n = frames_++;
    if (n < dragFrames) {
        window_.resize(700 + 5 * n, 400 + 3 * n);
    } else if (n < sizesEnd) {
        if ((n - dragFrames) % kFramesPerSize == 0)
            window_.resize(kSizes[static_cast<std::size_t>((n - dragFrames) / kFramesPerSize)]);
    } else if (n == sizesEnd) {
        // Takes the surface away. Later, as this runs inside the drawing of a frame.
        QTimer::singleShot(0, &window_, [this] {
            window_.destroy();
            window_.show();
        });
    } else if (n == sizesEnd + kFramesPerSize) {
        finish(nullptr);
    }
}

void SelfTest::finish(const char* problem) {
    window_.onFrame = nullptr;
    deadline_.stop();
    // A window manager may refuse some sizes, so not all of them are asked for
    if (problem == nullptr && sizes_.size() < 10)
        problem = "the window hardly changed size";
    if (problem == nullptr && validationMessages_ > 0)
        problem = "Vulkan's validation complained";
    if (problem == nullptr && timings_.measured() == 0)
        problem = "the graphics card gave no timings";
    const std::string card = window_.renderer() != nullptr ? window_.renderer()->device().name() : "no card";
    std::printf("%s on %s, %s: %d frames, %zu sizes, %d validation messages%s%s\n",
                problem == nullptr ? "PASS" : "FAIL", qPrintable(QGuiApplication::platformName()),
                card.c_str(), frames_, sizes_.size(), validationMessages_, problem == nullptr ? "" : ": ",
                problem == nullptr ? "" : problem);
    timings_.print();
    QGuiApplication::exit(problem == nullptr ? 0 : 1);
}

} // namespace lcd
