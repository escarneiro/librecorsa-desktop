#pragma once

#include "app/force_test.hpp"
#include "app/frame_limiter.hpp"
#include "app/input_status.hpp"
#include "app/loaded_scene.hpp"
#include "app/qml_overlay.hpp"
#include "app/scene_controls.hpp"
#include "app/sound_test.hpp"
#include "app/usage_monitor.hpp"
#include "core/frame_pacer.hpp"
#include "render/renderer.hpp"

#include <QTimer>
#include <QWindow>

#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

/// The game's window. Qt owns it and its events, our renderer draws all of it, and the interface lies over
/// the scene.
class RenderWindow : public QWindow {
public:
    /// A drive recorded with one car on one circuit (the trace recorder's), to play while those are driven
    struct Recording {
        std::filesystem::path file;
        std::filesystem::path car;
        std::filesystem::path track;
    };

    /// @param game the menus' cars and circuits, which the scene's choices load
    /// @param car, track what to show first: the car at the circuit's start
    RenderWindow(QVulkanInstance& instance, std::shared_ptr<const GameContent> game, LoadedCar car,
                 LoadedTrack track, Recording recording);
    /// The cars and circuits found anew (a download came): the menus and careers list them, what is driven
    /// stays
    void setGameContent(std::shared_ptr<const GameContent> game);
    ~RenderWindow() override;

    /// After each frame shown
    std::function<void()> onFrame;
    /// Drawing failed for good. No more frames follow.
    std::function<void(const QString&)> onError;

    /// The QML page it shows over the scene, and values for its properties; the game's own unless changed
    /// before the first frame
    void setPage(const QUrl& page, const QVariantMap& properties) {
        page_ = page;
        pageProperties_ = properties;
    }

    /// Other cars about the player's, which stands on the grid again. It takes a while.
    /// @throws std::exception as loadField does
    void setField(FieldWish wish);

    /// These two, whatever the settings say
    void setGraphics(const GraphicsChoice& choice) { graphics_ = choice; }
    void setShadows(SunShadows shadows) { shadows_ = shadows; }

    SceneControls& scene() { return scene_; }
    /// The circuit shown
    const LoadedTrack& loadedTrack() const { return *track_; }
    /// The car shown, in the livery it wears now
    const LoadedCar& loadedCar() const { return *car_; }
    SoundTest& sound() { return sound_; }
    /// Nullptr until the first frame
    const Renderer* renderer() const { return renderer_.get(); }
    const QmlOverlay* overlay() const { return overlay_.get(); }
    QmlOverlay* overlay() { return overlay_.get(); }

    /// Other people in the circuit's stands, once there is a renderer (for the self-test: the Test Pad has
    /// none)
    void showPeople(const Crowd& crowd) { renderer_->setCrowd(crowd); }

    QObject* focusObject() const override;

    /// Shows the window as the settings keep it (windowed or fullscreen), or as `fullscreen` says for this run only
    void showAsKept(std::optional<bool> fullscreen);
    /// Windowed or fullscreen, the other way round, and kept so (F11 or Alt+Enter, anywhere)
    void switchWindowMode();
    /// Asked for (the platform may not be there yet)
    bool fullscreenWanted() const { return wantFullscreen_; }

protected:
    void exposeEvent(QExposeEvent* event) override;
    bool event(QEvent* event) override;

private:
    void drawFrame();
    /// @returns whether a frame was shown
    bool tryDrawFrame();
    /// Draws again when it is time to
    void scheduleFrame();
    /// Asks the platform for the mode, keeping the windowed size and maximised state to go back to
    void applyWindowMode(bool fullscreen);
    /// The settings' window mode changed (the Settings screen): the window follows
    void followSettings();
    /// The window is now fullscreen or not by the player's say (the keys, or the desktop's own controls): kept
    void keepWindowMode(bool fullscreen);
    void windowStateChanged();
    /// A car or circuit asked for (SceneControls::loadAsked): loaded on another thread, shown once it is ready
    void ask(const std::string& carId, const std::string& trackId);
    /// Starts loading what is asked for and not shown, if nothing is loading
    void startLoading();
    /// So many cars like the player's for a race (SceneControls::fieldAsked)
    void askField(std::size_t cars);
    /// Shows what has loaded, if it has, and goes on to what was asked for meanwhile
    void finishLoading();
    /// Another livery chosen for the car shown (the settings'): read on another thread, put on once it is ready
    void followLivery();
    void finishLivery();
    /// What the scene drives and the title says, of what is loaded now
    SceneControls::Content content() const;
    std::vector<OtherCars::Kind> others() const;
    /// The field as it is drawn, and after it the car that the ghost has
    std::vector<ShownFieldCar> shownCars(const std::vector<LoadedFieldCar>& field, const LiveryPaint& ghost,
                                         const LoadedCar* ghostCar) const;
    GhostCar::Body ghostBody() const;
    /// The ghost is to look like this listed car; "" for the player's (SceneControls::ghostCarAsked)
    void askGhost(const std::string& carId);
    void finishGhost();
    /// The other players' cars in a room: read as they come, and shown once they are ready
    void followOnline();
    /// The field's models as OtherCars takes them
    std::vector<OtherCars::Kind> kindsOf(const std::vector<LoadedFieldCar>& field,
                                         const std::vector<std::unique_ptr<CarRig>>& rigs) const;

    /// What a loading gives
    struct Loaded {
        std::optional<LoadedCar> car;
        std::optional<LoadedTrack> track;
        /// Of the new car, if there is one, or the one asked for
        std::vector<LoadedFieldCar> field;
        std::optional<FieldWish> wish;
        std::string problem;
    };

    QUrl page_{QStringLiteral("qrc:/qml/Main.qml")};
    QVariantMap pageProperties_;
    std::shared_ptr<const GameContent> game_;
    std::unique_ptr<LoadedCar> car_;
    std::unique_ptr<CarRig> rig_;
    std::unique_ptr<LoadedTrack> track_;
    /// What `field_` is, and what practice has (`setField`)
    FieldWish fieldWish_;
    FieldWish practiceWish_;
    std::vector<LoadedFieldCar> field_;
    /// As field_, for those with a model of their own
    std::vector<std::unique_ptr<CarRig>> fieldRigs_;
    /// The ghost's car, if it isn't the player's; what it wears; and the one that is being read
    struct GhostModel {
        std::unique_ptr<LoadedCar> car;
        std::unique_ptr<CarRig> rig;
    };
    GhostModel ghost_;
    LiveryPaint ghostPaint_;
    std::string ghostWanted_;
    std::string ghostReading_;
    std::future<std::unique_ptr<LoadedCar>> ghostLoading_;
    /// The room's cars as they were last read, for which car of the player's, and those being read
    std::vector<net::SharedRoad::Look> onlineLooks_;
    std::string onlineBeside_;
    std::vector<net::SharedRoad::Look> onlineReading_;
    std::string onlineReadingBeside_;
    std::future<std::optional<LoadedOnline>> onlineLoading_;
    Recording recording_;
    /// Asked for and not loading yet ("" for none)
    std::string wantCar_;
    std::string wantTrack_;
    std::optional<FieldWish> wantField_;
    std::future<Loaded> loading_;
    /// The livery being read, and the car and livery it is
    std::future<LiveryPaint> painting_;
    std::string paintingCar_;
    std::string paintingSkin_;
    SceneControls scene_;
    InputStatus input_;
    SoundTest sound_;
    /// After the input: it uses its devices
    ForceTest force_{input_};
    std::unique_ptr<Renderer> renderer_;
    /// The last mouse button was pressed on the scene, not on the interface, and is still down
    bool sceneHasMouse_ = false;
    std::optional<GraphicsChoice> graphics_;
    std::optional<SunShadows> shadows_;
    std::unique_ptr<QmlOverlay> overlay_;
    FrameLimiter limiter_;
    /// The frame rate's cap: not every frame is drawn, but each reads the player's hands
    FramePacer pacer_;
    UsageMonitor usage_;
    QTimer nextFrame_;
    bool failed_ = false;
    /// The mode the window is meant to be in, and whether the platform has shown it so since it was asked for: a
    /// change from it after that is the desktop's (its own fullscreen control), one before is the platform catching up
    bool wantFullscreen_ = false;
    bool reached_ = false;
    /// The settings' window mode last followed, so that another setting's change doesn't undo `--windowed`
    std::string keptMode_;
    Qt::WindowStates windowedStates_ = Qt::WindowNoState;
    /// Started fullscreen: the size it was given, for its first time in a window (the desktop has none to go back to)
    QSize firstWindowedSize_;
};

} // namespace lcd
