pragma ComponentBehavior: Bound

import QtQuick
import "hud"
import "ui"

// A race's start and its end at the top centre (the web's StartLights.tsx): five columns of red lights, or a rolling
// start's board with its limit, the speed and 3, 2, 1; "Lights out" or "Green flag" with the reaction; and "Chequered
// flag", or why the player is out.
Item {
    id: gantry

    /// RaceModel
    required property QtObject race

    /// HudGames, where the HUD's layout has a ring for the start: the lights and the words of the start aren't shown then
    property QtObject ring: null
    readonly property var turn: ring?.countdown ?? ({})
    /// So many of the wait's last seconds are the ring's
    readonly property int waitTicks: 10

    readonly property string phase: race.phase
    readonly property bool rolls: race.rolling.limit !== undefined
    property string banner
    property bool reacted: false
    /// What `banner` goes by
    property string phaseBefore
    property bool rolledBefore: false

    implicitWidth: parts.width
    implicitHeight: parts.height

    function look() {
        if (phaseBefore === "lights" && phase === "racing")
            show("go");
        else if (rolledBefore && !rolls && phase === "racing")
            show("green");
        else if (phase === "finished" && phaseBefore === "racing")
            show("flag");
        else if (phase === "lights" || phase === "" || rolls)
            show("");
        phaseBefore = phase;
        rolledBefore = rolls;
    }
    function show(what) {
        if (what === banner)
            return;
        banner = what;
        fade.stop();
        shown.opacity = 1;
        shown.scale = 1;
        if (what !== "")
            fade.start();
    }
    onPhaseChanged: look()
    onRollsChanged: look()

    Connections {
        target: gantry.race

        function onChanged() {
            const known = gantry.race.reaction >= 0;
            if (known && !gantry.reacted)
                reactionShown.restart();
            else if (!known)
                reactionShown.stop();
            gantry.reacted = known;
        }
    }
    Timer {
        id: reactionShown

        interval: 4500
    }

    component Plate: Item {
        id: plate

        property color edge: Theme.alpha(Theme.chalk, 0.5)
        default property alias inside: held.data

        implicitWidth: held.childrenRect.width + 96
        implicitHeight: held.childrenRect.height + 40

        BoxShadow {
            anchors.fill: parent
            radius: Theme.tileRadius
            offsetY: Theme.popShadow.y
            blur: Theme.popShadow.blur
            colour: Theme.popShadow.colour
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.tileRadius
            color: Theme.alpha(Theme.void_, 0.9)
            border.width: 2
            border.color: plate.edge
        }
        Item {
            id: held

            x: 48
            y: 20
        }
    }
    component Chequers: Canvas {
        id: strip

        width: 520
        height: 60
        onPaint: {
            const c = getContext("2d");
            c.reset();
            c.beginPath();
            c.moveTo(0, 20);
            c.bezierCurveTo(90, 0, 170, 40, 260, 20);
            c.bezierCurveTo(350, 0, 430, 40, 520, 20);
            c.lineTo(520, 50);
            c.bezierCurveTo(430, 70, 350, 30, 260, 50);
            c.bezierCurveTo(170, 70, 90, 30, 0, 50);
            c.closePath();
            c.clip();
            c.fillStyle = Theme.chalk;
            c.fillRect(0, 0, 520, 60);
            c.fillStyle = Theme.void_;
            for (let x = 0; x < 52; x++)
                for (let y = x % 2; y < 6; y += 2)
                    c.fillRect(x * 10, y * 10, 10, 10);
        }

        transform: Translate {
            id: sway
        }
        SequentialAnimation {
            running: strip.visible
            loops: Animation.Infinite

            NumberAnimation { target: sway; property: "y"; to: -6; duration: 1200; easing.type: Easing.InOutQuad }
            NumberAnimation { target: sway; property: "y"; to: 0; duration: 1200; easing.type: Easing.InOutQuad }
        }
    }
    component Sign: Rectangle {
        width: 76
        height: 76
        radius: 38
        color: Theme.chalk
        border.width: 6
        border.color: Theme.crimson

        Text {
            anchors.centerIn: parent
            text: gantry.race.rolling.limit ?? ""
            font.family: Theme.sans
            font.pixelSize: (gantry.race.rolling.limit ?? 0) >= 100 ? 26 : 32
            font.weight: 900
            font.variableAxes: ({ "wght": 900 })
            color: Theme.void_
        }
    }

    Column {
        id: parts

        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 8

        // After qualifying the grid is read first
        Row {
            objectName: "raceStartsIn"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: gantry.phase === "lights" && gantry.race.startsIn > (gantry.ring ? gantry.waitTicks : 0)
            bottomPadding: 4
            spacing: 8

            UiText {
                role: "disp"
                size: 30
                text: "Race starts in"
            }
            UiText {
                role: "data"
                size: 30
                lineHeightFactor: 0.95
                text: gantry.race.startsIn
            }
        }
        // The five
        Rectangle {
            objectName: "startLights"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: gantry.phase === "lights" && !gantry.ring
            width: columns.width + 32
            height: columns.height + 28
            radius: Theme.tileRadius
            color: Theme.alpha(Theme.void_, 0.84)
            border.width: 1
            border.color: Theme.alpha(Theme.chalk, 0.1)

            Row {
                id: columns

                x: 16
                y: 14
                spacing: 12

                Repeater {
                    model: 5

                    Rectangle {
                        id: column

                        required property int index
                        readonly property bool lit: index < gantry.race.lights

                        width: 60
                        height: 110
                        radius: Theme.rowRadius
                        color: Theme.well
                        border.width: 1
                        border.color: Theme.titanium

                        Repeater {
                            model: 2

                            Item {
                                required property int index

                                x: 10
                                y: 10 + index * 50
                                width: 40
                                height: 40

                                BoxShadow {
                                    anchors.fill: parent
                                    visible: column.lit
                                    radius: 20
                                    blur: 22
                                    colour: Theme.crimson
                                }
                                Rectangle {
                                    anchors.fill: parent
                                    radius: 20
                                    color: column.lit ? Theme.crimson : "#210c12"
                                }
                            }
                        }
                    }
                }
            }
        }

        // Up to a rolling start's green flag
        Column {
            objectName: "rollingBoard"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: gantry.rolls
            spacing: 8

            Row {
                spacing: 16

                Sign {
                    anchors.verticalCenter: parent.verticalCenter
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 320
                    spacing: 8

                    Column {
                        width: parent.width

                        Rectangle {
                            width: parent.width
                            height: 31
                            color: Theme.caution

                            UiText {
                                objectName: "rollingHeadline"
                                anchors.centerIn: parent
                                size: 15
                                weight: 800
                                tracking: 0.05
                                font.capitalization: Font.AllUppercase
                                color: Theme.void_
                                text: gantry.race.rolling.headline ?? ""
                            }
                        }
                        Rectangle {
                            width: parent.width
                            height: 28
                            color: Theme.alpha(Theme.titanium, 0.95)

                            UiText {
                                objectName: "rollingLine"
                                anchors.centerIn: parent
                                size: 13
                                weight: 600
                                tracking: 0.07
                                font.capitalization: Font.AllUppercase
                                color: Theme.chalk
                                text: gantry.race.rolling.line ?? ""
                            }
                        }
                    }
                    Rectangle {
                        id: gauge

                        readonly property real filled: gantry.race.rolling.filled ?? 0

                        width: parent.width
                        height: 40
                        color: Theme.alpha(Theme.void_, 0.78)

                        Rectangle {
                            width: parent.width * gauge.filled
                            height: parent.height
                            color: ({ slow: Theme.caution, hold: Qt.tint(Theme.gain, Theme.alpha(Theme.void_, 0.26)), fast: Theme.loss })[gantry.race.rolling.zone] ?? Theme.caution
                        }
                        Rectangle {
                            x: parent.width * (gantry.race.rolling.mark ?? 0)
                            width: 2
                            height: parent.height
                            color: Theme.alpha(Theme.chalk, 0.55)
                        }
                        Rectangle {
                            anchors.fill: parent
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.alpha("white", 0.15)
                        }
                        UiText {
                            id: speed

                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            role: "data"
                            size: 22
                            lineHeightFactor: 1
                            color: gauge.filled >= 0.44 ? Theme.void_ : Theme.chalk
                            text: gantry.race.rolling.speed ?? ""
                        }
                        UiText {
                            anchors.left: speed.right
                            anchors.leftMargin: 6
                            anchors.baseline: speed.baseline
                            size: 11
                            weight: 700
                            opacity: 0.75
                            font.capitalization: Font.AllUppercase
                            color: speed.color
                            text: gantry.race.rolling.unit ?? ""
                        }
                        Rectangle {
                            readonly property bool dark: gauge.filled >= 0.9

                            anchors.right: parent.right
                            anchors.rightMargin: 28
                            anchors.verticalCenter: parent.verticalCenter
                            visible: gantry.race.rolling.limited === true
                            width: 32
                            height: 14
                            radius: 2
                            color: dark ? Theme.alpha(Theme.void_, 0.18) : Theme.alpha(Theme.info, 0.2)

                            UiText {
                                anchors.centerIn: parent
                                size: 9
                                weight: 700
                                tracking: 0.08
                                color: parent.dark ? Theme.void_ : Theme.info
                                text: "LIM"
                            }
                        }
                    }
                }
                Sign {
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Rectangle {
                id: count

                readonly property int still: gantry.race.rolling.count ?? 0

                objectName: "rollingCount"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: still > 0
                width: counted.width + 48
                height: 54
                color: Theme.alpha(Theme.void_, 0.86)

                Rectangle {
                    width: parent.width
                    height: 2
                    color: Theme.caution
                }
                Row {
                    id: counted

                    anchors.centerIn: parent
                    spacing: 12

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Repeater {
                            model: 3

                            Rectangle {
                                required property int index
                                readonly property bool lit: index < 4 - count.still

                                width: 14
                                height: 14
                                radius: 7
                                color: lit ? Theme.caution : Qt.tint(Theme.void_, Theme.alpha(Theme.caution, 0.16))
                                border.width: lit ? 0 : 1
                                border.color: Theme.alpha(Theme.caution, 0.35)
                            }
                        }
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 36
                        lineHeightFactor: 1
                        color: Theme.caution
                        text: count.still
                    }
                }
            }
        }

        StartRing {
            objectName: "startRing"
            anchors.horizontalCenter: parent.horizontalCenter
            turn: gantry.turn
        }

        // What has just happened, for a moment
        Item {
            id: shown

            objectName: "startBanner"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: gantry.banner !== ""
            width: childrenRect.width
            height: childrenRect.height

            SequentialAnimation {
                id: fade

                onFinished: gantry.banner = ""

                PauseAnimation { duration: 1200 }
                ParallelAnimation {
                    NumberAnimation { target: shown; property: "opacity"; to: 0; duration: 800; easing.type: Easing.OutQuad }
                    NumberAnimation { target: shown; property: "scale"; to: 1.08; duration: 800; easing.type: Easing.OutQuad }
                }
            }

            Plate {
                visible: gantry.banner === "go" && !gantry.ring

                Column {
                    spacing: 14

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8

                        Repeater {
                            model: 5

                            Rectangle {
                                width: 14
                                height: 14
                                radius: 7
                                color: Theme.titanium
                            }
                        }
                    }
                    UiText {
                        role: "disp"
                        size: 72
                        text: "Lights out"
                    }
                }
            }
            Plate {
                visible: gantry.banner === "green" && !gantry.ring
                edge: Theme.alpha(Theme.gain, 0.65)

                UiText {
                    role: "disp"
                    size: 72
                    color: Theme.gain
                    text: "Green flag"
                }
            }
            Plate {
                visible: gantry.banner === "flag" && gantry.race.out.title !== undefined
                edge: Theme.alpha(Theme.loss, 0.7)

                Column {
                    spacing: 6

                    UiText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        role: "disp"
                        size: 58
                        color: Theme.loss
                        text: gantry.race.out.title ?? ""
                    }
                    UiText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: text !== ""
                        role: "title"
                        size: 18
                        tracking: 0.06
                        text: gantry.race.out.why ?? ""
                    }
                }
            }
            Column {
                visible: gantry.banner === "flag" && gantry.race.out.title === undefined
                spacing: 14

                Chequers {}
                Plate {
                    anchors.horizontalCenter: parent.horizontalCenter

                    UiText {
                        role: "disp"
                        size: 64
                        text: "Chequered flag"
                    }
                }
                Chequers {}
            }
        }

        // How long it took the player to answer the lights
        Rectangle {
            objectName: "reactionTime"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: reactionShown.running && gantry.phase === "racing"
            width: reaction.width + 32
            height: 40
            radius: Theme.rowRadius
            color: Theme.alpha(Theme.void_, 0.84)
            border.width: 1
            border.color: Theme.alpha(Theme.chalk, 0.1)

            Row {
                id: reaction

                anchors.centerIn: parent
                spacing: 7

                UiText {
                    role: "disp"
                    size: 22
                    text: "Reaction"
                }
                UiText {
                    role: "data"
                    size: 22
                    lineHeightFactor: 0.95
                    color: Theme.volt
                    text: gantry.race.reaction
                }
                UiText {
                    role: "disp"
                    size: 22
                    text: "ms"
                }
            }
        }
    }
}
