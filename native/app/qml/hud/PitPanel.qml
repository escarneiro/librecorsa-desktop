import QtQuick
import "../garage" as Garage
import "../ui" as Ui

// The pit lane, of the layouts that say it themselves: the speed against the limit, the box, and what the stop is for
Rectangle {
    id: panel

    /// The HudLayout, for its colours, and HudGames::pit
    required property Item sheet
    required property var pit
    readonly property bool over: pit.over === true

    width: 380
    height: 32 + 10 + 43 + (pit.works ? 14 : 0) + 10 + 11 + 15 + 12
    color: panel.sheet.plate

    Rectangle { width: parent.width; height: 32; color: panel.sheet.deep }
    Ui.Icon { x: 12; y: 8; name: "pitLane"; size: 16; colour: panel.sheet.fog }
    TightLabel { x: 38; y: 11; text: "Pit lane" }
    Rectangle {
        x: 368 - width
        y: 7
        width: limiter.width + 12
        height: 18
        color: panel.over ? panel.sheet.loss : panel.pit.limiter ? Ui.Theme.info : "transparent"
        border.width: panel.over || panel.pit.limiter ? 0 : 1
        border.color: "#24ffffff"
        TightLabel { id: limiter; anchors.centerIn: parent; text: panel.over ? "Over limit" : panel.pit.limiter ? "Limiter on" : "Limiter off"; color: panel.over || panel.pit.limiter ? panel.sheet.voidInk : panel.sheet.slate }
    }
    Row {
        x: 12
        y: 42
        spacing: 6
        Tight { id: pitSpeed; text: panel.pit.speed ?? ""; size: 28; color: panel.over ? panel.sheet.loss : panel.sheet.chalk }
        TightLabel { y: 15; text: "/ " + (panel.pit.limit ?? "") + " " + (panel.pit.unit ?? "") }
    }
    Rectangle {
        x: 12
        y: 78
        width: 356 - 16 - boxPlace.width
        height: 6
        color: panel.sheet.titanium
        Rectangle { width: parent.width * (panel.pit.bar ?? 0); height: 6; color: panel.over ? panel.sheet.loss : Ui.Theme.info }
        Rectangle { x: parent.width * 0.8; y: -4; width: 2; height: 14; color: panel.sheet.chalk }
    }
    Column {
        id: boxPlace
        x: 368 - width
        y: 48
        spacing: 6
        TightLabel { x: parent.width - width; text: "Box " + (panel.pit.box ?? "") }
        Tight { x: parent.width - width; text: panel.pit.place ?? ""; size: 18 }
    }
    Rectangle {
        visible: panel.pit.works === true
        x: 12
        y: 95
        width: 356
        height: 4
        color: panel.sheet.titanium
        Rectangle { width: parent.width * (panel.pit.done ?? 0); height: 4; color: panel.sheet.loss }
    }
    Rectangle { x: 12; y: parent.height - 38; width: 356; height: 1; color: panel.sheet.hair }
    Row {
        x: 12
        y: parent.height - 27
        height: 15
        spacing: 12
        TightLabel { anchors.verticalCenter: parent.verticalCenter; text: panel.pit.works ? "Crew at work" : "Stop" }
        Row {
            height: 15
            spacing: 6
            Garage.CompoundGlyph { width: 15; height: 15; compound: panel.pit.compound ?? "" }
            Tight { anchors.verticalCenter: parent.verticalCenter; text: panel.pit.name ?? ""; size: 12; weight: 700; font.capitalization: Font.AllUppercase }
        }
        TightLabel { anchors.verticalCenter: parent.verticalCenter; text: panel.pit.repairs ? "Repairs" : "No repairs"; color: panel.pit.repairs ? Ui.Theme.caution : panel.sheet.slate }
    }
    Tight { x: 368 - width; y: parent.height - 26; text: (panel.pit.exact ? "" : "About ") + (panel.pit.seconds ?? "") + " s"; size: 13 }
}
