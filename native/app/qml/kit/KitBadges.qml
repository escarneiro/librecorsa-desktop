pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Badges"
    caption: "One pill for every status, tag and count: four sizes (28, 24, 20 and the 16 px HUD pill), three variants, seven tones by name. Volt is the player's alone. Data palettes such as car class pass a colour from their own table."

    readonly property var tones: ["neutral", "player", "info", "good", "best", "warn", "bad"]

    KitPanel {
        width: parent.width
        title: "Tones and variants"
        caption: "Medium size. Solid ink is void on every fill; soft and outline crimson and purple text is a step lighter, so it reads on its tint."

        Repeater {
            model: ["solid", "soft", "outline"]

            Row {
                id: line

                required property string modelData

                spacing: 8

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 80
                    role: "hint"
                    text: line.modelData
                }
                Repeater {
                    model: group.tones

                    Badge {
                        required property string modelData

                        tone: modelData
                        variant: line.modelData
                        text: modelData
                    }
                }
            }
        }
    }

    Row {
        id: panels

        width: parent.width
        spacing: 12

        KitPanel {
            id: sizes

            width: (panels.width - panels.spacing) / 2
            height: Math.max(implicitHeight, paletteCard.implicitHeight)
            title: "Sizes"
            caption: "Large 28, medium 24 (the default), small 20, HUD 16. With a leading icon or the 6 px status dot."

            Repeater {
                model: ["lg", "md", "sm", "hud"]

                Row {
                    id: sized

                    required property string modelData

                    spacing: 8

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 48
                        role: "hint"
                        text: sized.modelData
                    }
                    Badge {
                        size: sized.modelData
                        tone: "good"
                        text: "Final"
                    }
                    Badge {
                        size: sized.modelData
                        tone: "info"
                        icon: "online"
                        text: "Online"
                    }
                    Badge {
                        size: sized.modelData
                        tone: "good"
                        dot: "live"
                        text: "2 connected"
                    }
                    Badge {
                        size: sized.modelData
                        tone: "warn"
                        variant: "outline"
                        dot: "still"
                        text: "82 ms"
                    }
                }
            }
        }
        KitPanel {
            id: paletteCard

            width: (panels.width - panels.spacing) / 2
            height: Math.max(implicitHeight, sizes.implicitHeight)
            title: "Data palette and status dot"
            caption: "Colours a named table may hand a badge, and the one dot, still or live."

            Flow {
                width: parent.width
                spacing: 8

                Repeater {
                    model: ["crimson", "amber", "lemon", "green", "cyan", "purple", "pink", "chalk", "slate"]

                    Badge {
                        required property string modelData

                        colour: modelData
                        text: modelData
                    }
                }
            }
            Flow {
                width: parent.width
                topPadding: 8
                spacing: 20

                Repeater {
                    model: group.tones.concat(["live"])

                    Row {
                        id: dotted

                        required property string modelData

                        spacing: 8

                        StatusDot {
                            anchors.verticalCenter: parent.verticalCenter
                            colour: Theme.badgeLook(dotted.modelData === "live" ? "good" : dotted.modelData, "soft").dot
                            live: dotted.modelData === "live"
                        }
                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "body"
                            size: 13
                            color: Theme.fog
                            text: dotted.modelData
                        }
                    }
                }
            }
        }
    }
}
