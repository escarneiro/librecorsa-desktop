import QtQuick
import LibreCorsa.Native

// The one button (the web's Button.tsx): `primary` (the screen's main action), `secondary`, `ghost` and `danger`,
// in `lg` 52, `md` 44 and `sm` 36 pills. Greyed out with a `reason` it stays reachable; `loading` swaps the label for
// three dots and ignores presses.
Item {
    id: button

    property string variant: "secondary"
    property string size: "md"
    property string text
    /// A lucide icon before the label (Icon.qml)
    property string icon
    /// A key cap inside on the left
    property string prompt
    /// A controller button (PadGlyph) in the key cap's place while a pad is in use
    property string padPrompt
    property bool loading: false
    /// What it sounds like: "start" for a race's
    property string sound: "confirm"
    /// Why it can't be used now; it stays reachable and says so
    property string reason
    /// Shows the cursor without the focus (the kit)
    property bool forceCursor: false

    signal clicked

    readonly property var sizes: ({
            lg: { height: 52, padding: 26, gap: 12, label: 20, promptPadding: 10, icon: 20 },
            md: { height: 44, padding: 20, gap: 10, label: 16, promptPadding: 8, icon: 20 },
            sm: { height: 36, padding: 16, gap: 8, label: 14, promptPadding: 6, icon: 16 }
        })
    readonly property var metrics: sizes[size] || sizes.md
    readonly property bool padShown: padPrompt !== "" && Navigation.mode === "pad"
    readonly property bool promptShown: prompt !== "" || padShown
    readonly property bool cursor: activeFocus || forceCursor
    readonly property bool withReason: reason !== ""
    readonly property bool inert: loading || withReason || !enabled

    function press() {
        UiSounds.cue(inert ? "refuse" : button.sound, button);
        if (!inert)
            clicked();
    }

    implicitHeight: metrics.height
    implicitWidth: (promptShown ? metrics.promptPadding : metrics.padding) + content.implicitWidth + metrics.padding
    activeFocusOnTab: true
    opacity: !enabled && variant !== "primary" && !withReason ? 0.4 : 1
    scale: mouse.pressed && enabled && !withReason ? 0.98 : 1

    Behavior on scale {
        NumberAnimation {
            duration: Theme.stateMs
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.ease
        }
    }

    Keys.onReturnPressed: press()
    Keys.onEnterPressed: press()
    Keys.onSpacePressed: press()

    ButtonFace {
        id: face

        variant: button.variant
        cursor: button.cursor
        outlineShown: button.forceCursor || Navigation.focusShown
        hovered: mouse.containsMouse
        pressed: mouse.pressed
        disabled: !button.enabled
        withReason: button.withReason
    }

    Row {
        id: content

        readonly property string padName: button.padShown ? button.padPrompt : ""

        // In the middle where the button is wider than what it says
        x: (button.promptShown ? button.metrics.promptPadding : button.metrics.padding) + Math.max(0, (button.width - button.implicitWidth) / 2)
        anchors.verticalCenter: parent.verticalCenter
        spacing: button.metrics.gap

        KeyCap {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.prompt !== "" && !button.padShown
            text: button.prompt
            textSize: 10
            sidePadding: 6
        }
        PadGlyph {
            anchors.verticalCenter: parent.verticalCenter
            visible: content.padName !== ""
            // Its own `button` would hide the button's id here
            button: content.padName
            family: Navigation.family
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            opacity: button.loading ? 0 : 1

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: button.icon !== ""
                name: button.icon
                size: button.metrics.icon
                colour: face.ink
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "title"
                size: button.metrics.label
                lineHeightFactor: 1
                rightPadding: 2
                color: face.ink
                text: button.text
            }
        }
    }

    LoadingDots {
        anchors.centerIn: parent
        visible: button.loading
        colour: face.ink
    }

    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: button.withReason ? Qt.ForbiddenCursor : Qt.PointingHandCursor
        onClicked: button.press()
    }
}
