import QtQuick
import QtQuick.Shapes
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui

// The web version's default HUD layout, Blade (BladeHud.tsx): the instrument across the bottom centre
// (tyres, fuel, speed, the raised gear tile with the rev lights closing in on it, the delta to the best lap, the revs,
// the electronics), the lap timing with its three sectors top right, the order window and the circuit's map top left.
// Hard plates only: no radius, no blur.
HudLayout {
    id: hud

    bottomTaken: blade.height
    // The gear stands 24 px over the rest
    bottomRest: 108
    inputsAtLeft: true
    bottomWidth: blade.width
    extraX: edge
    extraY: edge + (topLeft.height + 12) * fit
    extraWidth: topLeft.width

    // A cell of the lap timing's grid: its label left, its value right
    component TimeCell: Item {
        property string label
        property string value
        property color tone: hud.chalk
        property bool ruled: false
        property int trend: 0
        property bool mark: false
        width: 196
        height: 33
        Rectangle {
            width: parent.width
            height: 1
            color: "#12ffffff"
        }
        Rectangle {
            visible: parent.ruled
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: "#12ffffff"
        }
        Mono {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            text: parent.label
            size: 11
            weight: 700
            tracking: 0.18
            font.capitalization: Font.AllUppercase
            color: hud.slate
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            // Trend: an arrow, up for gaining
            Mono {
                visible: parent.parent.trend !== 0
                anchors.verticalCenter: parent.verticalCenter
                text: parent.parent.trend > 0 ? "\u25b2" : "\u25bc"
                size: 9
                color: parent.parent.tone
            }
            // The track limits' mark on a lap that didn't count
            Mono {
                visible: parent.parent.mark
                anchors.verticalCenter: parent.verticalCenter
                text: "\u26a0"
                size: 11
                color: parent.parent.tone
            }
            Mono {
                text: parent.parent.value
                size: 16
                color: parent.parent.tone
            }
        }
    }

    // ---- Top left: the order window's header, and the circuit under it ----
    Column {
        id: topLeft
        x: hud.edge
        y: hud.edge
        width: 408
        transform: [
            Scale {
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: topLeft; part: "top-left" }
        ]

        Race.OrderWindow {
            objectName: "hudRace"
            visible: hud.racing
            width: parent.width
            race: hud.race
        }
        // OrderHeader: the session, the lap, and the chip of a lap that won't count
        Rectangle {
            objectName: "hudOrderHeader"
            visible: !hud.racing
            width: parent.width
            height: 36
            color: hud.plate

            Item {
                id: sessionCell
                width: sessionWord.implicitWidth + 28
                height: parent.height
                Text {
                    id: sessionWord
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: hud.model.session
                    font.family: Ui.Theme.display
                    font.pixelSize: 17
                    font.bold: true
                    font.italic: true
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 17 * 0.01
                    color: hud.chalk
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: "#1fffffff" // white at 12 %
                }
            }
            Mono {
                objectName: "hudLapWord"
                anchors.left: sessionCell.right
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: hud.model.lapWord
                size: 16
                weight: 700
                font.capitalization: Font.AllUppercase
            }
            Rectangle {
                visible: hud.model.lapInvalid
                anchors.right: parent.right
                height: parent.height
                width: invalidRow.implicitWidth + 28
                color: hud.loss
                Row {
                    id: invalidRow
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Ui.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "trackLimits"
                        size: 14
                        colour: hud.voidInk
                    }
                    Mono {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Invalid"
                        size: 11
                        weight: 800
                        tracking: 0.14
                        font.capitalization: Font.AllUppercase
                        color: hud.voidInk
                    }
                }
            }
        }

        // OrderFooter: the weather, of which what doesn't fit goes, the last first; and the track limits
        Rectangle {
            objectName: "hudWeather"
            width: parent.width
            height: 26
            color: hud.deep

            Rectangle {
                width: parent.width
                height: 1
                color: "#1fffffff"
            }
            Flow {
                x: 12
                y: 1
                width: parent.width - 36 - limits.width
                height: 25
                spacing: 12
                clip: true

                component Cell: Item {
                    default property alias parts: cells.data
                    width: cells.implicitWidth
                    height: 25
                    Row {
                        id: cells
                        height: parent.height
                        spacing: 6
                    }
                }
                component Reading: Cell {
                    property alias name: word.text
                    property alias value: figure.text
                    Label {
                        id: word
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Mono {
                        id: figure
                        anchors.verticalCenter: parent.verticalCenter
                        size: 12
                        weight: 700
                        tracking: 0.04
                    }
                }

                Cell {
                    visible: hud.day.timePasses
                    Mono {
                        objectName: "hudClock"
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.clock(hud.day.hour)
                        size: 12
                        weight: 700
                        tracking: 0.04
                    }
                }
                Cell {
                    Ui.Icon {
                        visible: hud.day.raining
                        anchors.verticalCenter: parent.verticalCenter
                        name: hud.day.rainingHard ? "weatherStorm" : "weatherRain"
                        size: 12
                        colour: hud.cyan
                    }
                    Label {
                        objectName: "hudSurface"
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.day.roadSurface
                        color: hud.day.raining ? hud.cyan : hud.slate
                    }
                }
                Reading {
                    objectName: "hudAir"
                    name: "Air"
                    value: hud.warmth(hud.day.airTemperature)
                }
                Reading {
                    objectName: "hudTrack"
                    name: "Track"
                    value: hud.warmth(hud.day.roadTemperature)
                }
            }
            Row {
                id: limits

                readonly property var foot: hud.model.limitsFoot

                objectName: "hudLimits"
                anchors.right: parent.right
                anchors.rightMargin: 12
                y: 1
                height: 25
                spacing: 6

                Mono {
                    visible: text !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: limits.foot.penalty
                    size: 12
                    weight: 700
                    color: hud.loss
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Limits"
                }
                Mono {
                    objectName: "hudLimitsCount"
                    anchors.verticalCenter: parent.verticalCenter
                    text: limits.foot.count
                    size: 12
                    weight: 700
                    tracking: 0.04
                    color: limits.foot.any ? Ui.Theme.caution : hud.chalk
                }
                Row {
                    visible: limits.foot.squares > 0
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 2
                    spacing: 3

                    Repeater {
                        model: limits.foot.squares

                        Rectangle {
                            required property int index

                            width: 8
                            height: 8
                            color: index < limits.foot.filled ? Ui.Theme.caution : Ui.Theme.line
                        }
                    }
                }
            }
        }
        // The map's margin
        Item {
            width: 1
            height: 24
        }

        // BladeMap: the circuit in map units, shown through its viewBox; zoomed, turned about the car and cut to
        // a circle round it
        CircuitMap {
            x: 8
            model: hud.model
        }
    }

    // ---- Top right: lap timing ----
    Rectangle {
        id: timing
        width: 392
        height: header.height + 66 + sectorRow.height
        color: hud.plate
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: hud.edge
        anchors.rightMargin: hud.edge
        transform: [
            Scale {
                origin.x: timing.width
                origin.y: 0
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: timing; part: "top-right" }
        ]

        Item {
            id: header
            width: parent.width
            height: 13 + 36 + 11
            Tight {
                x: 16
                y: 13
                text: hud.model.lapClock
                size: 40
                height: 36
                tracking: -0.02
                color: hud.model.lapInvalid ? hud.loss : hud.chalk
            }
            Column {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                spacing: 7
                Tight {
                    anchors.right: parent.right
                    text: "Lap time"
                    size: 11
                    weight: 700
                    tracking: 0.18
                    font.capitalization: Font.AllUppercase
                    color: hud.slate
                }
                Tight {
                    anchors.right: parent.right
                    text: hud.model.tag === "" ? " " : hud.model.tag
                    size: 11
                    weight: 700
                    tracking: 0.18
                    color: hud.model.tagColor
                }
            }
        }
        // The lap's three sectors: a bar in the colour of how it went, or filling up as the car runs through it
        Rectangle {
            id: sectorRow

            y: header.height + 66
            width: parent.width
            height: 1 + 5 + 7 + 13 + 7
            color: hud.deep

            Rectangle {
                width: parent.width
                height: 1
                color: "#12ffffff"
            }
            Repeater {
                model: 3

                Item {
                    id: sectorCell

                    required property int index
                    readonly property var now: hud.model.sectors[index]

                    objectName: "hudSector"
                    x: index * (width + 2)
                    y: 1
                    width: (sectorRow.width - 4) / 3
                    height: 32

                    Rectangle {
                        width: parent.width
                        height: 5
                        color: sectorCell.now.done ? sectorCell.now.colour : hud.titanium

                        Rectangle {
                            visible: !sectorCell.now.done
                            width: parent.width * sectorCell.now.fill
                            height: parent.height
                            color: hud.fog
                        }
                    }
                    Tight {
                        id: sectorTime
                        x: 10
                        y: 12
                        text: sectorCell.now.time
                        size: 13
                        color: sectorCell.now.done ? sectorCell.now.colour : sectorCell.now.lit ? hud.chalk : Ui.Theme.dim
                    }
                    Tight {
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.baseline: sectorTime.baseline
                        text: sectorCell.now.tag
                        size: 10
                        weight: 800
                        tracking: 0.06
                        font.capitalization: Font.AllUppercase
                        color: sectorCell.now.done ? sectorCell.now.colour : hud.slate
                    }
                }
            }
        }
        Grid {
            anchors.top: header.bottom
            columns: 2
            TimeCell {
                label: "Last"
                value: hud.model.last
                tone: hud.model.lastInvalid ? hud.loss : hud.chalk
                mark: hud.model.lastMark
                ruled: true
            }
            TimeCell {
                label: "Best"
                value: hud.model.best
                tone: hud.model.bestColor
            }
            TimeCell {
                label: "Optimal"
                value: hud.model.optimal
                tone: hud.model.optimalColor
                ruled: true
            }
            TimeCell {
                label: "Pred"
                value: hud.model.predicted
                tone: hud.model.predictedColor
                trend: hud.model.predictedTrend
            }
        }
    }

    // ---- Bottom centre: the blade ----
    Item {
        id: blade
        objectName: "hudBlade"
        // The cells, with the gear at the centre
        readonly property real tyresW: 238
        readonly property real fuelW: 150
        readonly property real speedW: 152
        readonly property real gearGap: 112
        readonly property real deltaW: 152
        readonly property real rpmW: 162
        readonly property real electronicsW: 226
        readonly property real speedX: tyresW + fuelW
        readonly property real deltaX: speedX + speedW + gearGap
        width: deltaX + deltaW + rpmW + electronicsW
        height: 132
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hud.edge
        transform: [
            Scale {
                origin.x: blade.width / 2
                origin.y: blade.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: blade; part: "bottom-center" }
        ]

        // Rev lights: two strips that fill from the ends in towards the gear
        Row {
            anchors.right: parent.horizontalCenter
            anchors.rightMargin: 62
            y: parent.height - 87 - 10
            spacing: 4
            Repeater {
                model: 8
                Slanted {
                    required property int index
                    width: 31
                    height: 10
                    fill: hud.model.leds[index] !== undefined && hud.model.leds[index].a > 0 ? hud.model.leds[index] : "#cc08090d"
                }
            }
        }
        Row {
            anchors.left: parent.horizontalCenter
            anchors.leftMargin: 72
            y: parent.height - 87 - 10
            spacing: 4
            layoutDirection: Qt.RightToLeft
            Repeater {
                model: 8
                Slanted {
                    required property int index
                    width: 31
                    height: 10
                    fill: hud.model.leds[index] !== undefined && hud.model.leds[index].a > 0 ? hud.model.leds[index] : "#cc08090d"
                }
            }
        }

        // The plate: slanted ends
        Shape {
            id: bar
            y: parent.height - 80
            width: parent.width
            height: 80
            ShapePath {
                strokeWidth: -1
                fillColor: hud.plate
                startX: 17
                startY: 0
                PathLine { x: bar.width; y: 0 }
                PathLine { x: bar.width - 17; y: bar.height }
                PathLine { x: 0; y: bar.height }
                PathLine { x: 17; y: 0 }
            }

            // Tyres: the set and what is left of it, and each one's temperature
            Item {
                width: blade.tyresW
                height: parent.height

                Row {
                    x: 30
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7

                        Row {
                            spacing: 6

                            Garage.CompoundGlyph {
                                width: 17
                                height: 17
                                compound: hud.model.tyreSet.compound
                            }
                            Tight {
                                objectName: "hudCompound"
                                anchors.verticalCenter: parent.verticalCenter
                                text: hud.model.tyreSet.word
                                size: 13
                                weight: 700
                                font.capitalization: Font.AllUppercase
                            }
                        }
                        TightLabel {
                            objectName: "hudTyreLife"
                            text: hud.model.tyreSet.life
                            color: hud.model.tyreSet.lifeColour
                        }
                    }
                    Grid {
                        anchors.verticalCenter: parent.verticalCenter
                        columns: 2
                        columnSpacing: 11
                        rowSpacing: 6

                        Repeater {
                            model: 4

                            Row {
                                id: corner

                                required property int index
                                readonly property var tyre: hud.model.tyres[index]

                                spacing: 6

                                Rectangle {
                                    width: 9
                                    height: 22
                                    color: corner.tyre.heat
                                }
                                Tight {
                                    objectName: "hudTyreTemp"
                                    visible: !corner.tyre.flat
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: corner.tyre.temp
                                    size: 16
                                    color: corner.tyre.outside ? corner.tyre.heat : hud.chalk
                                }
                                Ui.Icon {
                                    objectName: "hudFlatTyre"
                                    visible: corner.tyre.flat
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "puncture"
                                    size: 16
                                    colour: hud.loss
                                }
                            }
                        }
                    }
                }
            }
            // Fuel: what is in the tank, the laps that it lasts, and in a race how many of them are past the flag
            Item {
                x: blade.tyresW
                width: blade.fuelW
                height: parent.height
                Rule {}
                TightLabel {
                    x: 16
                    y: 10
                    text: "Fuel"
                }
                Tight {
                    id: fuelKg
                    objectName: "hudFuel"
                    x: 16
                    y: 10 + 10 + 7
                    text: hud.model.fuel.kg
                    size: 27
                    color: hud.model.fuel.short ? hud.loss : hud.chalk
                }
                Tight {
                    anchors.left: fuelKg.right
                    anchors.leftMargin: 5
                    anchors.baseline: fuelKg.baseline
                    text: "kg"
                    size: 11
                    font.capitalization: Font.AllUppercase
                    color: hud.slate
                }
                Row {
                    x: 16
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    spacing: 8

                    Tight {
                        objectName: "hudFuelLaps"
                        text: hud.model.fuel.laps
                        size: 11
                        weight: 700
                        font.capitalization: Font.AllUppercase
                        color: hud.model.fuel.known ? hud.chalk : hud.slate
                    }
                    Tight {
                        objectName: "hudFuelMargin"
                        visible: text !== ""
                        text: hud.model.fuel.margin
                        size: 11
                        weight: 700
                        color: hud.model.fuel.marginShort ? hud.loss : Ui.Theme.gain
                    }
                }
            }
            // Speed
            Item {
                x: blade.speedX
                width: blade.speedW
                height: parent.height
                Rule {}
                Column {
                    anchors.right: parent.right
                    anchors.rightMargin: 22
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    Tight {
                        anchors.right: parent.right
                        text: hud.model.speed
                        size: 52
                        tracking: -0.03
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8

                        FlapTag {
                            visible: flaps.open || flaps.armed || flaps.queued || false
                            anchors.verticalCenter: parent.verticalCenter
                            flaps: hud.model.flaps
                            height: 14
                            pad: 4
                        }
                        TightLabel {
                            anchors.verticalCenter: parent.verticalCenter
                            text: hud.model.speedUnit
                        }
                    }
                }
            }
            // Delta to the best lap
            Item {
                x: blade.deltaX
                width: blade.deltaW
                height: parent.height
                TightLabel {
                    x: 24
                    y: 10
                    text: "\u0394 best lap"
                }
                Tight {
                    x: 24
                    y: 10 + 10 + 5
                    text: hud.model.delta
                    size: 33
                    tracking: -0.02
                    color: hud.model.deltaColor
                }
                Rectangle {
                    objectName: "hudDeltaBar"
                    visible: hud.settings["hud.deltaBar"]
                    x: 24
                    y: parent.height - 10 - height
                    width: 112
                    height: 4
                    color: hud.titanium
                    Rectangle {
                        visible: hud.model.deltaBar > 0
                        width: parent.width / 2 * hud.model.deltaBar
                        height: parent.height
                        x: hud.model.deltaGaining ? parent.width / 2 - width : parent.width / 2
                        color: hud.model.deltaColor
                    }
                    Rectangle {
                        x: parent.width / 2
                        y: -3
                        width: 1
                        height: 10
                        color: hud.fog
                    }
                }
            }
            // A hybrid's battery; other cars have the revs in its place
            Item {
                readonly property var energy: hud.model.energy

                visible: energy.charge !== undefined
                x: blade.deltaX + blade.deltaW
                width: blade.rpmW
                height: parent.height
                Rule {}
                TightLabel {
                    x: 16
                    y: 10
                    width: parent.width - 32
                    elide: Text.ElideRight
                    text: parent.energy.title ?? ""
                    color: hud.cyan
                }
                Tight {
                    id: charge
                    x: 16
                    y: 10 + 10 + 7
                    text: parent.energy.charge ?? ""
                    size: 27
                }
                Tight {
                    anchors.left: charge.right
                    anchors.leftMargin: 5
                    anchors.baseline: charge.baseline
                    text: "%"
                    size: 11
                    color: hud.slate
                }
                Rectangle {
                    readonly property string look: parent.energy.look ?? "text"
                    readonly property color ink: parent.energy.wordColour ?? hud.slate

                    objectName: "hudEnergyWord"
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: charge.verticalCenter
                    width: energyWord.implicitWidth + (look === "plate" || look === "frame" ? 8 : 0)
                    height: 14
                    color: look === "plate" ? ink : "transparent"
                    border.width: look === "frame" ? 1 : 0
                    border.color: ink

                    Tight {
                        id: energyWord

                        anchors.centerIn: parent
                        text: parent.parent.energy.word ?? ""
                        size: 10
                        weight: 800
                        tracking: 0.08
                        font.capitalization: Font.AllUppercase
                        font.strikeout: parent.look === "crossed"
                        color: parent.look === "plate" ? hud.voidInk : parent.ink
                    }
                }
                Rectangle {
                    x: 16
                    y: parent.height - 10 - height
                    width: parent.width - 32
                    height: 5
                    color: hud.titanium
                    Rectangle {
                        width: parent.width * (parent.parent.energy.bar ?? 0)
                        height: parent.height
                        color: parent.parent.energy.colour ?? hud.slate
                    }
                }
            }
            Item {
                visible: hud.model.energy.charge === undefined
                x: blade.deltaX + blade.deltaW
                width: blade.rpmW
                height: parent.height
                Rule {}
                TightLabel {
                    x: 16
                    y: 10
                    text: "RPM"
                }
                Tight {
                    x: 16
                    y: 10 + 10 + 7
                    text: hud.model.rpm
                    size: 27
                }
                Rectangle {
                    x: 16
                    y: parent.height - 10 - height
                    width: parent.width - 32
                    height: 5
                    color: hud.titanium
                    clip: true
                    Rectangle {
                        width: parent.width * hud.model.rpmBar
                        height: parent.height
                        color: hud.model.rpmColor
                    }
                }
            }
            // The driver's aids, the brakes' balance and the engine's map: an aid's name lights while it works
            Item {
                x: blade.deltaX + blade.deltaW + blade.rpmW
                width: blade.electronicsW
                height: parent.height
                Rule {}
                Item {
                    id: dialRow

                    // Of each dial, for spreading them over the row (justify-between)
                    property var widths: [0, 0, 0, 0]
                    readonly property real slack: (width - widths.reduce((sum, w) => sum + w, 0)) / 3

                    x: 20
                    width: parent.width - 20 - 34
                    height: 10 + 7 + 22
                    anchors.verticalCenter: parent.verticalCenter

                    Repeater {
                        model: 4

                        Item {
                            id: dial

                            required property int index
                            readonly property var now: hud.model.electronics[index]

                            objectName: "hudDial"
                            x: dialRow.widths.slice(0, index).reduce((sum, w) => sum + w + dialRow.slack, 0)
                            onWidthChanged: dialRow.widths = dialRow.widths.map((w, i) => i === index ? width : w)
                            width: Math.max(dialName.width, dialValue.width)
                            height: parent.height

                            Rectangle {
                                visible: dial.now.working
                                x: -4
                                y: -2
                                width: dialName.width + 8
                                height: 14
                                color: Ui.Theme.caution
                            }
                            TightLabel {
                                id: dialName
                                text: dial.now.name
                                color: dial.now.working ? hud.voidInk : hud.slate
                            }
                            Tight {
                                id: dialValue
                                y: 17
                                height: 22
                                verticalAlignment: Text.AlignVCenter
                                text: dial.now.value
                                size: dial.now.off ? 15 : 22
                                font.capitalization: Font.AllUppercase
                                color: dial.now.off ? hud.slate : hud.chalk
                            }
                        }
                    }
                }
            }
        }

        // The gear: a raised slanted tile, volt, the shift colour at the shift point
        Slanted {
            x: parent.width / 2 - 58
            width: 116
            height: 132
            fill: hud.model.shift ? hud.cyan : hud.volt
            Text {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -2
                text: hud.model.gear
                font.family: Ui.Theme.display
                font.pixelSize: 116
                font.bold: true
                font.italic: true
                color: hud.voidInk
            }
        }
    }
}
