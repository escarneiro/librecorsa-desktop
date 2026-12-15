#include "app/frame_timings.hpp"
#include "app/render_window.hpp"
#include "app/self_test.hpp"
#include "core/strict_fp.hpp"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QVulkanInstance>

#include <clocale>
#include <cstdio>
#include <optional>

namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

int fail(const QString& why) {
    std::fprintf(stderr, "%s\n", qPrintable(why));
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    // Qt has taken the system's locale, where C functions may write and expect "0,5". Our files and output
    // have "0.5".
    std::setlocale(LC_NUMERIC, "C");
    QGuiApplication::setApplicationName("librecorsa-desktop");
    QGuiApplication::setApplicationVersion(LCD_VERSION);

    QCommandLineParser options;
    const QCommandLineOption validate(
        "validate", "Check our use of Vulkan while running (slow; needs its validation layer).");
    const QCommandLineOption selfTest("self-test",
                                      "Resize and reopen the window, with --validate, then exit.");
    const QCommandLineOption timings("timings",
                                     "Print the frame rate and the graphics card's time every second.");
    options.addOptions({validate, selfTest, timings});
    options.addHelpOption();
    options.addVersionOption();
    options.process(app);

    if (const char* problem = lcd::strictFpProblem())
        return fail(QString("This build's arithmetic is wrong for the physics: ") + problem);

    // Outlives the window, whose surface belongs to it
    QVulkanInstance instance;
    instance.setApiVersion(
        QVersionNumber(VK_API_VERSION_MAJOR(lcd::kVulkanVersion), VK_API_VERSION_MINOR(lcd::kVulkanVersion)));
    int validationMessages = 0;
    if (options.isSet(validate) || options.isSet(selfTest)) {
        if (!instance.supportedLayers().contains(kValidationLayer))
            return fail(QString("%1 is not installed").arg(kValidationLayer));
        // Its checks of what waits for what are off by default, and drivers hide those mistakes
        qputenv("VK_LAYER_VALIDATE_SYNC", "1");
        instance.setLayers({kValidationLayer});
        instance.installDebugOutputFilter([&](QVulkanInstance::DebugMessageSeverityFlags severity,
                                              QVulkanInstance::DebugMessageTypeFlags type, const void* data) {
            const bool ours =
                type & (QVulkanInstance::ValidationMessage | QVulkanInstance::PerformanceMessage);
            const bool serious =
                severity & (QVulkanInstance::WarningSeverity | QVulkanInstance::ErrorSeverity);
            if (ours && serious) {
                validationMessages++;
                std::fprintf(stderr, "Vulkan: %s\n",
                             static_cast<const VkDebugUtilsMessengerCallbackDataEXT*>(data)->pMessage);
            }
            // Handled: Qt would print it again, and everything else the loader says
            return true;
        });
    }
    if (!instance.create())
        return fail(QString("No Vulkan here (error %1)").arg(instance.errorCode()));

    lcd::RenderWindow window(instance);
    window.setTitle("librecorsa-desktop");
    window.resize(1280, 720);
    window.onError = [](const QString& why) {
        fail(why);
        QGuiApplication::exit(1);
    };
    lcd::FrameTimings second;
    if (options.isSet(timings))
        window.onFrame = [&] {
            second.add(window.renderer()->gpuMilliseconds());
            if (second.seconds() >= 1.0) {
                second.print();
                second = {};
            }
        };
    // Prints its own timings at the end
    std::optional<lcd::SelfTest> test;
    if (options.isSet(selfTest))
        test.emplace(window, validationMessages);
    window.show();
    return QGuiApplication::exec();
}
