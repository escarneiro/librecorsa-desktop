pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import "../ui"

// A discipline's ladder: its tiers side by side, joined by what each promotion opens, the way walked lit
Card {
    id: card

    required property QtObject careers
    readonly property var ladder: careers.career.ladder || ({})
    /// Its tiles, by series
    property var places: ({})

    signal seriesAsked(string id)

    title: ladder.title || ""
    action: Row {
        spacing: 6

        IconButton {
            size: "sm"
            variant: "secondary"
            icon: "previous"
            label: "Scroll ladder left"
            Nav.skip: true
            onClicked: scroll.by(-300)
        }
        IconButton {
            size: "sm"
            variant: "secondary"
            icon: "next"
            label: "Scroll ladder right"
            Nav.skip: true
            onClicked: scroll.by(300)
        }
    }

    // Round corners of 8, or less where the step is small
    function elbow(x1, y1, x2, y2) {
        const x = (x1 + x2) / 2;
        const r = Math.min(8, Math.abs(y2 - y1) / 2);
        const s = y2 > y1 ? 1 : -1;
        if (r < 0.5)
            return `M${x1} ${y1}L${x2} ${y2}`;
        return `M${x1} ${y1}H${x - r}Q${x} ${y1} ${x} ${y1 + s * r}V${y2 - s * r}Q${x} ${y2} ${x + r} ${y2}H${x2}`;
    }
    // Past a tier: under all of them
    function under(x1, y1, x2, y2, y) {
        const r = 8;
        const a = x1 + 16;
        const b = x2 - 16;
        return `M${x1} ${y1}H${a - r}Q${a} ${y1} ${a} ${y1 + r}V${y - r}Q${a} ${y} ${a + r} ${y}H${b - r}Q${b} ${y} ${b} ${y - r}V${y2 + r}Q${b} ${y2} ${b + r} ${y2}H${x2}`;
    }

    Flickable {
        id: scroll

        function by(step) {
            contentX = Math.max(0, Math.min(contentWidth - width, contentX + step));
        }
        function keep(tile) {
            const x = tile.mapToItem(contentItem, 0, 0).x;
            if (x < contentX)
                contentX = Math.max(0, x - 20);
            else if (x + tile.width > contentX + width)
                contentX = Math.min(contentWidth - width, x + tile.width + 20 - width);
        }

        width: parent.width
        height: graph.height
        contentWidth: graph.width
        contentHeight: height
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds

        Behavior on contentX {
            enabled: !scroll.moving
            NumberAnimation {
                duration: Theme.moveMs
            }
        }

        Item {
            id: graph

            width: tiers.width + 4
            height: tiers.height + 34

            Repeater {
                model: card.ladder.edges || []

                Shape {
                    id: edge

                    required property var modelData
                    readonly property Item from: card.places[modelData.from] || null
                    readonly property Item to: card.places[modelData.to] || null
                    readonly property color ink: modelData.state === "taken" ? Theme.chalk : modelData.state === "open" ? Theme.info : Theme.line
                    readonly property real endX: to ? to.columnX : 0
                    readonly property real endY: to ? to.middle : 0

                    preferredRendererType: Shape.CurveRenderer
                    visible: from !== null && to !== null

                    ShapePath {
                        strokeColor: edge.ink
                        strokeWidth: edge.modelData.state === "taken" ? 2.5 : edge.modelData.state === "open" ? 2 : 1.5
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap

                        PathSvg {
                            path: !edge.from || !edge.to ? "" : edge.modelData.skips
                                ? card.under(edge.from.columnX + 248, edge.from.middle, edge.endX, edge.endY, tiers.height + 16)
                                : card.elbow(edge.from.columnX + 248, edge.from.middle, edge.endX, edge.endY)
                        }
                    }
                    Rectangle {
                        visible: edge.modelData.state !== "locked"
                        x: edge.endX - 3
                        y: edge.endY - 3
                        width: 6
                        height: 6
                        radius: 3
                        color: edge.ink
                    }
                }
            }
            Row {
                id: tiers

                x: 2
                spacing: 40

                Repeater {
                    model: card.ladder.columns || []

                    Column {
                        id: tier

                        required property var modelData

                        width: 248
                        spacing: 12

                        Item {
                            width: parent.width
                            height: 32

                            UiText {
                                role: "h3"
                                color: Theme.fog
                                text: tier.modelData.title
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: Theme.line
                            }
                        }
                        Repeater {
                            model: tier.modelData.series

                            Rectangle {
                                id: place

                                required property var modelData
                                readonly property real columnX: tiers.x + tier.x
                                readonly property real middle: y + height / 2

                                width: 248
                                height: tile.height
                                radius: Theme.tileRadius
                                color: Theme.carbon
                                Component.onCompleted: {
                                    card.places[modelData.id] = place;
                                    card.placesChanged();
                                    if (modelData.current || modelData.open)
                                        Qt.callLater(() => scroll.keep(place));
                                }

                                MediaTile {
                                    id: tile

                                    objectName: `careerNode_${place.modelData.id}`
                                    width: parent.width
                                    opacity: place.modelData.locked ? 0.65 : 1
                                    chosen: place.modelData.current
                                    title: place.modelData.title
                                    meta: place.modelData.meta
                                    Nav.entry: place.modelData.current || place.modelData.open
                                    onActiveFocusChanged: if (activeFocus)
                                        scroll.keep(place)
                                    onSelected: card.seriesAsked(place.modelData.id)
                                    media: CareerCar {
                                        anchors.fill: parent
                                        radius: 0
                                        border.width: 0
                                        color: "transparent"
                                        car: place.modelData.car
                                    }
                                    overlay: Badge {
                                        size: "sm"
                                        variant: "solid"
                                        text: place.modelData.badge.text
                                        tone: place.modelData.badge.tone
                                        icon: place.modelData.badge.icon
                                    }

                                    Badge {
                                        visible: text !== ""
                                        size: "sm"
                                        tone: "info"
                                        text: place.modelData.live
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
