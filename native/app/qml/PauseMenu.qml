import QtQuick
import LibreCorsa.Native

// The pause menu while the live car stands: the web version's actions for a drive alone or a race (PauseMenu.tsx) as
// far as they are ported: Resume, Grid start or Restart race, End qualifying, Race settings in a race, Garage, Conditions and Settings
// (their screens over it), and Main menu back to the title screen. In the HUD's hard style: plates,
// no radius, the highlighted item in volt. Mouse, keys (↑ ↓, Enter, Esc) and a gamepad's D-pad, ✕ and ○ work it
// (SceneControls).
Item {
    id: menu

    required property QtObject scene

    // Its keys are the scene's (SceneControls), not a panel button's that kept the focus: Space would press it
    onVisibleChanged: if (visible)
        forceActiveFocus()

    readonly property color volt: "#ccff00"
    readonly property color voidInk: "#08090d"
    readonly property color plate: "#e608090d"
    readonly property color slate: "#8e96aa"
    readonly property color chalk: "#f5f7fa"

    FontLoader {
        id: mono
        source: "qrc:/fonts/geist-mono.woff2"
    }
    FontLoader {
        id: display
        source: "qrc:/fonts/chakra-petch-700-italic.woff2"
    }

    // The game behind it, dimmed; a click there does nothing
    Rectangle {
        anchors.fill: parent
        color: "#9908090d"
        MouseArea {
            anchors.fill: parent
        }
    }

    CareerPausePanel {
        id: round

        x: box.x + box.width + 16
        y: box.y
        width: implicitWidth
        height: implicitHeight
        round: menu.scene.careerRound
    }
    Rectangle {
        id: box
        anchors.verticalCenter: parent.verticalCenter
        x: (parent.width - width - (round.visible ? round.width + 16 : 0)) / 2
        width: 360
        height: column.height + 40
        color: menu.plate

        Column {
            id: column
            x: 20
            y: 20
            width: parent.width - 40
            spacing: 6

            Text {
                text: "PAUSED"
                font.family: display.name
                font.pixelSize: 34
                font.bold: true
                font.italic: true
                color: menu.chalk
                bottomPadding: menu.scene.racing ? 0 : 10
            }
            // Where the race is
            Row {
                visible: menu.scene.racing
                bottomPadding: 10
                spacing: 12

                Repeater {
                    model: [menu.scene.race.lapLine, menu.scene.race.placeLine]

                    Text {
                        required property int index
                        required property string modelData

                        objectName: "pauseRace" + index
                        text: modelData
                        font.family: mono.name
                        font.pixelSize: 14
                        font.bold: true
                        color: index === 1 ? menu.chalk : menu.slate
                    }
                }
            }
            Repeater {
                model: menu.scene.menuItems
                Rectangle {
                    required property int index
                    required property string modelData
                    readonly property bool chosen: menu.scene.menuChoice === index
                    objectName: "pauseItem" + index
                    width: column.width
                    height: 44
                    color: chosen ? menu.volt : "#1b1f2b"
                    // What a round's restart costs
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        visible: parent.modelData === "Restart race" && menu.scene.careerRound.left !== undefined
                        text: "MULLIGANS LEFT: " + menu.scene.careerRound.left
                        font.family: mono.name
                        font.pixelSize: 10
                        font.bold: true
                        color: parent.chosen ? menu.voidInk : menu.slate
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 16
                        text: parent.modelData.toUpperCase()
                        font.family: display.name
                        font.pixelSize: 20
                        font.bold: true
                        font.italic: true
                        color: parent.chosen ? menu.voidInk : menu.chalk
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: {
                            if (!parent.chosen)
                                UiSounds.cue("move", parent);
                            menu.scene.menuChoice = parent.index;
                        }
                        onClicked: menu.scene.chooseAt(parent.index)
                    }
                }
            }
            // The prompts: Move, Select, Resume
            Text {
                topPadding: 10
                text: "↑ ↓ MOVE   ENTER ✕ SELECT   ESC ○ RESUME"
                font.family: mono.name
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 1.6
                color: menu.slate
            }
        }
    }
}
