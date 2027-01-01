#pragma once

#include "app/frame_timings.hpp"
#include "app/render_window.hpp"

#include <QTemporaryDir>
#include <QTimer>

#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <utility>

namespace lcd {

/// `--self-test`: uses the interface, resizes the window, hides it and shows it again while it draws, then
/// ends the program. Its exit code is 0 when all of that happened and Vulkan's validation had nothing to say.
class SelfTest {
public:
    /// @param validationMessages counts up while the program runs
    SelfTest(RenderWindow& window, const int& validationMessages);

    /// A package of the built-in car and circuit under other ids, for the test to choose between: written to a
    /// folder, before the content is read
    /// @throws std::exception when it can't be written
    static void writeContent(const std::filesystem::path& builtIn, const std::filesystem::path& into);
    static constexpr const char* kCopiedCar = "mod:lcd.self-test/bonneville-copy";
    /// The second livery of the built-in car, and of the copy
    static constexpr const char* kDefaultCarSkin = "mod:test.pontiac-1958/01_graystone_whi";
    static constexpr const char* kCopiedCarSkin = "mod:lcd.self-test/01_graystone_whi";
    static constexpr const char* kCopiedTrack = "mod:lcd.self-test/pad-copy";
    /// The copied circuit's own model, in its package
    static constexpr const char* kCopiedModel = "tracks/pad-copy/model.glb";
    static constexpr const char* kCopiedScenery = "tracks/pad-copy/trees.glb";
    /// m: the road collider in the copied circuit's model lies this much above the samples' ground
    static constexpr double kCopiedRoadLift = 0.4;
    /// How far above the collider the copy's road is drawn, and in which material, before the fit lays it on it
    static constexpr double kCopiedRoadDrawn = 0.1;
    /// How far under the road collider the copied circuit's terrain lies: a gap at the drawn road's edges
    static constexpr double kCopiedTerrainBelow = 0.05;
    /// What its vertices are coloured
    static constexpr std::array<std::uint8_t, 4> kCopiedTerrainColour{60, 110, 30, 255};
    /// Where a wall collider runs along the copied circuit's first grid place (at z 2.8), through a car's right side
    static constexpr double kCopiedWallZ = 3.3;
    /// How far off the start straight the copied circuit's pit lane runs (x 30 to 190 m), on its left
    static constexpr double kCopiedPitZ = -14.0;
    static constexpr const char* kCopiedRoadMaterial = "asph";

private:
    void frameShown();
    /// Clicks and types as a person would, from our window's events on
    /// @returns what didn't work, or nullptr
    const char* tryInput();
    /// The car's mirrors and the HUD's, in the views and with the settings that have them
    /// @returns what didn't work, or nullptr
    const char* tryMirrors();
    /// The seat's panel, by the keys and by the mouse, over the car that waits
    const char* trySeat();
    /// The free camera by the keys, the mouse and a gamepad, and the cameras beside the track
    const char* tryFlight();
    /// The in-car menu by its keys, buttons and the mouse, while a car is driven
    const char* tryMfd();
    /// A stop in the copied circuit's pit lane: the limiter, the crew's work and what is shown of them
    const char* tryPits();
    /// Other players on the road, over many frames
    /// @param done set at its end
    const char* tryRoomPage();
    const char* tryOnline(bool& done);
    /// A room seen without a car
    const char* tryWatching();
    const char* tryRaceControl();
    const char* tryDamage();
    /// The HUD's tyres, fuel and electronics against the car's own
    const char* tryBlade();
    const char* tryInputs();
    const char* tryKeptLaps(bool alone);
    const char* tryTelemetry(const LapSummary& last);
    /// The ghost of a lap: where and when it is, how much is seen of it, and its files
    const char* tryGhost();
    /// A lap that stays so far ahead of where the car is now, and rises by a metre a second: level with it
    /// now
    LapRecorder::Lap ghostLap(double metres, double time);
    QTemporaryDir ghostFolder_;
    QTemporaryDir converterFolder_;
    int converterStage_ = 0;
    /// Frames until the converted circuit is listed
    int listWaits_ = 0;
    int converterFrom_ = -1;
    int ghostFrom_ = -1;
    int ghostStage_ = 0;
    void raceAnothersGhost();
    const char* tryLapCard();
    const char* tryLayouts();
    const char* tryGameLayouts();
    const char* tryOtherLayouts();
    /// From the settings' page of the HUD, with Minimal chosen
    const char* tryHudEditor(QQuickItem* settings);
    const char* tryCarsAbout();
    /// A race from the title screen: its panel's start, then its lights, and the same race once more
    const char* askForRace();
    const char* tryRace();
    const char* tryRaceScreens();
    const char* tryRaceNotices();
    const char* tryFlagNotices();
    const char* tryRaceMenu();
    /// To the title screen
    const char* tryRaceResult();
    const char* tryPodium();
    void pressKey(int which);
    /// Within 5 s
    bool soon(const std::function<bool()>& so);
    const char* tryRollingStart();
    const char* tryQualifying();
    /// A career whose cars and circuits are ones that are here, on the screen with its first round next
    const char* askForRound();
    /// Its race: on its own terms, again for a mulligan, and left before the flag
    const char* tryRound();
    /// The show before a round that has no qualifying, to its start
    const char* tryPreRace();
    /// The same to its flag, and what comes of it
    const char* tryRoundsEnd();
    const char* tryTestDay();
    /// Of the race's start
    bool showsOfRace(const char* name);
    /// Drives on until something is so, for this long at most
    /// @returns whether it came about
    bool driveUntil(double seconds, const std::function<bool(const DriveState&)>& so);
    void finish(const char* problem);
    /// F11 and Alt+Enter, `k` frames after the resizing ended
    /// @returns what didn't work, or nullptr
    const char* windowModeStep(int k);
    /// Each graphics preset, sizes of the scene and sharpening, `k` frames after the window mode's step
    /// @returns what didn't work, or nullptr
    const char* graphicsStep(int k);
    /// @param k its frames so far
    const char* replayStep(int k);
    /// Its controls and keys; it stands at its start, and ends on another car, from its cockpit
    const char* tryReplayBar();
    const char* tryHighlights();
    /// The Mods panel, open: a package switched, one imported through the shelf, updated and removed
    const char* tryMods();
    /// The music on the title screen, and while driving
    const char* tryMusic();
    /// What the content server offers, in the browsers and the career (a made-up catalogue: never asked)
    const char* tryOffers();
    const char* tryMusicOnTrack();
    const char* tryCareer();
    /// Its folder changed for another in `from`, and back
    const char* tryModFolder(const QString& from);
    /// Another game's circuits on the shelf, and the converter's tools fetched: made-up ones
    const char* tryConverter();
    /// Then two of them converted, and one stopped; `k` of its frames so far
    const char* converterStep(int k);
    /// Another car and circuit chosen, loaded while the scene is drawn, driven, and the first ones back; `k`
    /// frames after the graphics' step
    /// @returns what didn't work, or nullptr
    const char* contentStep(int k);
    /// A bare X server (Xvfb): nobody to make a window fullscreen
    bool noWindowManager() const;

    RenderWindow& window_;
    const int& validationMessages_;
    QTimer deadline_;
    int frames_ = 0;
    /// Whether the pit lane was tried, and how many frames it was then drawn for
    int pitFrames_ = 0;
    /// Which part of the room with made-up players it is at, and since how many frames
    int onlineStep_ = 0;
    std::uint64_t onlineRun_ = 0;
    int onlineFrames_ = 0;
    FrameTimings timings_;
    const char* inputProblem_ = "the interface was never tried";
    /// Of the drive, before the car was left
    std::optional<lcd::DriveStats> driveStats_;
    std::set<std::pair<std::uint32_t, std::uint32_t>> sizes_;
    bool windowModeDone_ = false;
    bool graphicsDone_ = false;
    int graphicsFrom_ = -1;
    /// Of the replay's part of it: where it began, how far it is, and where the car was then
    int replayFrom_ = -1;
    int replayStage_ = 0;
    int replayDrawn_ = 0;
    /// The view that the drive has
    QString replaySeat_;
    std::array<double, 3> replayedFrom_{};
    bool flewBackWith_ = false;
    /// Where the clip is written, and what was still to be put back after it
    QTemporaryDir clipFolder_;
    QTemporaryDir careerFolder_;
    double clipFrom_ = 0.0;
    bool clipSeen_ = false;
    bool clipCancelled_ = false;
    /// The view before the graphics' step
    QString graphicsSeat_;
    bool contentDone_ = false;
    int contentFrom_ = -1;
    int contentStage_ = 0;
    int contentStageAt_ = 0;
    int modeStageFrom_ = 0;
    int reopenedAt_ = -1;
    QSize windowedSize_;
};

} // namespace lcd
