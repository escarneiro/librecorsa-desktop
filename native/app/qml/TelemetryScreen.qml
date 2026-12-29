pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "ui"

// Two of the player's laps against each other over the distance (the web's LapTelemetryView): the pedals, speed, gear,
// steering and time as lines, where on the circuit time was won and lost, the sectors, and what stands out. The
// pointer, or left and right on the charts, looks at one place in all of them.
PauseScreen {
    id: screen

    required property QtObject scene
    property string circuit
    readonly property QtObject model: scene.telemetry
    readonly property var page: model.page
    readonly property bool some: page.channels !== undefined
    readonly property var at: model.at
    readonly property bool looks: at.place !== undefined
    readonly property var inks: ({
        volt: Theme.volt, info: Theme.info, caution: Theme.caution, brake: Theme.brake, throttle: Theme.throttle, best: Theme.best,
        pink: Theme.pink, slate: Theme.slate, gain: Theme.gain, loss: Theme.loss, line: Theme.line
    })
    /// The channels' drawing, which is stretched to the room there is
    readonly property real drawn: 720

    function openLaps() {
        scene.openTelemetry();
        open();
    }

    title: "Lap telemetry"
    closeName: "telemetryClose"
    firstZone: "telemetry"
    prompts: some ? [{ action: "move", label: "Move" }, { action: "adjust", label: "Along the lap" }, { action: "back", label: "Back" }] : [{ action: "back", label: "Back" }]
    onClosed: model.close()

    component Mono: UiText {
        role: "mono"
        size: 11
        lineHeightFactor: 1.2
    }
    // A lap's line and time
    component Legend: Row {
        id: legend

        property bool dashed: false
        property color ink
        property string words

        spacing: 6

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Repeater {
                model: legend.dashed ? 3 : 1

                Rectangle {
                    width: legend.dashed ? 4 : 16
                    height: 2
                    color: legend.ink
                }
            }
        }
        Mono {
            color: legend.ink
            text: legend.words
        }
    }

    UiText {
        width: parent.width
        role: "hint"
        text: screen.circuit + (screen.some ? " · Reference lap (dashed) vs compared lap (solid) · Point at any channel to inspect" : "")
        visible: text !== ""
    }
    Well {
        width: parent.width
        height: 120
        visible: !screen.some

        UiText {
            objectName: "telemetryEmpty"
            anchors.centerIn: parent
            role: "body"
            color: Theme.slate
            text: "Complete a lap to inspect telemetry."
        }
    }

    Column {
        width: parent.width
        spacing: 12
        visible: screen.some
        Nav.zone: "telemetry"

        Item {
            width: parent.width
            height: 40

            Row {
                id: pickers

                visible: screen.model.laps.length > 1
                spacing: 10

                Select {
                    objectName: "telemetryReference"
                    width: 260
                    options: screen.model.laps
                    value: screen.model.reference
                    onChosen: id => screen.model.reference = id
                }
                Select {
                    objectName: "telemetryCompared"
                    width: 260
                    options: screen.model.laps
                    value: screen.model.compared
                    onChosen: id => screen.model.compared = id
                }
            }
            Legend {
                visible: !pickers.visible
                anchors.verticalCenter: parent.verticalCenter
                dashed: true
                ink: Theme.volt
                words: screen.model.laps.length > 0 ? screen.model.laps[0].label : ""
            }
            Badge {
                x: pickers.visible ? pickers.width + 10 : 260
                anchors.verticalCenter: parent.verticalCenter
                tone: screen.page.good ? "good" : "warn"
                text: screen.page.delta || ""
            }
        }
        Item {
            width: parent.width
            height: 16

            Row {
                spacing: 12

                Legend {
                    dashed: true
                    ink: Theme.volt
                    words: "Reference: " + (screen.some ? screen.page.times[0] : "")
                }
                Legend {
                    ink: Theme.info
                    words: "Compared: " + (screen.some ? screen.page.times[1] : "")
                }
            }
            Mono {
                objectName: "telemetryPlace"
                anchors.right: parent.right
                color: Theme.chalk
                text: screen.looks ? screen.at.place + " · " + screen.at.delta : ""
            }
        }

        Row {
            width: parent.width
            spacing: 12

            // The channels under each other, one cursor through all
            FocusScope {
                id: charts

                property int repeats: 0
                property int lastKey: 0
                property real lastAt: 0
                /// Where the pointer rests, in the window: the page moving under it isn't the pointer's doing
                property point rests: Qt.point(-1, -1)
                property bool byPointer: false

                objectName: "telemetryCharts"
                width: parent.width - side.width - parent.spacing
                height: stack.height + 2
                activeFocusOnTab: true
                Nav.entry: true
                Accessible.role: Accessible.Chart
                Accessible.name: "Both laps over the distance"
                Keys.onPressed: event => {
                    if (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                        return;
                    event.accepted = true;
                    // A pad's repeats come as presses of their own, 110 ms apart
                    const now = Date.now();
                    repeats = event.isAutoRepeat || (event.key === lastKey && now - lastAt < 160) ? repeats + 1 : 0;
                    lastKey = event.key;
                    lastAt = now;
                    byPointer = false;
                    const step = (event.modifiers & Qt.ShiftModifier) || repeats >= 6 ? 5 : 1;
                    const last = screen.model.lastPlace;
                    const from = screen.model.cursor;
                    if (event.key === Qt.Key_Right)
                        screen.model.cursor = from < 0 ? 0 : Math.min(last, from + step);
                    else
                        screen.model.cursor = from < 0 ? last : Math.max(0, from - step);
                }

                Ring {
                    partRadius: Theme.rowRadius
                    thickness: Theme.haloWidth
                    colour: Theme.halo
                    visible: charts.activeFocus
                }
                Well {
                    anchors.fill: parent
                    border.color: charts.activeFocus ? Theme.volt : Theme.line
                }
                Column {
                    id: stack

                    x: 1
                    y: 1
                    width: parent.width - 2

                    Repeater {
                        model: screen.some ? screen.page.channels : []

                        Column {
                            id: channel

                            required property int index
                            required property var modelData
                            readonly property real stretch: width / screen.drawn

                            objectName: "telemetryChannel"
                            width: stack.width

                            Item {
                                width: parent.width
                                height: 24

                                Rectangle {
                                    visible: channel.index > 0
                                    width: parent.width
                                    height: 1
                                    color: Theme.line
                                }
                                Row {
                                    x: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4

                                    UiText {
                                        size: 11
                                        weight: 600
                                        lineHeightFactor: 1.2
                                        color: Theme.chalk
                                        text: channel.modelData.title
                                    }
                                    UiText {
                                        size: 11
                                        weight: 600
                                        lineHeightFactor: 1.2
                                        color: Theme.slate
                                        text: "[" + channel.modelData.unit + "]"
                                    }
                                }
                                Row {
                                    anchors.right: parent.right
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 12
                                    visible: screen.looks

                                    Repeater {
                                        model: screen.looks ? screen.at.values[channel.index] : []

                                        Mono {
                                            required property int index
                                            required property string modelData

                                            color: screen.inks[channel.modelData.inks[index]]
                                            text: (index === 0 ? "Reference: " : "Compared: ") + modelData
                                        }
                                    }
                                }
                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: 1
                                    color: Theme.white(0.05)
                                }
                            }
                            Item {
                                width: parent.width
                                height: 84

                                TelemetryItem {
                                    anchors.fill: parent
                                    model: screen.model
                                    channel: channel.index
                                    inks: screen.inks
                                }
                                Repeater {
                                    model: channel.modelData.ticks

                                    Mono {
                                        required property var modelData

                                        x: 37 * channel.stretch - width
                                        y: modelData.y - height / 2
                                        color: Theme.slate
                                        text: modelData.label
                                    }
                                }
                                Rectangle {
                                    visible: screen.looks
                                    x: (screen.at.x || 0) * channel.stretch - 0.5
                                    y: 8
                                    width: 1
                                    height: 66
                                    color: Theme.alpha(Theme.chalk, 0.65)
                                }
                            }
                        }
                    }
                    Item {
                        width: parent.width
                        height: 24

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                        Repeater {
                            model: screen.some ? screen.page.foot : []

                            Mono {
                                required property int index
                                required property string modelData

                                x: 10 + (parent.width - 20 - width) * index / 3
                                anchors.verticalCenter: parent.verticalCenter
                                color: Theme.slate
                                text: modelData
                            }
                        }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.NoButton
                    cursorShape: Qt.CrossCursor
                    onPositionChanged: mouse => {
                        const at = mapToItem(null, mouse.x, mouse.y);
                        if (at.x === charts.rests.x && at.y === charts.rests.y)
                            return;
                        charts.rests = at;
                        charts.byPointer = true;
                        screen.model.cursor = screen.model.placeAt((mouse.x - 1) / stack.width * screen.drawn);
                    }
                    onEntered: {
                        const at = mapToItem(null, mouseX, mouseY);
                        if (charts.rests.x < 0)
                            charts.rests = at;
                    }
                    onExited: {
                        if (charts.byPointer)
                            screen.model.cursor = -1;
                    }
                }
            }

            Column {
                id: side

                width: 224
                spacing: 10

                // Where on the circuit
                Well {
                    width: parent.width
                    height: mapParts.height + 20

                    Column {
                        id: mapParts

                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 6

                        Item {
                            width: parent.width
                            height: 14

                            Heading {
                                text: "Driving line"
                            }
                            Row {
                                anchors.right: parent.right
                                spacing: 4

                                Mono {
                                    color: Theme.slate
                                    text: "S/F"
                                }
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 8
                                    height: 8
                                    color: Theme.chalk
                                    border.width: 1
                                    border.color: Theme.void_
                                }
                            }
                        }
                        Item {
                            id: map

                            readonly property real k: width / 200

                            width: parent.width
                            height: (screen.page.mapHeight || 0) * k

                            TelemetryItem {
                                anchors.fill: parent
                                model: screen.model
                                channel: -1
                                inks: screen.inks
                            }
                            Rectangle {
                                x: ((screen.page.start || Qt.point(0, 0)).x - 3) * map.k
                                y: ((screen.page.start || Qt.point(0, 0)).y - 3) * map.k
                                width: 6 * map.k
                                height: width
                                color: Theme.chalk
                                border.width: 1
                                border.color: Theme.void_
                            }
                            Rectangle {
                                visible: screen.looks
                                x: (screen.at.map || Qt.point(0, 0)).x * map.k - width / 2
                                y: (screen.at.map || Qt.point(0, 0)).y * map.k - height / 2
                                width: 10
                                height: 10
                                radius: 5
                                color: Theme.chalk
                                border.width: 1.5
                                border.color: Theme.void_
                            }
                        }
                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Theme.white(0.05)
                        }
                        Flow {
                            width: parent.width
                            spacing: 10

                            Repeater {
                                model: [{ ink: "best", words: "Fastest" }, { ink: "gain", words: "Faster" }, { ink: "slate", words: "Same" }, { ink: "loss", words: "Slower" }]

                                Row {
                                    id: key

                                    required property var modelData

                                    spacing: 4

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: screen.inks[key.modelData.ink]
                                    }
                                    UiText {
                                        size: 11
                                        lineHeightFactor: 1.2
                                        color: Theme.fog
                                        text: key.modelData.words
                                    }
                                }
                            }
                        }
                    }
                }

                Well {
                    width: parent.width
                    height: sectorParts.height + 20

                    Column {
                        id: sectorParts

                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 6

                        Heading {
                            text: "Sectors"
                        }
                        Repeater {
                            model: screen.some ? screen.page.sectors : []

                            Item {
                                id: sector

                                required property var modelData

                                width: sectorParts.width
                                height: 14

                                Mono {
                                    color: Theme.slate
                                    text: sector.modelData.name
                                }
                                Mono {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    color: Theme.chalk
                                    text: sector.modelData.time
                                }
                                Mono {
                                    anchors.right: parent.right
                                    color: screen.inks[sector.modelData.ink]
                                    text: sector.modelData.delta
                                }
                            }
                        }
                    }
                }

                Well {
                    width: parent.width
                    height: remarkParts.height + 20

                    Column {
                        id: remarkParts

                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 6

                        Heading {
                            text: "Key observations"
                        }
                        UiText {
                            width: parent.width
                            visible: screen.some && screen.page.remarks.length === 0
                            wrapMode: Text.Wrap
                            size: 11
                            lineHeightFactor: 1.375
                            color: Theme.slate
                            text: "Laps are closely matched, with no major differences."
                        }
                        Repeater {
                            model: screen.some ? screen.page.remarks : []

                            UiText {
                                required property var modelData

                                function plain(words) {
                                    return words.replace(/&/g, "&amp;").replace(/</g, "&lt;");
                                }

                                objectName: "telemetryRemark"
                                width: remarkParts.width
                                wrapMode: Text.Wrap
                                textFormat: Text.StyledText
                                size: 11
                                lineHeightFactor: 1.375
                                color: Theme.fog
                                text: `<b><font color="${Theme.chalk}">${plain(modelData.title)}:</font></b> ${plain(modelData.detail)}`
                            }
                        }
                    }
                }
            }
        }
    }

    component Heading: UiText {
        size: 11
        weight: 600
        lineHeightFactor: 1.2
        color: Theme.fog
    }
}
