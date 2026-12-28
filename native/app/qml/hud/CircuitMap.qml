import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import "../ui"

// The circuit with the cars on it (BladeMap), in map units, shown through its viewBox; zoomed, turned about the car and
// cut to a circle round it
Item {
    id: map

    /// HudModel
    required property QtObject model
    objectName: "hudMap"
    width: map.model.mapWidth
    height: map.model.mapHeight

    readonly property real u: map.model.mapUnit
    readonly property rect box: map.model.mapViewBox
    readonly property point car: map.model.mapCar
    readonly property bool local: map.model.mapLocal
    readonly property var start: map.model.mapStart

    // From map units to the box: the viewBox's corner to 0, then pixels
    component InMap: Item {
        id: inMap
        property bool turned: false
        transform: [
            Rotation {
                origin.x: map.car.x
                origin.y: map.car.y
                angle: inMap.turned && map.local ? map.model.mapRotation : 0
            },
            Translate {
                x: -map.box.x
                y: -map.box.y
            },
            Scale {
                xScale: 1 / map.u
                yScale: 1 / map.u
            }
        ]
    }
    component Road: ShapePath {
        fillColor: "transparent"
        joinStyle: ShapePath.RoundJoin
        capStyle: ShapePath.RoundCap
        PathSvg {
            path: map.model.mapPath
        }
    }
    component StartLine: ShapePath {
        fillColor: "transparent"
        capStyle: ShapePath.FlatCap
        startX: map.start[0]
        startY: map.start[1]
        PathLine {
            x: map.start[2]
            y: map.start[3]
        }
    }

    Item {
        id: drawing
        width: map.width
        height: map.height
        // Zoomed, only the circle round the car shows
        layer.enabled: map.local
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: circleMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // The road's dark edge: one stroke at 72 %, its overlaps not darker (as an SVG path's). The strokes
        // are triangles drawn at 4 times the size and shrunk, for smooth edges: the curve renderer leaves
        // specks where the path's many short pieces meet, and Qt's multisampled layers trip Vulkan's
        // synchronisation checks when redrawn every frame
        Item {
            width: map.width
            height: map.height
            opacity: 0.72
            layer.enabled: true
            layer.textureSize: Qt.size(width * 4, height * 4)
            layer.mipmap: true
            layer.smooth: true
            InMap {
                turned: true
                Shape {
                    Road {
                        strokeColor: Theme.void_
                        strokeWidth: 11 * map.u
                    }
                }
            }
        }
        Item {
            width: map.width
            height: map.height
            layer.enabled: true
            layer.textureSize: Qt.size(width * 4, height * 4)
            layer.mipmap: true
            layer.smooth: true
        InMap {
            turned: true
            Shape {
                Road {
                    strokeColor: Theme.chalk
                    strokeWidth: 4 * map.u
                }
                StartLine {
                    strokeColor: Theme.void_
                    strokeWidth: 7 * map.u
                }
                StartLine {
                    strokeColor: Theme.chalk
                    strokeWidth: 4 * map.u
                }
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
            // r × 0.98 round the car, which is in the middle
            readonly property real d: 2 * map.u > 0 ? 2 * map.model.mapRadius * 0.98 / map.u : 0
            x: (map.width - d) / 2
            y: (map.height - d) / 2
            width: d
            height: d
            radius: d / 2
            antialiasing: true
            color: "black"
        }
    }

    InMap {
        Shape {
            preferredRendererType: Shape.CurveRenderer
            // Zoomed: the ring round what is shown
            ShapePath {
                fillColor: "transparent"
                strokeColor: map.local ? Qt.rgba(0xf5 / 255, 0xf7 / 255, 0xfa / 255, 0.16) : "transparent"
                strokeWidth: 1.5 * map.u
                PathAngleArc {
                    centerX: map.car.x
                    centerY: map.car.y
                    radiusX: map.model.mapRadius * 0.98
                    radiusY: map.model.mapRadius * 0.98
                    startAngle: 0
                    sweepAngle: 360
                }
            }
        }
    }
    // The race's other cars, the leader over the rest, and the player's over all
    component Dot: Rectangle {
        id: dot

        property point at
        property real reach: 10.5
        property string number
        property real numberSize: 10.5
        property color ink: Theme.void_

        x: (at.x - map.box.x) / map.u - reach
        y: (at.y - map.box.y) / map.u - reach
        width: 2 * reach
        height: width
        radius: reach
        antialiasing: true
        border.color: Theme.void_

        Mono {
            anchors.centerIn: parent
            text: dot.number
            size: dot.numberSize
            weight: 800
            color: dot.ink
        }
    }
    Repeater {
        model: map.model.mapCars.length

        Dot {
            required property int index
            readonly property var car: map.model.mapCars[index] ?? ({ x: 0, y: 0 })

            objectName: "hudMapCar"
            visible: car.shown === true
            opacity: car.out ? 0.45 : 1
            at: Qt.point(car.x, car.y)
            color: car.colour ?? "transparent"
            border.width: 2
            number: car.position ?? ""
            numberSize: car.size ?? 10.5
            ink: car.dark ? Theme.void_ : Theme.chalk
        }
    }
    Dot {
        objectName: "hudMapPlayer"
        at: map.car
        reach: 13.25
        color: Theme.volt
        border.width: 2.5
        number: map.model.mapPlace > 0 ? map.model.mapPlace : ""
        numberSize: map.model.mapPlaceSize
    }
}
