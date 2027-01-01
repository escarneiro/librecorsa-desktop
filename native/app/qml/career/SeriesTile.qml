import QtQuick
import "../ui"

// A championship to choose, by its car and first circuit
MediaTile {
    id: tile

    property var series: ({})
    property bool current: false

    title: series.title || ""
    meta: series.meta || ""

    media: [
        CareerCar {
            anchors.fill: parent
            radius: 0
            border.width: 0
            color: "transparent"
            car: tile.series.car
        },
        Sketch {
            width: 56
            height: 40
            x: parent.width - width - 12
            y: parent.height - height - 10
            thickness: 1.5
            colour: Theme.alpha(Theme.chalk, 0.7)
            outline: tile.series.outline || null
        }
    ]
    overlay: Badge {
        size: "sm"
        variant: "solid"
        tone: "info"
        text: tile.current ? "Current" : tile.series.tier || ""
    }

    Badge {
        size: "sm"
        tone: "good"
        icon: "race"
        text: tile.series.places || ""
    }
    Badge {
        visible: tile.series.missing === true
        size: "sm"
        tone: "warn"
        text: "Not installed"
    }
}
