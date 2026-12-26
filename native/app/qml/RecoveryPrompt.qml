import QtQuick
import LibreCorsa.Native
import "ui"

// The car can't go on: why, and the way out, a tow to the pits (the web's RecoveryPrompt.tsx). Its control is held, or
// the button here pressed; under way it is counted down. Shown with the HUD hidden too, as the player would have a car
// that does nothing. `recovery` is HudModel's.
Item {
    id: prompt

    required property var recovery
    /// ControlBindings
    required property QtObject bindings
    /// Without the explanation
    property bool slim: false

    signal towAsked

    readonly property bool alarm: recovery.alarm === true
    readonly property color ring: alarm ? Theme.alpha(Theme.loss, 0.7) : Theme.alpha(Theme.caution, 0.6)
    readonly property bool byPad: Navigation.prompts !== "keyboard"
    readonly property var standard: ["a", "b", "x", "y", "lb", "rb", "lt", "rt", "view", "menu", "l3", "r3",
                                     "dpad-up", "dpad-down", "dpad-left", "dpad-right"]
    function keyOf(action) {
        return (bindings.keys[action] ?? [])[0] ?? "";
    }
    function glyphOf(button) {
        return button >= 0 ? standard[button] ?? "" : "";
    }

    visible: recovery.title !== undefined
    width: content.width + (slim ? 16 : 22)
    height: content.height + (slim ? 8 : 12)

    component Control: Item {
        property string key
        property string glyph

        anchors.verticalCenter: parent.verticalCenter
        visible: key !== "" || glyph !== ""
        implicitWidth: glyph !== "" ? sign.implicitWidth : cap.implicitWidth
        implicitHeight: 22

        PadGlyph {
            id: sign

            visible: parent.glyph !== ""
            button: parent.glyph !== "" ? parent.glyph : "a"
            family: Navigation.family
        }
        KeyCap {
            id: cap

            visible: parent.glyph === ""
            text: parent.key
        }
    }

    BoxShadow {
        anchors.fill: parent
        radius: Theme.rowRadius
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.rowRadius
        color: Theme.alpha(Theme.void_, 0.84)
        border.width: 1
        border.color: prompt.ring
    }
    Column {
        id: content

        anchors.centerIn: parent
        spacing: prompt.slim ? 4 : 6

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: prompt.slim ? 6 : 8

            Badge {
                anchors.verticalCenter: parent.verticalCenter
                tone: prompt.alarm ? "bad" : "warn"
                variant: "solid"
                size: "sm"
                icon: prompt.recovery.towed ? "garage" : "warning"
                text: prompt.recovery.title ?? ""
            }
            UiText {
                objectName: "recoveryDetail"
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== "" && (!prompt.slim || prompt.recovery.towed === true)
                role: "hudLbl"
                color: Theme.fog
                text: prompt.recovery.detail ?? ""
            }
        }
        // How to start it again
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: prompt.recovery.stalled === true
            spacing: 6

            component Word: UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "title"
                size: 16
                color: Theme.loss
                font.capitalization: Font.AllUppercase
            }

            Word {
                text: "Stalled \u00b7 hold"
            }
            Word {
                visible: !clutch.visible
                text: "clutch"
            }
            Control {
                id: clutch

                key: prompt.byPad ? "" : prompt.keyOf("clutch")
            }
            Word {
                text: neutral.visible ? "or" : "or N"
            }
            Control {
                id: neutral

                key: prompt.byPad ? "" : prompt.keyOf("neutral")
                glyph: prompt.byPad ? prompt.glyphOf(prompt.bindings.padButtons.neutral) : ""
            }
        }
        Rectangle {
            id: tow

            objectName: "towButton"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: (prompt.recovery.tow ?? "") !== ""
            width: towRow.width + 32
            height: 36
            radius: height / 2
            color: over.containsMouse ? Theme.line : Theme.titanium
            border.width: 1
            border.color: Theme.line

            Row {
                id: towRow

                anchors.centerIn: parent
                spacing: 8

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: held.visible
                    role: "data"
                    size: 10
                    opacity: 0.8
                    font.capitalization: Font.AllUppercase
                    text: "Hold"
                }
                Control {
                    id: held

                    // Restart's, where the tow has no button of its own
                    readonly property int button: prompt.bindings.padButtons.towToPit >= 0 ? prompt.bindings.padButtons.towToPit
                                                                                            : prompt.bindings.padButtons.restart ?? -1

                    key: prompt.byPad ? "" : prompt.keyOf("towToPit")
                    glyph: prompt.byPad ? prompt.glyphOf(button) : ""
                }
                UiText {
                    objectName: "towLabel"
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14
                    weight: 600
                    text: prompt.recovery.tow ?? ""
                }
            }
            MouseArea {
                id: over

                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: prompt.towAsked()
            }
            // Filled as it is held
            Rectangle {
                x: 14
                anchors.bottom: parent.bottom
                width: (parent.width - 28) * Math.min(1, Math.max(0, prompt.recovery.hold ?? 0))
                height: 2
                radius: 1
                color: Theme.volt
            }
        }
    }
}
