#include "app/content_paths.hpp"
#include "app/frame_timings.hpp"
#include "app/render_window.hpp"
#include "app/self_test.hpp"
#include "app/title_content.hpp"
#include "audio/car_sound_files.hpp"
#include "content/body_floor.hpp"
#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "core/strict_fp.hpp"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QVulkanInstance>

#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";
/// Qt 6.12 makes its textures so, and drivers don't mind. Nothing of ours uses the layout this is about.
constexpr const char* kQtsOwnMistake = "VUID-VkImageCreateInfo-initialLayout-12478";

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
    // Wayland matches the window to its desktop entry, and so to its name and icon, by this
    QGuiApplication::setDesktopFileName(LCD_APP_ID);

    // The interface is drawn with our Vulkan device
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);

    QCommandLineParser options;
    const QCommandLineOption validate(
        "validate", "Check our use of Vulkan while running (slow; needs its validation layer).");
    const QCommandLineOption selfTest("self-test",
                                      "Resize and reopen the window, with --validate, then exit.");
    const QCommandLineOption timings("timings",
                                     "Print the frame rate and the graphics card's time every second.");
    const QCommandLineOption tone("tone", "Play a quiet test tone from the start.");
    const QCommandLineOption carFile("car", "The model to show: a GLB file.", "file",
                                     lcd::builtInFile(LCD_DEFAULT_CAR));
    const QCommandLineOption trackFile("track", "The circuit to show: a track_data.json file.", "file",
                                       lcd::builtInFile(LCD_DEFAULT_TRACK));
    const QCommandLineOption at("at", "With --view: look at the road this many metres round the lap instead.",
                                "metres");
    const QCommandLineOption view(
        "view",
        "For pictures: look at the car from here and hide the panel. Two angles in radians "
        "and metres away, such as 0.65,0.2,8.",
        "yaw,pitch,distance");
    const QCommandLineOption recording("recording", "The drive to play: a trace of a lap.", "file",
                                       lcd::builtInRecording());
    const QCommandLineOption drive("drive",
                                   "For pictures: the recorded drive from here (chase, cockpit or around), "
                                   "this many seconds in, such as chase,30.",
                                   "view,seconds");
    const QCommandLineOption autopilot("autopilot", "Let the autopilot drive from the start.");
    const QCommandLineOption player("player",
                                    "Drive the car yourself from the start, with the keys or a gamepad.");
    const QCommandLineOption feedback("ffb",
                                      "Turn the wheel's force feedback on from the start, for this run.");
    const QCommandLineOption settingsFile("settings",
                                          "The file the settings are kept in, instead of settings.json in "
                                          "the system's config folder; empty for "
                                          "none. Pictures and the self-test keep none.",
                                          "file");
    const QCommandLineOption kit(
        "kit",
        "Show the interface's parts, as the web's /kit page does, instead of the game: all of "
        "them, or one group alone (type-roles, buttons, setting-rows, choices, tabs-and-lists, text-fields, "
        "surfaces, badges, prompts, a-settings-screen, over-scene).",
        "group");
    const QCommandLineOption fullscreen("fullscreen",
                                        "Start fullscreen this time, whatever the settings keep (F11 or Alt+Enter "
                                        "switch, and that is kept).");
    const QCommandLineOption windowed("windowed", "Start in a window this time, whatever the settings keep.");
    const QCommandLineOption dev("dev",
                                 "Start at the test panel (the scene's own controls, devices, sound and force tests) "
                                 "instead of the title screen.");
    options.addOptions({validate, selfTest, timings, tone, carFile, trackFile, view, at, recording, drive,
                        autopilot, player, feedback, settingsFile, kit, fullscreen, windowed, dev});
    options.addHelpOption();
    options.addVersionOption();
    options.process(app);

    if (options.isSet(fullscreen) && options.isSet(windowed))
        return fail("--fullscreen and --windowed: one or the other");
    if (const char* problem = lcd::strictFpProblem())
        return fail(QString("This build's arithmetic is wrong for the physics: ") + problem);

    std::vector<double> from;
    for (const QString& number : options.value(view).split(',', Qt::SkipEmptyParts)) {
        bool good = false;
        from.push_back(number.toDouble(&good));
        if (!good || !std::isfinite(from.back()))
            from.assign(4, 0.0); // Not three
    }
    if (options.isSet(view) && from.size() != 3)
        return fail("--view takes three numbers, such as 0.65,0.2,8");

    std::optional<double> metres;
    if (options.isSet(at)) {
        bool good = false;
        metres = options.value(at).toDouble(&good);
        if (!good || !std::isfinite(*metres) || !options.isSet(view))
            return fail("--at takes a number of metres, and needs --view");
    }

    const QStringList moment = options.value(drive).split(',');
    const QStringList seats{"chase", "cockpit", "around"}; // As SceneControls::Seat
    bool momentIsGood = moment.size() == 2 && seats.contains(moment[0]);
    const double seconds = momentIsGood ? moment[1].toDouble(&momentIsGood) : 0.0;
    if (options.isSet(drive) && !(momentIsGood && std::isfinite(seconds) && !options.isSet(view)))
        return fail("--drive takes a view and a number, such as chase,30, and no --view");

    lcd::Model car;
    double bodyDrop = 0.0;
    std::optional<lcd::CarData> carData;
    std::optional<lcd::ModSound> modSound;
    std::optional<lcd::ModCar> modCar;
    std::optional<lcd::Track> track;
    try {
        track.emplace(lcd::loadTrack(options.value(trackFile).toStdString()));
        const std::filesystem::path model = options.value(carFile).toStdString();
        car = lcd::loadModel(model);
        // A model on its own is shown as it is
        carData = lcd::carOfModel(model);
        modSound = lcd::modSoundOf(model);
        modCar = lcd::modCarOf(model);
        if (carData)
            bodyDrop = lcd::floorGap(car, *carData).value_or(0.0);
    } catch (const std::exception& e) {
        return fail(QString::fromUtf8(e.what()));
    }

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
            const auto* message = static_cast<const VkDebugUtilsMessengerCallbackDataEXT*>(data);
            const bool known = message->pMessageIdName != nullptr &&
                               std::strcmp(message->pMessageIdName, kQtsOwnMistake) == 0;
            if (ours && serious && !known) {
                validationMessages++;
                std::fprintf(stderr, "Vulkan: %s\n", message->pMessage);
            }
            // Handled: Qt would print it again, and everything else the loader says
            return true;
        });
    }
    if (!instance.create())
        return fail(QString("No Vulkan here (error %1)").arg(instance.errorCode()));

    // The player's settings, unless only pictures are taken or the program tests itself
    QString settingsPath;
    if (!options.isSet(selfTest) && !options.isSet(view) && !options.isSet(drive))
        settingsPath = options.isSet(settingsFile)
                           ? options.value(settingsFile)
                           : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/settings.json";
    // None kept yet: the title screen offers the quick setup, as the web's first visit does
    const bool firstRun = settingsPath.isEmpty() || !QFileInfo::exists(settingsPath);

    int exitCode = 0;
    {
        lcd::RenderWindow window(instance, std::move(car), bodyDrop, std::move(*track),
                                 options.value(recording).toStdString(), std::move(carData));
        window.setTitle("LibreCorsa Desktop");
        window.setPage(QUrl(QStringLiteral("qrc:/qml/Main.qml")),
                       {{QStringLiteral("content"),
                         lcd::titleContent(window.scene().track(), options.value(trackFile).toStdString(),
                                           options.value(carFile).toStdString(), modCar)},
                        // The self-test goes on to the test panel after the title screen
                        {QStringLiteral("dev"), options.isSet(dev) || options.isSet(selfTest)},
                        {QStringLiteral("firstRun"), firstRun}});
        // The test panel instead of the title screen
        if (options.isSet(dev))
            window.scene().setTitle(false);
        if (options.isSet(kit)) {
            const QString group = options.value(kit);
            if (!QStringList{"all", "type-roles", "buttons", "setting-rows", "choices", "tabs-and-lists",
                             "text-fields", "surfaces", "badges", "prompts", "a-settings-screen", "over-scene"}.contains(group))
                return fail("--kit takes all, type-roles, buttons, setting-rows, choices, tabs-and-lists, text-fields, "
                            "surfaces, badges, prompts, a-settings-screen or over-scene");
            window.setPage(QUrl(QStringLiteral("qrc:/qml/Kit.qml")),
                           {{QStringLiteral("only"), group == "all" ? QString() : group}});
        }
        if (carData) {
            // The car's own bank, as the web plays it; without one, or with one that can't be read here, the
            // engine loops built into the program
            lcd::CarSoundSource source{.limiterRpm = carData->gearbox.limiter,
                                       .physicsLimiterRpm = std::nullopt};
            std::shared_ptr<const lcd::CarSoundFiles> files;
            if (modSound) {
                try {
                    files = std::make_shared<lcd::CarSoundFiles>(lcd::bankFiles(modSound->folder));
                    source = {.limiterRpm = modSound->limiterRpm,
                              .physicsLimiterRpm = carData->gearbox.limiter};
                    for (const std::string& note : files->bank->notes)
                        std::fprintf(stderr, "Sound bank: %s\n", note.c_str());
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "%s\nThe built-in engine sound plays instead.\n", e.what());
                }
            }
            if (!files)
                files = std::make_shared<lcd::CarSoundFiles>(lcd::bundledLoops());
            window.scene().setCarSound(std::move(files), source);
        }
        window.resize(1280, 720);
        window.onError = [](const QString& why) {
            fail(why);
            QGuiApplication::exit(1);
        };
        lcd::FrameTimings second;
        window.onFrame = [&] {
            second.add(window.renderer()->gpuMilliseconds());
            if (second.seconds() < 1.0)
                return;
            window.scene().setStatus(QString("%1 frames/s").arg(second.framesPerSecond(), 0, 'f', 0));
            if (options.isSet(timings)) {
                second.print();
                if (const auto kept = window.scene().driveStats())
                    std::printf("simulation: %.1f us a step, %llu missed, %.2f ms late at most\n",
                                kept->stepMs * 1000.0, static_cast<unsigned long long>(kept->missed),
                                kept->longestDelayMs);
            }
            second = {};
        };
        // Prints its own timings at the end
        std::optional<lcd::SelfTest> test;
        if (options.isSet(selfTest))
            test.emplace(window, validationMessages);
        if (options.isSet(view))
            window.scene().takePictureFrom(from[0], from[1], from[2], metres);
        if (options.isSet(drive) &&
            !window.scene().takePictureAt(seconds,
                                          static_cast<lcd::SceneControls::Seat>(seats.indexOf(moment[0]))))
            return fail(window.scene().problem());
        if (!settingsPath.isEmpty())
            window.scene().useSettings(lcd::SettingsFile(std::filesystem::path(settingsPath.toStdString())));
        // Quit on the title screen (or Ctrl+Q): as the window's own close button
        QObject::connect(&window.scene(), &lcd::SceneControls::quitAsked, &window, &QWindow::close,
                         Qt::QueuedConnection);
        if (options.isSet(feedback))
            window.scene().turnForceFeedback(true);
        if (options.isSet(autopilot) || options.isSet(player)) {
            if (options.isSet(autopilot))
                window.scene().setAutopilot(true);
            else
                window.scene().setLive(true);
            if (!window.scene().live())
                return fail("This car has no physics to drive it with");
        }
        if (options.isSet(tone)) {
            window.sound().setPlaying(true);
            if (!window.sound().playing())
                return fail(window.sound().status());
        }
        window.showAsKept(options.isSet(fullscreen) ? std::optional(true)
                          : options.isSet(windowed) ? std::optional(false)
                                                    : std::nullopt);
        exitCode = QGuiApplication::exec();
    }
    // The renderer is gone by now, and validation has seen whether it cleaned up
    if (exitCode == 0 && validationMessages > 0)
        return fail("FAIL: Vulkan's validation complained while closing");
    return exitCode;
}
