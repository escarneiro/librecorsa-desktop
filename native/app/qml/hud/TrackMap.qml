import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import "../ui"

// The bare circuit as each layout wants it: fitted whole into a box (`boxWidth` x `boxHeight`, `pad` round it), or with the
// player's setting zoomed round the car, `localSize` wide. Sizes are pixels. The readings are HudModel's, in map units.
Item {
    id: map

    required property QtObject model
    property real boxWidth: 300
    property real boxHeight: 200
    property real pad: 14
    property real localSize: 204
    property real roadWidth: 10
    property real roadShade: 0.7
    property color roadColour: Theme.void_
    property real lineWidth: 3.5
    property color lineColour: Theme.chalk
    property real startWidth: 4
    property real startReach: 7
    property color startColour: Theme.chalk
    /// Of the road at the start, dark round the line
    property bool startRim: true
    /// The pit lane as a dashed line, so wide
    property real pitWidth: 0
    /// The room round it is so many map units, not `pad`
    property real padUnits: -1
    /// Zoomed, it fills its box, not a circle
    property bool square: false
    /// The player is an arrow along the road
    property bool arrow: false
    /// The player is a dot without a number, in a light ring; an arrow when zoomed
    property bool halo: false
    /// The ring round what is shown, zoomed
    property real ring: 0.16
    /// The lap's done sectors: a colour for each, or transparent
    property var sectorColours: []

    // The dots: with a number, without, and the player's
    property real dot: 8
    property real plainDot: 6
    property real ownDot: 10
    property real figure: 9
    property real ownFigure: 11
    property color ownColour: Theme.volt
    property color ownInk: Theme.void_
    property real rim: 2
    /// Whose place is on their dot, by it
    property var numbered: place => true
    /// Their colour, and the rim round the player's; whether that one has a number, and whether who is out is still there
    property var carColour: car => car.colour
    property color ownRim: Theme.void_
    property real ownRimWidth: 2.5
    property bool ownNumber: true
    property bool retired: true
    property color ringColour: Theme.alpha(Theme.chalk, ring)

    readonly property bool local: model.mapLocal
    readonly property point car: model.mapCar
    readonly property real fitted: padUnits >= 0 ? Math.min(boxWidth / (model.mapSize.x + padUnits * 2), boxHeight / (model.mapSize.y + padUnits * 2)) : Math.min((boxWidth - pad * 2) / Math.max(1, model.mapSize.x), (boxHeight - pad * 2) / Math.max(1, model.mapSize.y))
    /// The web's unit on a whole map 60 units wider all round, as the zoomed one keeps it
    readonly property real haloUnit: local ? localSize / Math.max(1, model.mapSize.x + 120) : k
    readonly property real padding: padUnits >= 0 ? padUnits * fitted : pad
    /// Pixels a map unit
    readonly property real k: local ? localSize / Math.max(1, model.mapViewBox.width) : fitted
    readonly property point corner: local ? Qt.point(model.mapViewBox.x, model.mapViewBox.y) : Qt.point(-padding / k, -padding / k)
    readonly property var start: {
        const s = model.mapStart;
        const long = Math.hypot(s[2] - s[0], s[3] - s[1]) || 1;
        const x = (s[0] + s[2]) / 2, y = (s[1] + s[3]) / 2;
        const across = map.startReach / map.k / long;
        return [x - (s[2] - s[0]) * across, y - (s[3] - s[1]) * across, x + (s[2] - s[0]) * across, y + (s[3] - s[1]) * across];
    }

    width: local ? localSize : Math.ceil(model.mapSize.x * k + padding * 2)
    height: local ? localSize : Math.ceil(model.mapSize.y * k + padding * 2)

    component InMap: Item {
        transform: [
            Rotation {
                origin.x: map.car.x
                origin.y: map.car.y
                angle: map.local ? map.model.mapRotation : 0
            },
            Translate {
                x: -map.corner.x
                y: -map.corner.y
            },
            Scale {
                xScale: map.k
                yScale: map.k
            }
        ]
    }
    component Line: ShapePath {
        id: line

        property string path

        fillColor: "transparent"
        joinStyle: ShapePath.RoundJoin
        capStyle: ShapePath.RoundCap
        PathSvg { path: line.path }
    }
    component StartLine: ShapePath {
        fillColor: "transparent"
        capStyle: ShapePath.FlatCap
        startX: map.start[0]
        startY: map.start[1]
        PathLine { x: map.start[2]; y: map.start[3] }
    }
    // Drawn at 4 times the size and shrunk, as CircuitMap's
    component Smooth: Item {
        width: map.width
        height: map.height
        layer.enabled: true
        layer.textureSize: Qt.size(width * 4, height * 4)
        layer.mipmap: true
        layer.smooth: true
    }

    Item {
        width: map.width
        height: map.height
        layer.enabled: map.local && !map.square
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: circleMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        Smooth {
            opacity: map.roadShade
            InMap {
                Shape {
                    Line { path: map.model.mapPath; strokeColor: map.roadColour; strokeWidth: map.roadWidth / map.k }
                }
            }
        }
        Smooth {
            visible: map.pitWidth > 0
            opacity: 0.75
            InMap {
                Shape {
                    Line {
                        path: map.pitWidth > 0 ? map.model.mapPits : ""
                        strokeColor: Theme.fog
                        strokeWidth: map.pitWidth / map.k
                        strokeStyle: ShapePath.DashLine
                        capStyle: ShapePath.FlatCap
                        // In the line's own widths
                        dashPattern: [2, 1.5]
                    }
                }
            }
        }
        Smooth {
            InMap {
                Shape {
                    Line { path: map.model.mapPath; strokeColor: map.lineColour; strokeWidth: map.lineWidth / map.k }
                    Line { path: map.model.mapSectors[0] ?? ""; strokeColor: map.sectorColours[0] ?? "transparent"; strokeWidth: map.lineWidth / map.k }
                    Line { path: map.model.mapSectors[1] ?? ""; strokeColor: map.sectorColours[1] ?? "transparent"; strokeWidth: map.lineWidth / map.k }
                    Line { path: map.model.mapSectors[2] ?? ""; strokeColor: map.sectorColours[2] ?? "transparent"; strokeWidth: map.lineWidth / map.k }
                    StartLine { strokeColor: map.startRim ? Theme.void_ : "transparent"; strokeWidth: (map.startWidth + 3) / map.k }
                    StartLine { strokeColor: map.startColour; strokeWidth: map.startWidth / map.k }
                }
            }
        }
    }
    Item {
        id: circleMask

        width: map.width
        height: map.height
        visible: false
        layer.enabled: true
        Rectangle {
            anchors.centerIn: parent
            width: parent.width * 0.98
            height: width
            radius: width / 2
            antialiasing: true
            color: "black"
        }
    }
    Rectangle {
        visible: map.local && !map.square
        anchors.centerIn: parent
        width: parent.width * 0.98
        height: width
        radius: width / 2
        antialiasing: true
        color: "transparent"
        border.width: 1.5
        border.color: map.ringColour
    }

    component Dot: Rectangle {
        id: spot

        property point at
        property real reach
        property string number
        property real numberSize
        property color ink: Theme.void_

        x: (at.x - map.corner.x) * map.k - reach
        y: (at.y - map.corner.y) * map.k - reach
        // The border is drawn half outside the circle, as an SVG's stroke
        width: 2 * reach
        height: width
        radius: reach
        antialiasing: true
        border.color: Theme.void_

        Mono {
            anchors.centerIn: parent
            text: spot.number
            size: spot.numberSize
            weight: 800
            color: spot.ink
        }
    }
    Repeater {
        model: map.model.mapCars.length

        Dot {
            required property int index
            readonly property var car: map.model.mapCars[index] ?? ({ x: 0, y: 0 })
            readonly property bool placed: car.position !== undefined && map.numbered(Number(car.position))

            objectName: "hudMapCar"
            visible: car.shown === true && (map.retired || !car.out)
            opacity: car.out ? 0.5 : 1
            at: Qt.point(car.x, car.y)
            reach: (placed ? map.dot : map.plainDot) + map.rim / 2
            color: (car.x !== undefined && map.carColour(car)) || "transparent"
            border.width: map.rim
            number: placed ? car.position : ""
            numberSize: map.figure
            ink: car.dark ? Theme.void_ : Theme.chalk
        }
    }
    Rectangle {
        readonly property real reach: 46 * map.haloUnit
        visible: map.halo
        x: (map.car.x - map.corner.x) * map.k - reach
        y: (map.car.y - map.corner.y) * map.k - reach
        width: 2 * reach
        height: width
        radius: reach
        antialiasing: true
        color: Theme.alpha(map.ownColour, 0.22)
    }
    Rectangle {
        readonly property real reach: 39 * map.haloUnit
        visible: map.halo && !map.local
        x: (map.car.x - map.corner.x) * map.k - reach
        y: (map.car.y - map.corner.y) * map.k - reach
        width: 2 * reach
        height: width
        radius: reach
        antialiasing: true
        color: "transparent"
        border.width: 6 * map.haloUnit
        border.color: Theme.chalk
    }
    Dot {
        objectName: "hudMapPlayer"
        visible: !map.arrow && !(map.halo && map.local)
        at: map.car
        reach: map.ownDot + map.ownRimWidth / 2
        color: map.ownColour
        border.width: map.ownRimWidth
        border.color: map.ownRim
        number: map.model.mapPlace > 0 && !map.halo && map.ownNumber ? map.model.mapPlace : ""
        numberSize: map.ownFigure
        ink: map.ownInk
    }
    Shape {
        visible: map.arrow || (map.halo && map.local)
        x: (map.car.x - map.corner.x) * map.k
        y: (map.car.y - map.corner.y) * map.k
        rotation: map.local ? -90 : map.model.mapHeading
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Theme.void_
            strokeWidth: 1.5
            fillColor: map.ownColour
            PathSvg { path: "M 11.25 0 L -7.5 -8.125 L -3.125 0 L -7.5 8.125 Z" }
        }
    }
}
