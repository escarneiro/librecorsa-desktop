import QtQuick

// What every HUD layout is given, and what it says of itself so that the rest of the HUD (the notices, the in-car menu, the
// mirror, the lap's summary) keeps clear of it (the web's HudDesignProps and HudStyleOptions). Hud.qml shows one of them.
// Sizes are the web's CSS pixels, scaled as its `useBladeFit` scales them; colours are its palette (globals.css). The readings
// are HudModel's (hud_model.hpp).
Item {
    id: base

    /// HudModel, RaceModel (while `racing`), and SceneControls for the hour and the weather
    property QtObject model
    property QtObject race
    property QtObject day
    /// Where the player has put its groups (HudEditorModel): each panel's `transform` ends with a PartMove
    property QtObject editor
    /// The player's settings (SceneControls::settingValues)
    property var settings: ({})
    property bool racing: false
    /// Under the mirror at the top of the screen, 0 without one
    property real mirrorEnd: 0

    // useBladeFit: past 2.4:1 the HUD keeps to a centred frame, and it shrinks with a smaller screen to 0.9
    readonly property real frameW: Math.min(width, height * 2.4)
    /// The player's own size
    readonly property real size: settings["hud.scale"] ?? 1
    /// Everything's scale
    property real fit: Math.round(Math.min(1, Math.max(0.9, Math.min(frameW / 1920, height / 900))) * 50) / 50 * size
    // EDGE: clamp(14px, 1.67cqw, 32px)
    property real edge: Math.min(32, Math.max(14, width * 0.0167))
    // CORNER_EDGE: the bottom corners sit a little closer to the side
    property real cornerEdge: Math.min(20, Math.max(10, width * 0.0104))

    // What the layout has where, before its scale: at the bottom centre, how high and wide; and in the bottom corners
    property real bottomTaken: 0
    property real bottomWidth: 0
    /// From where what stands beside it in a wide window goes in a narrow one: over it
    property real bottomRest: bottomTaken + 8
    property real leftTaken: 0
    property real rightTaken: 0
    /// Down to where it has the top centre (px)
    property real topEnd: 0
    /// Where the gaps in the race and the damage go, under what it has at the top left (px; the width before the scale)
    property real extraX: edge
    property real extraY: edge
    property real extraWidth: 392
    /// The in-car menu under what it has at the top right (px), or at the bottom right with 0
    property real menuTop: 0
    /// The driver's inputs stay at the bottom left, asked for or not; elsewhere they stand over the bottom's middle
    property bool inputsAtLeft: false
    /// It shows them itself
    property bool ownInputs: false
    property bool ownRadar: false
    property bool ownDamage: false
    property bool ownSplits: false
    /// It says itself what race control and the flags say, and how the pit stop goes
    property bool ownCalls: false
    property bool ownPit: false
    /// The in-car menu's panel, where a layout has to keep clear of it
    property Item menuPanel: null
    /// The in-car menu goes over the layout's own box in this corner: "right", "left" (so high as `rightTaken` or
    /// `leftTaken`), or where it finds room with neither
    property string menuOver: ""
    /// The wheel's force meter goes to the bottom right, over what the layout has there
    property bool forceAtRight: false
    /// How high what Hud.qml has under `extraY` is (px), so that the layout can go on below it
    property real extraTaken: 0

    /// The player chose something that the settings file keeps
    signal chosen(string key, var value)

    readonly property color volt: "#ccff00"
    readonly property color cyan: "#00e5ff"
    readonly property color voidInk: "#08090d"
    readonly property color plate: "#e608090d" // void at 90 %
    readonly property color deep: "#f508090d" // void at 96 %
    readonly property color titanium: "#1b1f2b"
    readonly property color slate: "#8e96aa"
    readonly property color chalk: "#f5f7fa"
    readonly property color fog: "#c5cbd8"
    readonly property color loss: "#ff2a3c"
    readonly property color hair: "#14ffffff" // white at 8 %
    // The skew of every slanted part: -12°
    readonly property real slant: Math.tan(12 * Math.PI / 180)

    function clock(hour) {
        const minutes = Math.round(hour * 60) % (24 * 60);
        return String(Math.floor(minutes / 60)).padStart(2, "0") + ":" + String(minutes % 60).padStart(2, "0");
    }
    function warmth(degrees) {
        return Math.round(day.fahrenheit ? degrees * 9 / 5 + 32 : degrees) + "°";
    }
}
