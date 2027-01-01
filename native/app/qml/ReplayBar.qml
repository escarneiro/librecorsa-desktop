pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "ui"
import "hud" as Hud
import "settings/rows.js" as Defs

// The replay's controls (the web's ReplayBar.tsx), under the picture between two black bands: play and step, the
// timeline with the laps and the highlights, the speed, whose car is followed and from where, and the way out. Its keys (Space, the
// arrows, comma, period, Tab, F, N) are SceneControls::replayKey's; the pad moves the focus along the buttons.
FocusScope {
    id: page

    // SceneControls (scene_controls.hpp)
    required property QtObject scene
    // ReplayModel (replay_model.hpp)
    required property QtObject model
    property var settings: ({})
    /// The key that leaves it
    property string exitKey
    readonly property bool narrow: width < 760
    readonly property bool hudOn: settings["hud.replayHud"] !== false
    /// A list has the keys
    readonly property bool picking: views.open || clips.visible
    /// Only a small pill in the corner, so that the car is seen whole
    property bool small: false

    readonly property var speeds: [-4, -2, -1, -0.5, -0.25, 0.25, 0.5, 1, 2, 4]
    readonly property var viewOptions: Defs.rows.camera.options
        .concat([{ id: "free", label: "Free camera", detail: "Fly anywhere around the circuit" }])
        .filter(o => scene.views.includes(o.id))
    property string freeKey: ""
    readonly property bool flown: scene.seat === "free"

    readonly property bool reeling: model.highlight >= 0
    readonly property var kindInks: ({ contact: Theme.loss, wall: Theme.caution, overtake: Theme.gain, offTrack: Theme.chalk,
        slide: Theme.cyan, fastestLap: Theme.best })
    /// Who does what in the highlight that is played
    readonly property string caption: {
        const h = reeling ? model.highlights[model.highlight] : undefined;
        if (!h)
            return "";
        const what = {
            contact: h.other !== "" ? `${h.car} and ${h.other} touch` : `${h.car} makes contact`,
            wall: `${h.car} hits the wall`,
            overtake: `${h.car} passes ${h.other}`,
            offTrack: `${h.car} runs off track`,
            slide: `${h.car} slides`,
            fastestLap: `Fastest lap: ${h.car}`
        };
        return `${model.highlight + 1}/${model.highlights.length} · ${what[h.kind]}`;
    }

    // The button that was pressed gives way to others
    onReelingChanged: if (visible && !small) {
        if (reeling && highlightsButton.activeFocus)
            skipButton.forceActiveFocus();
        else if (!reeling && (skipButton.activeFocus || stopButton.activeFocus))
            highlightsButton.forceActiveFocus();
    }

    function clock(seconds) {
        const s = Math.max(0, seconds);
        const minutes = Math.floor(s / 60);
        const rest = s - minutes * 60;
        return minutes > 0 ? `${minutes}:${rest < 10 ? "0" : ""}${rest.toFixed(1)}` : `${rest.toFixed(1)} s`;
    }

    onVisibleChanged: if (visible) {
        small = false;
        forceActiveFocus();
        Qt.callLater(() => playButton.forceActiveFocus());
    }
    onSmallChanged: if (visible)
        (small ? smallPlay : playButton).forceActiveFocus()

    FocusNav {
        root: page.small ? pill : bar
        enabled: page.visible && page.opacity > 0 && !clips.visible
        // Esc pauses
        keyboardBack: false
        onBack: page.scene.closeReplay()
    }

    component Tool: Item {
        id: tool

        property string icon
        property string label
        property real size: 36
        property bool chosen: false
        /// In a frame of its own
        property bool framed: true
        property real iconSize: 16

        signal clicked

        function press() {
            UiSounds.cue("confirm", tool);
            clicked();
        }

        width: size
        height: size
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label
        Keys.onReturnPressed: press()
        Keys.onEnterPressed: press()

        Rectangle {
            visible: tool.framed
            anchors.fill: parent
            radius: Theme.rowRadius
            color: Theme.void_
            border.width: 1
            border.color: Theme.line
        }
        PillFace {
            id: face

            radius: tool.framed ? Theme.rowRadius : Theme.nubRadius
            restInk: tool.framed && !tool.chosen ? Theme.fog : Theme.slate
            chosen: tool.chosen
            cursor: tool.activeFocus && Navigation.focusShown
            hovered: over.containsMouse
            pressed: over.pressed
        }
        Icon {
            anchors.centerIn: parent
            name: tool.icon
            size: tool.iconSize
            colour: face.ink
        }
        MouseArea {
            id: over

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: tool.press()
        }
        // What it does, once the pointer rests on it
        Rectangle {
            visible: over.containsMouse && rested.done
            anchors.horizontalCenter: parent.horizontalCenter
            y: -height - 6
            z: 1
            width: words.width + 16
            height: 24
            radius: Theme.nubRadius
            color: Theme.carbon
            border.width: 1
            border.color: Theme.keyline

            UiText {
                id: words

                anchors.centerIn: parent
                role: "body"
                size: 12
                text: tool.label
            }
            Timer {
                id: rested

                property bool done: false

                interval: 600
                running: over.containsMouse
                onRunningChanged: if (running)
                    done = false
                onTriggered: done = true
            }
        }
    }

    // The main one is always volt
    component Play: Item {
        id: play

        property real size: 44
        property real radius: Theme.rowRadius

        function press() {
            UiSounds.cue("confirm", play);
            page.model.toggle();
        }

        width: size
        height: size
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: page.model.playing ? "Pause replay" : "Play replay"
        Keys.onReturnPressed: press()
        Keys.onEnterPressed: press()

        Ring {
            partRadius: play.radius
            thickness: Theme.haloWidth
            colour: Theme.halo
            visible: play.activeFocus && Navigation.focusShown
        }
        Rectangle {
            anchors.fill: parent
            radius: play.radius
            color: pressed.pressed ? Theme.voltDim : Theme.volt
        }
        Icon {
            anchors.centerIn: parent
            name: page.model.playing ? "pause" : "play"
            size: play.size > 40 ? 20 : 16
            colour: Theme.void_
        }
        MouseArea {
            id: pressed

            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: play.press()
        }
    }

    // A small tag of the clock's line
    component Tag: Rectangle {
        property alias text: tagText.text
        property bool lit: false

        width: tagText.width + 14
        height: 20
        radius: Theme.nubRadius
        color: Theme.alpha(Theme.void_, 0.7)
        border.width: 1
        border.color: Theme.white(lit ? 0.25 : 0.1)

        Hud.Mono {
            id: tagText

            anchors.centerIn: parent
            size: 10
            color: parent.lit ? Theme.chalk : Theme.fog
        }
    }

    // As in a cinema
    Rectangle {
        width: parent.width
        height: 56
        color: "black"
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 56
        color: "black"
    }

    Hud.Glass {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 68
        width: badge.width + 32
        height: 38
        radius: height / 2

        Row {
            id: badge

            anchors.centerIn: parent
            spacing: 8

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "replay"
                size: 16
                colour: Theme.chalk
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 18
                text: "Replay"
            }
        }
    }

    Item {
        visible: page.hudOn

        ReplayHud {
            objectName: "replayHud"
            x: 12
            y: 80
            model: page.model
            speedUnit: page.scene.speedUnit
        }
    }

    Hud.Glass {
        id: pill

        objectName: "replaySmall"
        visible: page.small
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: pillRow.width + 10
        height: 46
        radius: height / 2

        Row {
            id: pillRow

            anchors.centerIn: parent
            spacing: 6

            Play {
                id: smallPlay

                size: 36
                radius: 18
            }
            Tool {
                objectName: "replayShow"
                icon: "show"
                label: "Show replay controls"
                onClicked: page.small = false
            }
            Button {
                size: "sm"
                text: "Exit"
                onClicked: page.scene.closeReplay()
            }
        }
    }

    Hud.Glass {
        id: bar

        objectName: "replayControls"
        visible: !page.small
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 76
        width: Math.min(960, parent.width - 24)
        height: controls.height + 24

        Column {
            id: controls

            x: 14
            y: 12
            width: parent.width - 28
            spacing: 10

            Item {
                width: parent.width
                height: 44

                Row {
                    id: transport

                    spacing: 6

                    Tool {
                        objectName: "replayBack"
                        anchors.verticalCenter: parent.verticalCenter
                        icon: "previous"
                        label: "Previous frame (,)"
                        onClicked: page.model.step(-1)
                    }
                    Play {
                        id: playButton

                        objectName: "replayPlay"
                        Nav.entry: true
                    }
                    Tool {
                        objectName: "replayForth"
                        anchors.verticalCenter: parent.verticalCenter
                        icon: "next"
                        label: "Next frame (.)"
                        onClicked: page.model.step(1)
                    }
                }

                Item {
                    id: times

                    x: transport.width + 12
                    width: switches.x - 12 - x
                    height: parent.height

                    Row {
                        height: 20
                        spacing: 6

                        Hud.Label {
                            objectName: "replayClock"
                            anchors.verticalCenter: parent.verticalCenter
                            size: 9
                            tracking: 0.18
                            text: page.clock(page.model.time)
                        }
                        Tag {
                            visible: page.model.minutes > 0 && !page.reeling
                            text: `Last ${page.model.minutes} min`
                        }
                        Tag {
                            objectName: "replayCaption"
                            visible: page.reeling
                            text: page.caption
                        }
                    }
                    Row {
                        visible: !page.narrow && !page.reeling && page.model.laps.length > 1
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 4

                        Repeater {
                            model: page.model.laps.slice(0, 8)

                            Tag {
                                id: lapTag

                                required property var modelData
                                required property int index

                                objectName: `replayLap${index}`
                                text: `L${modelData.lap}`
                                lit: onLap.containsMouse
                                Accessible.name: `Jump to Lap ${modelData.lap}`

                                MouseArea {
                                    id: onLap

                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.model.seek(lapTag.modelData.time)
                                }
                            }
                        }
                    }
                    Hud.Label {
                        anchors.right: parent.right
                        height: 20
                        verticalAlignment: Text.AlignVCenter
                        size: 9
                        tracking: 0.18
                        text: page.clock(page.model.length)
                    }
                    Slider {
                        id: timeline

                        objectName: "replayTimeline"
                        y: 12
                        width: parent.width
                        thickness: 8
                        hideValue: true
                        quiet: true
                        from: 0
                        to: page.model.length
                        step: 0.01
                        keyStep: 5
                        bigStep: 5
                        value: page.model.time
                        onMoved: value => page.model.seek(value)
                    }
                    Repeater {
                        model: page.model.highlights

                        Rectangle {
                            id: mark

                            required property var modelData
                            required property int index
                            readonly property bool on: page.model.highlight === index

                            objectName: `replayMark${index}`
                            visible: modelData.time >= 0 && modelData.time <= page.model.length
                            x: times.width * modelData.time / Math.max(0.001, page.model.length) - width / 2
                            anchors.verticalCenter: timeline.verticalCenter
                            width: 4
                            height: on ? 24 : 16
                            radius: 2
                            color: page.kindInks[modelData.kind]
                            border.width: 0

                            Rectangle {
                                z: -1
                                anchors.fill: parent
                                anchors.margins: -1
                                radius: 3
                                color: Theme.alpha(Theme.void_, 0.8)
                            }
                        }
                    }
                }

                Row {
                    id: switches

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12

                    Tool {
                        objectName: "replayHudSwitch"
                        icon: "hud"
                        label: page.hudOn ? "Hide replay HUD" : "Show replay HUD"
                        chosen: page.hudOn
                        onClicked: page.scene.setSettings({ "hud.replayHud": !page.hudOn })
                    }
                    Tool {
                        objectName: "replayHide"
                        icon: "hide"
                        label: "Hide replay controls"
                        onClicked: page.small = true
                    }
                }
            }

            Item {
                readonly property bool twoLines: speedBox.width + choices.width + 8 > width

                width: parent.width
                height: twoLines ? 42 + 8 + 38 : 42

                Rectangle {
                    id: speedBox

                    width: speedRow.width + 10
                    height: 42
                    radius: Theme.rowRadius
                    color: Theme.void_
                    border.width: 1
                    border.color: Theme.line

                    Row {
                        id: speedRow

                        x: 5
                        y: 5

                        Repeater {
                            model: page.narrow ? page.speeds.filter(s => Math.abs(s) < 4) : page.speeds

                            Item {
                                id: speedItem

                                required property real modelData

                                function press() {
                                    UiSounds.cue("confirm", speedItem);
                                    page.model.setSpeed(modelData);
                                }

                                objectName: `replaySpeed${modelData}`
                                width: Math.max(38, speedText.implicitWidth + 16)
                                height: 32
                                activeFocusOnTab: true
                                Nav.zone: "speed"
                                Nav.chosen: speedFace.chosen
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: speedText.text
                                Keys.onReturnPressed: press()
                                Keys.onEnterPressed: press()

                                PillFace {
                                    id: speedFace

                                    radius: Theme.nubRadius
                                    chosen: page.model.speed === speedItem.modelData
                                    cursor: speedItem.activeFocus && Navigation.focusShown
                                    hovered: onSpeed.containsMouse
                                    pressed: onSpeed.pressed
                                }
                                UiText {
                                    id: speedText

                                    anchors.centerIn: parent
                                    role: "data"
                                    size: 12
                                    color: speedFace.ink
                                    text: (speedItem.modelData < 0 ? "\u2212" : "") + `${Math.abs(speedItem.modelData)}×`
                                }
                                MouseArea {
                                    id: onSpeed

                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: speedItem.press()
                                }
                            }
                        }
                    }
                }

                Row {
                    id: choices

                    anchors.right: parent.right
                    y: parent.twoLines ? 50 : 2
                    spacing: 8

                    Rectangle {
                        objectName: "replayCars"
                        visible: page.model.cars > 1
                        width: carRow.width + 6
                        height: 38
                        radius: Theme.rowRadius
                        color: Theme.void_
                        border.width: 1
                        border.color: Theme.line

                        Row {
                            id: carRow

                            x: 3
                            y: 3

                            Tool {
                                size: 32
                                iconSize: 12
                                framed: false
                                icon: "previous"
                                label: "Previous car (Shift+Tab)"
                                onClicked: page.model.nextCar(-1)
                            }
                            Item {
                                width: Math.max(64, carName.width + 26)
                                height: 32

                                Row {
                                    id: carName

                                    anchors.centerIn: parent
                                    spacing: 6

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 4
                                        height: 12
                                        radius: 2
                                        color: page.model.car.colour ?? Theme.chalk
                                    }
                                    Hud.Mono {
                                        objectName: "replayCar"
                                        anchors.verticalCenter: parent.verticalCenter
                                        size: 12
                                        tracking: 0.06
                                        text: page.model.car.code ?? ""
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.model.nextCar(1)
                                }
                            }
                            Tool {
                                objectName: "replayNextCar"
                                size: 32
                                iconSize: 12
                                framed: false
                                icon: "next"
                                label: "Next car (Tab)"
                                onClicked: page.model.nextCar(1)
                            }
                        }
                    }
                    Select {
                        id: views

                        objectName: "replayViews"
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: 150
                        implicitHeight: 36
                        options: page.viewOptions
                        value: page.scene.seat
                        onChosen: id => page.scene.seat = id
                    }
                    Button {
                        id: skipButton

                        objectName: "replaySkip"
                        visible: page.reeling
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "primary"
                        icon: "skip"
                        text: "Skip"
                        prompt: "N"
                        onClicked: page.model.skipHighlight()
                    }
                    Button {
                        id: stopButton

                        objectName: "replayStop"
                        visible: page.reeling
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        icon: "close"
                        text: "Stop"
                        onClicked: page.model.leaveHighlights()
                    }
                    Button {
                        id: highlightsButton

                        objectName: "replayHighlights"
                        visible: !page.reeling && page.model.highlights.length > 0
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        icon: "flyingLap"
                        text: "Highlights"
                        onClicked: page.model.playHighlights()
                    }
                    Button {
                        objectName: "replayFlashback"
                        visible: page.scene.canFlashback
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "primary"
                        icon: "restart"
                        text: "Flashback"
                        prompt: "F"
                        onClicked: page.scene.flashback()
                    }
                    Tool {
                        id: clipButton

                        objectName: "replayClip"
                        visible: page.scene.clip.available && page.model.length >= 1
                        icon: "download"
                        label: "Export clip"
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: clips.open()
                    }
                    Button {
                        objectName: "replayExit"
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        text: "Exit"
                        prompt: page.exitKey
                        padPrompt: "b"
                        onClicked: page.scene.closeReplay()
                    }
                }
            }
        }
    }

    ClipDialog {
        id: clips

        objectName: "clipDialog"
        film: page.scene.clip
    }

    PromptBar {
        id: keys

        // The pad's are the bar's own
        visible: input === "keyboard" && page.width >= 640
        rule: false
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        prompts: page.flown ? [{ key: page.freeKey, label: "Free cam · " + Defs.texts.display.camera.freeCameraHint }] : [
            { key: "Space", label: "Play / pause" },
            { key: "← →", label: "Seek 5 s" },
            { key: ", .", label: "Step" },
            ...(page.model.cars > 1 ? [{ key: "Tab", label: "Switch car" }] : []),
            ...(page.scene.canFlashback ? [{ key: "F", label: "Flashback" }] : []),
            ...(page.freeKey !== "" ? [{ key: page.freeKey, label: "Free cam" }] : [])
        ]
    }
}
