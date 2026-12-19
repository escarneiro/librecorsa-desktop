import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Tabs and lists"
    caption: "Tabs choose as the cursor lands on them and take a nav zone each, so two strips share a screen. The nav list is the left column of a settings screen: up and down choose, right enters the pane. Hovering moves neither, so the page never switches under the pointer."

    property string a: "race"
    property string b: "all"
    property string demo: "race"
    property string wrapDemo: "aerodynamics"
    property string category: "display"

    readonly property var raceTabs: [
        { id: "race", label: "Race" }, { id: "conditions", label: "Conditions" }, { id: "field", label: "Field" }, { id: "rules", label: "Rules" }
    ]
    readonly property var garageTabs: ["Aerodynamics", "Transmission", "Suspension", "Dampers", "Brakes", "Tyres", "Electronics", "Fuel"].map(l => ({ id: l.toLowerCase(), label: l }))

    KitScene {
        width: parent.width

        Sheet {
            width: parent.width

            Column {
                width: parent.width
                spacing: 20

                Tabs {
                    tabs: group.raceTabs
                    value: group.a
                    previousKey: "Q"
                    nextKey: "E"
                    onChosen: id => group.a = id
                }
                Row {
                    spacing: 24

                    KitState {
                        anchors.bottom: parent.bottom
                        name: "sm 36, its own zone"
                        Tabs {
                            size: "sm"
                            value: group.b
                            tabs: [{ id: "all", label: "All cars", badge: "42" }, { id: "fav", label: "Favourites" }, { id: "recent", label: "Recent" }]
                            onChosen: id => group.b = id
                        }
                    }
                    KitState {
                        anchors.bottom: parent.bottom
                        name: "Cursor forced on a tab that is not chosen"
                        Tabs {
                            size: "sm"
                            value: "race"
                            forceCursorOn: "field"
                            tabs: group.raceTabs
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: 1

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                }
                Row {
                    spacing: 20

                    NavList {
                        width: 240
                        value: group.category
                        items: [
                            { id: "display", label: "Display", icon: "lucide/monitor", count: 2 },
                            { id: "controls", label: "Controls", icon: "lucide/gamepad-2" },
                            { id: "audio", label: "Audio", icon: "lucide/volume-2" }
                        ]
                        onChosen: id => group.category = id
                    }
                    NavList {
                        width: 240
                        value: "display"
                        forceCursorOn: "controls"
                        items: [
                            { id: "display", label: "Display", icon: "lucide/monitor", count: 2 },
                            { id: "controls", label: "Controls", icon: "lucide/gamepad-2", count: 1 },
                            { id: "audio", label: "Audio", icon: "lucide/volume-2" }
                        ]
                    }
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 12

        Tabs {
            tabs: group.raceTabs
            value: group.demo
            previousKey: "Q"
            nextKey: "E"
            onChosen: id => group.demo = id
        }
        Tabs {
            width: 448
            size: "sm"
            wrap: true
            tabs: group.garageTabs
            value: group.wrapDemo
            onChosen: id => group.wrapDemo = id
        }
        NavList {
            width: 320
            value: "display"
            items: [{ id: "display", label: "Display", icon: "lucide/monitor" }, { id: "controls", label: "Controls", icon: "lucide/gamepad-2" }]
        }
    }
}
