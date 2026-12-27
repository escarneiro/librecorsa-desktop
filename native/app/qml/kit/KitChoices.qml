pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Choices"
    caption: "The chosen option is white, the cursor volt; the cursor wins where both meet. Segmented rows take left and right as a change of value and stop at their ends."

    property string seg: "interval"
    property string mirror: "top"
    property string tile: "high"
    property string demoTile: "high"
    property string choice: "race"
    property int opponents: 11
    property string media: "Prototype"

    readonly property var qualityTiles: [
        { id: "low", title: "Low", detail: "No shadows or bloom, half the trees, lower resolution" },
        { id: "medium", title: "Medium", detail: "Shadows, no bloom, fewer trees" },
        { id: "high", title: "High", detail: "Everything on" }
    ]
    readonly property var timing: [{ id: "interval", label: "Interval" }, { id: "leader", label: "To leader" }]

    KitScene {
        width: parent.width

        Sheet {
            width: parent.width

            Column {
                width: parent.width
                spacing: 24

                Line {

                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Segmented md 40"
                        Segmented {
                            value: group.seg
                            options: group.timing
                            onChosen: id => group.seg = id
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Cursor on a chosen option"
                        Segmented {
                            value: group.seg
                            forceCursorOn: group.seg
                            options: group.timing
                            onChosen: id => group.seg = id
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "sm 36, one option off"
                        Segmented {
                            size: "sm"
                            value: group.mirror
                            options: [{ id: "off", label: "Off" }, { id: "top", label: "Top" }, { id: "corner", label: "Corner", disabled: true }]
                            onChosen: id => group.mirror = id
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Disabled"
                        Segmented {
                            disabled: true
                            value: "metric"
                            options: [{ id: "metric", label: "Metric" }, { id: "imperial", label: "Imperial" }]
                        }
                    }
                }

                Rule {}

                Line {

                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Select"
                        Select {
                            value: "display"
                            options: [{ id: "display", label: "Match the display" }, { id: "60", label: "60 fps" }]
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Select, cursor"
                        Select {
                            value: "display"
                            forceCursor: true
                            options: [{ id: "display", label: "Match the display" }]
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Select, disabled"
                        Select {
                            value: "display"
                            disabled: true
                            options: [{ id: "display", label: "Match the display" }]
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Stepper"
                        Stepper {
                            value: group.opponents
                            from: 0
                            to: 23
                            onMoved: v => group.opponents = v
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Stepper, cursor"
                        Stepper {
                            value: group.opponents
                            from: 0
                            to: 23
                            forceCursor: true
                            onMoved: v => group.opponents = v
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Stepper, disabled"
                        Stepper {
                            value: group.opponents
                            from: 0
                            to: 23
                            disabled: true
                        }
                    }
                }

                Rule {}

                Column {
                    width: parent.width
                    spacing: 12

                    Tiles {
                        columns: 3
                        Repeater {
                            model: group.qualityTiles
                            OptionTile {
                                required property var modelData
                                width: parent.tileWidth
                                height: parent.rowHeight
                                checked: group.tile === modelData.id
                                title: modelData.title
                                description: modelData.detail
                                forceCursor: modelData.id === "medium"
                                onSelected: group.tile = modelData.id
                            }
                        }
                    }
                    Tiles {
                        columns: 3
                        OptionTile {
                            width: parent.tileWidth
                            disabled: true
                            title: "Ultra"
                            description: "Needs a desktop GPU; off in VR"
                        }
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        text: "Option tiles: High is chosen, the cursor is forced onto Medium; Ultra is disabled."
                    }
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 12

        Tiles {
            columns: 2
            OptionTile {
                width: parent.tileWidth
                height: parent.rowHeight
                checked: group.choice === "race"
                title: "Race"
                description: "A grid, a start and a finish"
                onSelected: group.choice = "race"
            }
            OptionTile {
                width: parent.tileWidth
                height: parent.rowHeight
                checked: group.choice === "practice"
                title: "Practice"
                description: "Lap on your own, as long as you like"
                onSelected: group.choice = "practice"
            }
        }
        Tiles {
            columns: 3
            Repeater {
                model: group.qualityTiles
                OptionTile {
                    required property var modelData
                    width: parent.tileWidth
                    height: parent.rowHeight
                    checked: group.demoTile === modelData.id
                    title: modelData.title
                    description: modelData.detail
                    onSelected: group.demoTile = modelData.id
                }
            }
        }
        Row {
            id: media

            spacing: 12

            Repeater {
                model: [["Prototype", "Open-wheel, 2026"], ["GT3", "GT3, 2024"], ["Road car", "Road, 2019"]]

                MediaTile {
                    id: car

                    required property var modelData
                    required property int index

                    width: (672 - 2 * media.spacing) / 3
                    title: modelData[0]
                    meta: modelData[1]
                    chosen: group.media === modelData[0]
                    overlay: Badge {
                        tone: "neutral"
                        variant: "solid"
                        size: "sm"
                        text: "In use"
                        visible: car.chosen
                    }
                    onSelected: group.media = modelData[0]

                    Badge {
                        tone: car.index === 0 ? "good" : "neutral"
                        size: "sm"
                        text: car.index === 0 ? "Own physics" : "Shared physics"
                    }
                }
            }
        }
    }

    // The web's border-t border-lc-line pt-5 between the sheet's parts (gap 24 before): 1 px, then 20 px
    // (its height -3 makes the column's 24 after it 20 after the line)
    component Rule: Item {
        width: parent.width
        height: -3
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    // A line of states, lined up by their bottoms (the web's items-end), 24 apart
    component Line: Row {
        spacing: 24
    }
    // The web's OptionTileGroup: a grid of equal columns 8 apart, each row as tall as its tallest tile
    component Tiles: Flow {
        property int columns: 3
        readonly property real tileWidth: (width - (columns - 1) * spacing) / columns
        readonly property real rowHeight: {
            let most = 0;
            for (const c of children)
                if (c.implicitHeight !== undefined && c.visible)
                    most = Math.max(most, c.implicitHeight);
            return most;
        }
        width: parent.width
        spacing: 8
    }
}
