import QtQuick
import "../ui"

// The road and the weather on a plate of their own, where the layout has no place for them (the web's weather widget)
Rectangle {
    id: weather

    /// The HudLayout
    required property Item sheet
    readonly property QtObject day: sheet.day

    width: row.width + 24
    height: 30
    color: sheet.plate
    border.width: 1
    border.color: Theme.line

    Row {
        id: row

        x: 12
        height: parent.height
        spacing: 12

        Tight { visible: weather.day.timePasses; anchors.verticalCenter: parent.verticalCenter; text: weather.sheet.clock(weather.day.hour); size: 13; weight: 700 }
        Icon { visible: weather.day.headlights; anchors.verticalCenter: parent.verticalCenter; name: "headlights"; size: 14; colour: Theme.gain }
        Row {
            visible: weather.day.raining
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Icon { name: weather.day.rainingHard ? "weatherStorm" : "weatherRain"; size: 13; colour: weather.day.rainingHard ? Theme.info : Theme.fog }
            TightLabel { anchors.verticalCenter: parent.verticalCenter; text: weather.day.rainingHard ? "Heavy rain" : "Rain"; color: weather.day.rainingHard ? Theme.info : Theme.fog }
        }
        TightLabel { anchors.verticalCenter: parent.verticalCenter; text: weather.day.roadSurface }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            TightLabel { anchors.verticalCenter: parent.verticalCenter; text: "Air" }
            Tight { text: weather.sheet.warmth(weather.day.airTemperature); size: 13; weight: 700 }
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            TightLabel { anchors.verticalCenter: parent.verticalCenter; text: "Track" }
            Tight { text: weather.sheet.warmth(weather.day.roadTemperature); size: 13; weight: 700 }
        }
    }
}
