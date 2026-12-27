import QtQuick
import LibreCorsa.Native

// A rail's main action (the web's HeroAction in menu-shell.tsx): a volt disc with the play mark, the label in display
// type and a line under it, and the key that starts it on the right; the cursor fills it volt and turns the disc
// over. `hero` on the title screen, `slim` at the top of the slim rail beside a panel.
Item {
    id: hero

    property string label
    property string detail
    property string size: "hero"

    /// What it sounds like: "start" for Drive
    property string sound: "confirm"

    signal clicked

    function press() {
        UiSounds.cue(hero.sound, hero);
        clicked();
    }

    readonly property var sizes: ({
            hero: { minHeight: 88, gap: 18, radius: Theme.cardRadius, padStart: 14, padEnd: 20, padY: 12, disc: 56, icon: 20, label: 44, detail: true, prompt: true },
            slim: { minHeight: 52, gap: 12, radius: Theme.rowRadius, padStart: 12, padEnd: 12, padY: 0, disc: 32, icon: 16, label: 24, detail: false, prompt: false }
        })
    readonly property var metrics: sizes[size] || sizes.hero
    readonly property bool slim: size === "slim"
    readonly property bool cursor: activeFocus
    readonly property bool pad: Navigation.mode === "pad"

    implicitHeight: Math.max(metrics.minHeight, words.height + 2 * metrics.padY)
    activeFocusOnTab: true

    Keys.onReturnPressed: press()
    Keys.onEnterPressed: press()
    Keys.onSpacePressed: press()

    Ring {
        partRadius: hero.metrics.radius
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: hero.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: hero.metrics.radius
        color: hero.cursor ? (mouse.pressed ? Theme.voltDim : Theme.volt)
             : mouse.pressed ? Theme.voltDim
             : hero.slim ? (mouse.containsMouse ? Theme.white(0.04) : "transparent")
             : mouse.containsMouse ? Theme.alpha(Theme.volt, 0.10) : Theme.alpha(Theme.volt, 0.06)

        Behavior on color {
            enabled: Navigation.mode === "pointer"
            ColorAnimation {
                duration: Theme.stateMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
    // inset 2 px volt at 40 %, gone under the cursor (the slim one has none: only its disc is volt)
    Rectangle {
        anchors.fill: parent
        radius: hero.metrics.radius
        color: "transparent"
        border.width: 2
        border.color: Theme.alpha(Theme.volt, 0.4)
        visible: !hero.cursor && !hero.slim
    }

    Rectangle {
        id: disc

        x: hero.metrics.padStart
        anchors.verticalCenter: parent.verticalCenter
        width: hero.metrics.disc
        height: width
        radius: width / 2
        color: hero.cursor ? Theme.void_ : Theme.volt

        Icon {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 1
            name: "play"
            size: hero.metrics.icon
            colour: hero.cursor ? Theme.volt : Theme.void_
        }
    }

    Column {
        id: words

        x: disc.x + disc.width + hero.metrics.gap
        anchors.verticalCenter: parent.verticalCenter
        width: (prompt.visible ? prompt.x - hero.metrics.gap : hero.width - hero.metrics.padEnd) - x
        spacing: 4

        UiText {
            width: parent.width
            role: "disp"
            size: hero.metrics.label
            lineHeightFactor: 1
            elide: Text.ElideRight
            color: hero.cursor ? Theme.void_ : Theme.chalk
            text: hero.label
        }
        UiText {
            width: parent.width
            visible: hero.metrics.detail && hero.detail !== ""
            role: "rowLabel"
            size: 14
            lineHeightFactor: 1.5
            elide: Text.ElideRight
            color: hero.cursor ? Theme.alpha(Theme.void_, 0.75) : Theme.fog
            text: hero.detail
        }
    }

    Item {
        id: prompt

        x: hero.width - hero.metrics.padEnd - width
        anchors.verticalCenter: parent.verticalCenter
        width: hero.pad ? glyph.width : key.width
        height: hero.pad ? glyph.height : key.height
        visible: hero.metrics.prompt

        KeyCap {
            id: key

            visible: !hero.pad
            text: "Enter"
        }
        PadGlyph {
            id: glyph

            visible: hero.pad
            button: "a"
            family: Navigation.family
        }
    }

    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: hero.press()
    }
}
