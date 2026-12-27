pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Buttons"
    caption: "Four variants, three sizes. Cursor, disabled and loading are forced here; hover and press any button to see the rest. The cursor is volt on every variant but danger, which fills crimson."

    KitScene {
        width: parent.width

        Sheet {
            width: parent.width

            Column {
                width: parent.width
                spacing: 24

                Row {
                    id: variants

                    width: parent.width
                    spacing: 24

                    Repeater {
                        model: [
                            { variant: "primary", name: "Primary", label: "Start race" },
                            { variant: "secondary", name: "Secondary", label: "Car setup" },
                            { variant: "ghost", name: "Ghost", label: "Skip" },
                            { variant: "danger", name: "Danger", label: "Delete ghost" }
                        ]

                        Column {
                            id: column

                            required property var modelData

                            width: (variants.width - 3 * variants.spacing) / 4
                            spacing: 12

                            KitState {
                                name: column.modelData.name
                                Button {
                                    variant: column.modelData.variant
                                    text: column.modelData.label
                                }
                            }
                            KitState {
                                name: "Cursor"
                                Button {
                                    variant: column.modelData.variant
                                    text: column.modelData.label
                                    forceCursor: true
                                }
                            }
                            KitState {
                                name: "Disabled"
                                Button {
                                    variant: column.modelData.variant
                                    text: column.modelData.label
                                    enabled: false
                                }
                            }
                            KitState {
                                name: "Loading"
                                Button {
                                    variant: column.modelData.variant
                                    text: column.modelData.label
                                    loading: true
                                }
                            }
                        }
                    }
                }

                // A line over each part, 20 px above it
                Column {
                    width: parent.width
                    spacing: 20

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Row {
                        width: parent.width
                        spacing: 20

                        KitState {
                            anchors.bottom: parent.bottom
                            name: "lg 52 px, prompt inside"
                            Button {
                                variant: "primary"
                                size: "lg"
                                prompt: "Enter"
                                text: "Drive"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "md 44 px, icon"
                            Button {
                                icon: "lucide/settings"
                                text: "Settings"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "sm 36 px"
                            Button {
                                variant: "ghost"
                                size: "sm"
                                icon: "lucide/rotate-ccw"
                                text: "Reset"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Link"
                            Button {
                                size: "sm"
                                text: "Settings screen"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Reason kept reachable"
                            Button {
                                variant: "primary"
                                reason: "Pick a car first"
                                text: "Start race"
                            }
                        }
                    }
                }

                // A line over each part, 20 px above it
                Column {
                    width: parent.width
                    spacing: 20

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Row {
                        width: parent.width
                        spacing: 20

                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Icon, md 44"
                            IconButton {
                                variant: "primary"
                                icon: "lucide/play"
                                label: "Resume"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Secondary"
                            IconButton {
                                variant: "secondary"
                                icon: "lucide/plus"
                                label: "Add a preset"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Ghost"
                            IconButton {
                                icon: "lucide/settings"
                                label: "Settings"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Cursor"
                            IconButton {
                                icon: "lucide/settings"
                                label: "Settings"
                                forceCursor: true
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Danger, sm 36"
                            IconButton {
                                variant: "danger"
                                size: "sm"
                                icon: "lucide/trash-2"
                                label: "Delete"
                            }
                        }
                        KitState {
                            anchors.bottom: parent.bottom
                            name: "Disabled"
                            IconButton {
                                variant: "secondary"
                                size: "sm"
                                icon: "lucide/rotate-ccw"
                                label: "Reset"
                                enabled: false
                            }
                        }
                    }
                }
            }
        }
    }

    Row {
        spacing: 12

        Button {
            anchors.verticalCenter: parent.verticalCenter
            variant: "primary"
            size: "lg"
            prompt: "Enter"
            text: "Drive"
        }
        Button {
            anchors.verticalCenter: parent.verticalCenter
            text: "Car setup"
        }
        Button {
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            size: "sm"
            icon: "lucide/rotate-ccw"
            text: "Reset"
        }
        Button {
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            text: "Recalibrate"
        }
    }
}
