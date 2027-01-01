#include "app/content_downloads.hpp"
#include "app/content_paths.hpp"
#include "app/frame_timings.hpp"
#include "app/loaded_scene.hpp"
#include "app/program_restart.hpp"
#include "app/render_window.hpp"
#include "app/self_test.hpp"
#ifdef _WIN32
#include "app/windows_start.hpp"
#endif
#include "content/full_garage.hpp"
#include "content/game_content.hpp"
#include "content/garage_file.hpp"
#include "content/player_settings.hpp"
#include "core/strict_fp.hpp"
#include "sim/day_clock.hpp"
#include "sim/other_physics.hpp"
#include "sim/weather.hpp"

#include "v4/vehicle_link.hpp"

#include <QCommandLineParser>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTime>
#include <QVulkanInstance>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <map>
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
#ifdef _WIN32
    lcd::showProblem(why);
#endif
    return 1;
}

/// `--download`: the content server's catalogue, then these packages, one after the other, into `fetch`'s
/// folder
/// @returns what went wrong, or ""
QString downloadNow(lcd::ContentDownloads& fetch, const QStringList& ids) {
    QEventLoop loop;
    QObject::connect(&fetch, &lcd::ContentDownloads::catalogueFailed, &loop, [](const QString& why) {
        std::fprintf(stderr, "The catalogue: %s\n", qPrintable(why));
    });
    QObject::connect(&fetch, &lcd::ContentDownloads::answered, &loop, &QEventLoop::quit);
    fetch.refresh();
    loop.exec();
    if (fetch.catalogue() == nullptr)
        return "no catalogue from the content server";
    QStringList wrong;
    qsizetype left = ids.size();
    std::map<QString, int> tenths;
    QObject::connect(&fetch, &lcd::ContentDownloads::progressed, &loop, [&](const QString& id) {
        const std::optional<lcd::ContentDownloads::Progress> p = fetch.progress(id);
        if (!p || p->total == 0 || p->state != lcd::ContentDownloads::Progress::State::Downloading)
            return;
        const int tenth = static_cast<int>(p->got * 10 / p->total);
        if (tenths[id] != tenth) {
            tenths[id] = tenth;
            std::fprintf(stderr, "%s: %d%% of %.1f MB\n", qPrintable(id), tenth * 10,
                         static_cast<double>(p->total) / 1e6);
        }
    });
    const auto done = [&] {
        if (--left == 0)
            loop.quit();
    };
    QObject::connect(&fetch, &lcd::ContentDownloads::installed, &loop, [&](const QString& id) {
        std::fprintf(stderr, "%s: installed\n", qPrintable(id));
        done();
    });
    QObject::connect(&fetch, &lcd::ContentDownloads::failed, &loop,
                     [&](const QString& id, const QString& why) {
                         wrong << id + ": " + why;
                         done();
                     });
    for (const QString& id : ids)
        if (fetch.current(id)) {
            std::fprintf(stderr, "%s: downloaded already\n", qPrintable(id));
            --left;
        } else if (const QString why = fetch.download(id); !why.isEmpty()) {
            wrong << id + ": " + why;
            --left;
        }
    if (left > 0)
        loop.exec();
    return wrong.join("; ");
}

} // namespace

int main(int argc, char** argv) {
    // Before Qt takes its own options out
    const std::vector<std::string> startedWith(argv, argv + argc);
#ifdef _WIN32
    lcd::startOnWindows();
#endif
    // A clip is encoded by the processor, as the graphics card's encoder failed on one computer with
    // Qt 6.12.1 and its Mesa: no video at all. Empty is no device to Qt; a player's own choice stands
    if (!qEnvironmentVariableIsSet("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES"))
        qputenv("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES", "");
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
    const QCommandLineOption carFile("car",
                                     "The car to drive this time: the id of a listed one (such as "
                                     "mod:test.pontiac-1958/bonneville-58), or a model's GLB file to show.",
                                     "id or file");
    const QCommandLineOption trackFile("track",
                                       "The circuit to drive this time: the id of a listed one (such as test_pad), "
                                       "or a track_data.json file.",
                                       "id or file");
    const QCommandLineOption modFolder("mods",
                                       "A folder of mod packages to list too, before the usual ones (more than "
                                       "one may be given).",
                                       "folder");
    const QCommandLineOption at("at", "With --view: look at the road this many metres round the lap instead.",
                                "metres");
    const QCommandLineOption view(
        "view",
        "For pictures: look at the car from here and hide the panel. Two angles in radians "
        "and metres away, such as 0.65,0.2,8. With --player or --autopilot: at the driven car.",
        "yaw,pitch,distance");
    const QCommandLineOption braking("braking", "With --view: the car's brake lamps are on.");
    const QCommandLineOption dirt("dirt", "With --view: how dirty the car is, 0 to 1.", "share");
    const QCommandLineOption recording("recording", "The drive to play: a trace of a lap.", "file",
                                       lcd::builtInRecording());
    const QCommandLineOption drive("drive",
                                   "For pictures: the recorded drive from here (cockpit, dash, tv_pod, hood, "
                                   "nose, chase, helicopter...), "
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
    const QCommandLineOption pits("pits",
                                  "With --player: start this many metres before your own pit box, called in, such as "
                                  "0 or 150.",
                                  "metres");
    const QCommandLineOption crash("crash",
                                   "With --player or --autopilot: start with the car "
                                   "broken as by a wall, and how fast it met it (m/s): front, rear, left or right, "
                                   "such as front,14.",
                                   "side,speed");
    const QCommandLineOption odometer("odometer",
                                      "Show the HUD's odometer from the start (O shows and hides it): metres along "
                                      "the lap, the offset from the centreline and the place in the world.");
    const QCommandLineOption usage("usage",
                                   "Show the processors' and the graphics card's use from the start (U shows and "
                                   "hides it).");
    const QCommandLineOption careerStandIns(
        "career-stand-ins",
        "Other cars and circuits in the places of the career's own, which aren't here: a JSON file such as "
        "{\"cars\": {\"liana\": \"mod:...\"}, \"circuits\": {\"rwanda_official\": \"test_pad\"}}.",
        "file");
    const QCommandLineOption careerState("career-state",
                                         "For pictures: the career's screens in one of the states that "
                                         "native/tools/career-states.ts writes. Nothing of it is kept.",
                                         "file,state");
    const QCommandLineOption physics("physics",
                                     "Which physics the player's car drives on: v3, the program's own (the "
                                     "default), or v4, upstream's newer one, "
                                     "still being ported. A car V4 can't take drives on v3.",
                                     "v3|v4");
    const QCommandLineOption fullGarage(
        "full-garage", "Offer in the Garage what the web version left out in December 2026 too: springs, "
                       "dampers, brakes, differential and more on the Scirocco and cars made on it.");
    const QCommandLineOption crowdFlashes(
        "crowd-flashes", "Cameras flash in the stands at night. Off, as in the web version, whose "
                         "players found them distracting.");
    const QCommandLineOption flags(
        "flags", "To look at them: the marshals near the car show this flag: green, yellow, double or blue.",
        "flag");
    const QCommandLineOption cloudSeed(
        "cloud-seed",
        "Which clouds there are, by a number, instead of others each time the weather "
        "starts. Pictures have those of 1.",
        "number");
    const QCommandLineOption field(
        "field",
        QString("So many other cars, up to %1, that the computer drives while a drive goes on; otherwise they keep "
                "their places around the player's, to look at and to measure. They are of its model in its "
                "liveries, or of the listed models whose ids follow, as in 20,ID,ID.")
            .arg(lcd::CarField::kMostCars),
        "count");
    const QCommandLineOption ghost(
        "ghost",
        "The ghost drives the lap in FILE, saved here or by the web version, for the "
        "circuit shown.",
        "FILE");
    const QCommandLineOption replay(
        "replay",
        "With --player or --autopilot: after so many seconds the drive so far is played back, at this speed "
        "or 1, below 0 "
        "from its end backwards, such as 20 or 20,-2. Esc goes to the pause menu.",
        "seconds[,speed]");
    const QCommandLineOption fieldApart("field-apart",
                                        "The cars of --field start in a bunch before the player's, so many metres "
                                        "from each other, instead of all round the lap.",
                                        "metres");
    const QCommandLineOption windowed("windowed", "Start in a window this time, whatever the settings keep.");
    const QCommandLineOption dev("dev",
                                 "Start at the test panel (the scene's own controls, devices, sound and force tests) "
                                 "instead of the title screen.");
    const QCommandLineOption graphics("graphics",
                                      "The graphics, whatever the settings say: low, medium or high, then if "
                                      "wanted the scene's resolution in "
                                      "percent and \"sharpen\", as in medium,70,sharpen.",
                                      "preset");
    const QCommandLineOption shadows("shadows",
                                     "The sun's shadows, whatever Quality in the settings says: none, even "
                                     "(the same edge everywhere) or soft "
                                     "(softer the farther what throws them is).",
                                     "kind");
    const QCommandLineOption time("time",
                                  "The hour drives start at this time, whatever the settings keep: 19:30, or "
                                  "dawn, morning, noon, midday, afternoon, golden_hour, dusk or night.",
                                  "hour");
    const QCommandLineOption weather(
        "weather",
        "Drives start in this weather, whatever the settings keep: clear, overcast, "
        "light_rain, heavy_rain, drying or dynamic.",
        "name");
    const QCommandLineOption effects(
        "effects",
        "To look at them: the driven car's rear tyres smoke or slide, or all are on "
        "gravel, grass or paved run-off, as in smoke,gravel; or its exhausts give off flames.",
        "list");
    const QCommandLineOption roomServer("room-server",
                                        "A room server's address, ws://127.0.0.1:8787/api say, for "
                                        "--room-host and --room-join; the settings' own without it.",
                                        "address");
    const QCommandLineOption roomHost(
        "room-host",
        "With --player or --autopilot: opens a room of that code there, or of a new one for \"-\".", "code");
    const QCommandLineOption roomJoin("room-join", "The same, but goes into somebody's room.", "code");
    const QCommandLineOption roomRace(
        "room-race",
        "In a room: the autopilot, if it drives, drives its races too. As the host, one over so many laps "
        "begins "
        "once so many are in the room, as in 2,3 or 2,3,rolling or 2,3,standing,5 with minutes to qualify, "
        "or "
        "2,3,standing,0,4 with four of the computer's drivers.",
        "players,laps");
    const QCommandLineOption roomWatch("room-watch", "With --room-host or --room-join: to watch its races.");
    const QCommandLineOption download("download",
                                      "Downloads this package from the content server (Settings, Driver) and "
                                      "installs it before starting (more than one may be given).",
                                      "package");
    options.addOptions({roomServer, roomHost, roomJoin, roomRace, roomWatch, download});
    options.addOptions({effects, weather,    time,      graphics,       validate,     shadows,    selfTest,
                        timings, tone,       carFile,   trackFile,      modFolder,    view,       at,
                        braking, dirt,       recording, drive,          autopilot,    player,     feedback,
                        pits,    crash,      replay,    settingsFile,   kit,          fullscreen, windowed,
                        dev,     odometer,   usage,     fullGarage,     crowdFlashes, flags,      cloudSeed,
                        field,   fieldApart, ghost,     careerStandIns, careerState,  physics});
    options.addHelpOption();
    options.addVersionOption();
    options.process(app);
    lcd::offerFullGarage(options.isSet(fullGarage));

    if (options.isSet(fullscreen) && options.isSet(windowed))
        return fail("--fullscreen and --windowed: one or the other");
    if (options.isSet(physics)) {
        const QString which = options.value(physics);
        if (which == "v4")
            lcd::forceOtherPhysics(&lcd::v4::v4PhysicsFor);
        else if (which == "v3")
            lcd::forceOtherPhysics(nullptr);
        else
            return fail("--physics: v3 or v4");
    }
    if (const char* problem = lcd::strictFpProblem())
        return fail(QString("This build's arithmetic is wrong for the physics: ") + problem);

    std::optional<lcd::GraphicsChoice> graphicsWanted;
    if (options.isSet(graphics)) {
        const QStringList levels{"low", "medium", "high"}; // As lcd::GraphicsChoice::Quality
        QStringList wanted = options.value(graphics).split(',');
        graphicsWanted.emplace();
        const auto level = levels.indexOf(wanted.takeFirst());
        graphicsWanted->quality = static_cast<lcd::GraphicsChoice::Quality>(level);
        graphicsWanted->sharpen = !wanted.isEmpty() && wanted.last() == "sharpen";
        if (graphicsWanted->sharpen)
            wanted.removeLast();
        bool isNumber = true;
        if (!wanted.isEmpty())
            graphicsWanted->renderScale = wanted.takeFirst().toDouble(&isNumber) / 100.0;
        const double scale = graphicsWanted->renderScale;
        if (level < 0 || !isNumber || !(scale >= 0.5 && scale <= 1.5) || !wanted.isEmpty())
            return fail(
                "--graphics takes low, medium or high, then a resolution from 50 to 150 and \"sharpen\"");
    }
    lcd::CarParticles::Forced forced;
    bool flames = false;
    for (const QString& effect : options.value(effects).split(',', Qt::SkipEmptyParts)) {
        if (effect == "smoke")
            forced.smoke = true;
        else if (effect == "slide")
            forced.slide = true;
        else if (effect == "gravel")
            forced.ground = lcd::Surface::Gravel;
        else if (effect == "grass")
            forced.ground = lcd::Surface::Grass;
        else if (effect == "paved")
            forced.ground = lcd::Surface::Runoff;
        else if (effect == "flames")
            flames = true;
        else
            return fail("--effects takes smoke, slide, flames, and gravel, grass or paved");
    }
    const QStringList shadowKinds{"none", "even", "soft"}; // As lcd::SunShadows
    if (options.isSet(shadows) && !shadowKinds.contains(options.value(shadows)))
        return fail("--shadows takes none, even or soft");

    std::optional<double> hour;
    if (options.isSet(time)) {
        const QString wanted = options.value(time);
        hour = lcd::hourOf(wanted.toStdString());
        if (const QTime clock = QTime::fromString(wanted, "H:mm"); clock.isValid())
            hour = clock.hour() + clock.minute() / 60.0;
        if (!hour)
            return fail("--time takes an hour, such as 19:30, or the name of a time of day, such as dusk");
    }

    const std::optional<lcd::WeatherKind> sky = lcd::weatherOf(options.value(weather).toStdString());
    if (options.isSet(weather) && !sky)
        return fail("--weather takes clear, overcast, light_rain, heavy_rain, drying or dynamic");

    const std::map<QString, lcd::PostFlag> flagNames{{"green", lcd::PostFlag::Green},
                                                    {"yellow", lcd::PostFlag::Yellow},
                                                    {"double", lcd::PostFlag::DoubleYellow},
                                                    {"blue", lcd::PostFlag::Blue}};
    const auto flag = flagNames.find(options.value(flags));
    if (options.isSet(flags) && flag == flagNames.end())
        return fail("--flags takes green, yellow, double or blue");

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
    const std::optional<lcd::DrivingView> seat = lcd::drivingViewNamed(moment[0].toStdString());
    bool momentIsGood = moment.size() == 2 && seat;
    const double seconds = momentIsGood ? moment[1].toDouble(&momentIsGood) : 0.0;
    if (options.isSet(drive) && !(momentIsGood && std::isfinite(seconds) && !options.isSet(view)))
        return fail("--drive takes a view and a number, such as chase,30, and no --view");

    // The player's settings, unless only pictures are taken or the program tests itself
    QString settingsPath;
    if (!options.isSet(selfTest) && !options.isSet(view) && !options.isSet(drive))
        settingsPath = options.isSet(settingsFile)
                           ? options.value(settingsFile)
                           : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/settings.json";
    // None kept yet: the title screen offers the quick setup, as the web's first visit does
    const bool firstRun = settingsPath.isEmpty() || !QFileInfo::exists(settingsPath);
    // Only for the car and circuit kept: the scene reads them all again (useSettings)
    const lcd::PlayerSettings keptChoice = settingsPath.isEmpty()
                                         ? lcd::PlayerSettings{}
                                         : lcd::SettingsFile(std::filesystem::path(settingsPath.toStdString())).load();

    // The cars and circuits: the folders given, the player's own (none for the self-test, which is the same
    // everywhere), the web version's while running from the repository, and the built-in content
    lcd::ContentPlaces places;
    // The self-test's own package, to choose: as long as the program runs
    QTemporaryDir selfTestMods;
    QTemporaryDir selfTestOwn;
    const auto pathOfText = [](const std::string& utf8) {
        return std::filesystem::path(QString::fromStdString(utf8).toStdU16String());
    };
    std::filesystem::path usualOwn = pathOfText(lcd::ownModFolder().toStdString());
    if (options.isSet(selfTest)) {
        try {
            if (!selfTestMods.isValid())
                throw std::runtime_error("No temporary folder for the self-test's package");
            lcd::SelfTest::writeContent(lcd::builtInFolder().toStdString(), selfTestMods.path().toStdString());
        } catch (const std::exception& e) {
            return fail(QString::fromUtf8(e.what()));
        }
        places.modFolders.emplace_back(selfTestMods.path().toStdString());
        // Beside it, for what the self-test imports
        places.own = std::filesystem::path(selfTestOwn.path().toStdString()) / "mods";
        usualOwn = *places.own;
    }
    for (const QString& folder : options.values(modFolder))
        places.modFolders.emplace_back(folder.toStdString());
    if (!options.isSet(selfTest))
        places.own = keptChoice.modFolder ? pathOfText(*keptChoice.modFolder) : usualOwn;
    places.off.insert(keptChoice.modsOff.begin(), keptChoice.modsOff.end());
    // What came from the content server, after the player's own
    places.downloaded = options.isSet(selfTest)
                            ? std::filesystem::path(selfTestOwn.path().toStdString()) / "downloaded"
                            : pathOfText(lcd::downloadsFolder().toStdString());
    if (options.isSet(download)) {
        lcd::ContentDownloads fetch;
        fetch.setFolder(*places.downloaded);
        // Asked for by name: whatever Settings say of downloads
        fetch.setServer(QString::fromStdString(keptChoice.contentServer), true);
        if (const QString wrong = downloadNow(fetch, options.values(download)); !wrong.isEmpty())
            return fail("--download: " + wrong);
    }
    places.builtIn = lcd::builtInFolder().toStdString();
    // Not in the self-test, which is to find the same everywhere
    if (const QString folder = lcd::shippedFolder(); !folder.isEmpty() && !options.isSet(selfTest))
        places.shipped = pathOfText(folder.toStdString());
    const auto game = std::make_shared<const lcd::GameContent>(lcd::readGameContent(places));
    for (const lcd::ContentPackage& package : game->packages)
        for (const std::string& error : package.errors)
            std::fprintf(stderr, "Mod %s: %s\n", package.id.c_str(), error.c_str());

    std::optional<lcd::LoadedCar> car;
    std::optional<lcd::LoadedTrack> track;
    try {
        // A file, as it is (listed, it has its id); else a listed one's id
        std::filesystem::path carPath;
        std::string carId;
        if (options.isSet(carFile)) {
            const QString value = options.value(carFile);
            if (QFileInfo(value).isFile()) {
                carPath = value.toStdString();
                for (const lcd::ContentCar& listed : game->cars)
                    if (std::error_code e; std::filesystem::equivalent(listed.model, carPath, e))
                        carId = listed.id;
            } else if (const lcd::ContentCar* listed = game->car(value.toStdString())) {
                if (listed->notDrivable)
                    return fail(QString("%1: %2").arg(value, QString::fromStdString(*listed->notDrivable)));
                carPath = listed->model;
                carId = listed->id;
            } else {
                return fail(QString("--car %1: no such file, and no car listed by that id").arg(value));
            }
        } else if (const lcd::ContentCar* listed = lcd::startCar(*game, keptChoice.car)) {
            carPath = listed->model;
            carId = listed->id;
        } else {
            carPath = lcd::builtInFile(LCD_DEFAULT_CAR).toStdString();
        }
        std::filesystem::path trackPath;
        std::string trackId;
        std::filesystem::path trackPackage;
        if (options.isSet(trackFile)) {
            const QString value = options.value(trackFile);
            if (QFileInfo(value).isFile()) {
                trackPath = value.toStdString();
                for (const lcd::ContentTrack& listed : game->tracks)
                    if (std::error_code e; std::filesystem::equivalent(listed.data, trackPath, e)) {
                        trackId = listed.id;
                        trackPackage = listed.package;
                    }
            } else if (const lcd::ContentTrack* listed = game->track(value.toStdString())) {
                trackPath = listed->data;
                trackId = listed->id;
                trackPackage = listed->package;
            } else {
                return fail(QString("--track %1: no such file, and no circuit listed by that id").arg(value));
            }
        } else if (const lcd::ContentTrack* listed = lcd::startTrack(*game, keptChoice.track)) {
            trackPath = listed->data;
            trackId = listed->id;
            trackPackage = listed->package;
        } else {
            trackPath = lcd::builtInFile(LCD_DEFAULT_TRACK).toStdString();
        }
        track.emplace(lcd::loadTrackScene(trackPath, trackId, trackPackage));
        const lcd::ContentCar* wearer = game->car(carId);
        car.emplace(lcd::loadCar(carPath, carId,
                                 wearer ? lcd::wornLivery(*wearer, keptChoice.carSkins) : lcd::WornLivery{}));
        for (const std::string& note : car->notes)
            std::fprintf(stderr, "%s\n", note.c_str());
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

    int exitCode = 0;
    bool startAgain = false;
    {
        lcd::RenderWindow window(instance, game, std::move(*car), std::move(*track),
                                 {.file = options.value(recording).toStdString(),
                                  .car = lcd::builtInFile(LCD_DEFAULT_CAR).toStdString(),
                                  .track = lcd::builtInFile(LCD_DEFAULT_TRACK).toStdString()});
        window.setTitle("LibreCorsa Desktop");
        if (options.isSet(field)) {
            const QStringList parts = options.value(field).split(',');
            bool number = false;
            lcd::FieldWish wish{.cars = parts.first().toUInt(&number), .ids = {}};
            if (!number || wish.cars > lcd::CarField::kMostCars)
                return fail(QString("--field takes a number up to %1, then the ids of listed cars if wanted")
                                .arg(lcd::CarField::kMostCars));
            for (const QString& id : parts.mid(1))
                wish.ids.push_back(id.toStdString());
            if (options.isSet(fieldApart)) {
                wish.apart = options.value(fieldApart).toDouble(&number);
                if (!number || !(*wish.apart >= 6.0))
                    return fail("--field-apart takes metres, 6 or more");
            }
            try {
                window.setField(std::move(wish));
            } catch (const std::exception& e) {
                return fail(QString::fromUtf8(e.what()));
            }
        }
        window.setPage(QUrl(QStringLiteral("qrc:/qml/Main.qml")),
                       {// The self-test goes on to the test panel after the title screen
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
        if (graphicsWanted)
            window.setGraphics(*graphicsWanted);
        if (options.isSet(shadows))
            window.setShadows(static_cast<lcd::SunShadows>(shadowKinds.indexOf(options.value(shadows))));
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
                std::printf("sound: %d gaps so far, %d in the car's\n", window.sound().gaps(),
                            window.scene().carSoundGaps());
            }
            second = {};
        };
        // Prints its own timings at the end
        std::optional<lcd::SelfTest> test;
        if (options.isSet(selfTest))
            test.emplace(window, validationMessages);
        if (options.isSet(drive) && !window.scene().takePictureAt(seconds, *seat))
            return fail(window.scene().problem());
        if (!settingsPath.isEmpty()) {
            const std::filesystem::path settings(settingsPath.toStdString());
            window.scene().useSettings(lcd::SettingsFile(settings));
            // The garage's setups beside them, as the web keeps them apart in the browser
            window.scene().useGarage(lcd::GarageFile(settings.parent_path() / "garage.json"));
            window.scene().useLaps(lcd::LapFiles(settings.parent_path() / "laps"));
            window.scene().useRecord(lcd::DriverRecord(settings.parent_path()));
            window.scene().careers().useFolder(settings.parent_path());
            window.scene().room().useFile(settings.parent_path() / "room.json");
            window.scene().makeUpName();
        }
        if (options.isSet(careerStandIns)) {
            QFile file(options.value(careerStandIns));
            if (!file.open(QIODevice::ReadOnly))
                return fail("--career-stand-ins: " + file.errorString());
            if (const std::string wrong = window.scene().standInCareers(file.readAll().toStdString());
                !wrong.empty())
                return fail("--career-stand-ins: " + QString::fromStdString(wrong));
        }
        if (options.isSet(careerState)) {
            const QStringList parts = options.value(careerState).split(',');
            if (const QString wrong = window.scene().careers().showState(parts.first().toStdString(),
                                                                         parts.value(1).toStdString());
                !wrong.isEmpty())
                return fail("--career-state: " + wrong);
        }
        if (options.isSet(selfTest) || !settingsPath.isEmpty())
            window.scene().music().setFolder(
                options.isSet(selfTest) ? std::filesystem::path(selfTestOwn.path().toStdString()) / "music"
                                        : pathOfText(lcd::ownMusicFolder().toStdString()));
        window.scene().mods().setPlaces(places, *game, usualOwn);
        window.scene().setDownloadsFolder(*places.downloaded);
        if (options.isSet(selfTest))
            window.scene().keepOffline();
        // A package downloaded while the program runs: listed at once
        QObject::connect(&window.scene().downloads(), &lcd::ContentDownloads::installed, &window,
                         [&window, places, usualOwn] {
                             auto fresh =
                                 std::make_shared<const lcd::GameContent>(lcd::readGameContent(places));
                             window.setGameContent(fresh);
                             window.scene().mods().setPlaces(places, *fresh, usualOwn);
                         });
        if (!options.isSet(selfTest))
            window.scene().mods().converter().setPlaces(
                lcd::converterBundle().isEmpty()
                    ? std::nullopt
                    : std::optional(pathOfText(lcd::converterBundle().toStdString())),
                pathOfText(lcd::converterFolder().toStdString()));
        if (options.isSet(ghost) && !window.scene().raceGhost(options.value(ghost)))
            return fail(window.scene().problem());
        window.scene().forceEffects(forced, flames);
        if (hour)
            window.scene().startAt(*hour);
        if (sky)
            window.scene().startIn(*sky);
        // Quit on the title screen (or Ctrl+Q): as the window's own close button
        QObject::connect(&window.scene(), &lcd::SceneControls::quitAsked, &window, &QWindow::close,
                         Qt::QueuedConnection);
        // The Mods panel's Restart now: closed as usual, then started again below
        QObject::connect(
            &window.scene(), &lcd::SceneControls::programRestartAsked, &window,
            [&] {
                startAgain = true;
                window.close();
            },
            Qt::QueuedConnection);
        if (options.isSet(feedback))
            window.scene().turnForceFeedback(true);
        if (options.isSet(odometer))
            window.scene().setOdometerShown(true);
        window.scene().setCrowdFlashes(options.isSet(crowdFlashes));
        if (options.isSet(flags))
            window.scene().setShownFlag(flag->second);
        if (options.isSet(cloudSeed) || options.isSet(view) || options.isSet(drive))
            window.scene().setCloudSeed(options.isSet(cloudSeed) ? options.value(cloudSeed).toUInt() : 1U);
        if (options.isSet(usage))
            window.scene().setUsageShown(true);
        if (options.isSet(autopilot) || options.isSet(player)) {
            if (options.isSet(autopilot))
                window.scene().setAutopilot(true);
            else
                window.scene().setLive(true);
            if (!window.scene().live())
                return fail("This car has no physics to drive it with");
            if (options.isSet(roomHost) || options.isSet(roomJoin)) {
                const bool hosts = options.isSet(roomHost);
                const QString code = options.value(hosts ? roomHost : roomJoin);
                try {
                    lcd::OnlineSession::Wish wish;
                    wish.watches = options.isSet(roomWatch);
                    wish.server = options.isSet(roomServer) ? options.value(roomServer).toStdString()
                                                            : window.scene().settings().roomServer;
                    wish.code = code == "-" ? std::string() : code.toStdString();
                    wish.hosts = hosts;
                    window.scene().enterRoom(wish);
                } catch (const std::exception& e) {
                    return fail(QString::fromUtf8(e.what()));
                }
                if (options.isSet(roomRace)) {
                    const QStringList race = options.value(roomRace).split(',');
                    window.scene().raceInRoom(hosts ? race.value(0).toUInt() : 0, race.value(1, "3").toInt(),
                                              race.value(2) == "rolling", race.value(3).toInt(),
                                              race.value(4).toInt());
                }
            }
            if (options.isSet(replay)) {
                const QStringList when = options.value(replay).split(',');
                const double speed = when.size() > 1 ? when[1].toDouble() : 1.0;
                window.scene().replayAfter(when[0].toDouble(), speed != 0.0 ? speed : 1.0);
            }
            if (options.isSet(pits))
                window.scene().startInPits(options.value(pits).toDouble());
            if (options.isSet(crash)) {
                const QStringList hit = options.value(crash).split(',');
                window.scene().hitCar(hit.value(0).toStdString(), hit.value(1).toDouble());
            }
        }
        if (options.isSet(view))
            window.scene().takePictureFrom(from[0], from[1], from[2], metres, options.isSet(braking),
                                           std::clamp(options.value(dirt).toDouble(), 0.0, 1.0));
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
    if (exitCode == 0 && startAgain && !lcd::startProgramAgain(startedWith))
        return fail("The program couldn't start again: start it once more yourself");
    return exitCode;
}
