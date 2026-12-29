pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The Mods panel (the web's ModsPanel): the installed packages, switched on and off, imported from a zip or a folder
// into the player's own mods folder, and removed. What a package adds joins the game's lists when it starts, so a
// change asks for a restart. A package is chosen on the shelf (PackageShelf), which takes the panel's place meanwhile.
Column {
    id: panel

    /// ModsModel
    required property QtObject mods
    /// "zip" or "folder" while one is chosen
    property string choosing: ""
    property var removing: ({})

    signal restart

    /// B / Esc: from the shelf back to the list
    function goBack() {
        if (choosing === "")
            return false;
        const from = choosing === "zip" ? importZip : importFolder;
        choosing = "";
        from.forceActiveFocus();
        return true;
    }
    function choose(kind) {
        mods.forgetNote();
        mods.look("", kind === "folder");
        choosing = kind;
        shelf.start();
    }

    readonly property string docs: "https://docs.librecorsa.org/modding/"
    readonly property string converting: "https://github.com/escarneiro/librecorsa-desktop#adding-cars-and-circuits-on-windows"

    spacing: 16

    Component.onCompleted: mods.refresh()

    PackageShelf {
        id: shelf

        objectName: "packageShelf"
        width: parent.width
        visible: panel.choosing !== ""
        mods: panel.mods
        folders: panel.choosing === "folder"
        onChosen: path => {
            panel.goBack();
            panel.mods.importFrom(path);
        }
        onCancelled: panel.goBack()
    }

    Column {
        width: parent.width
        spacing: 16
        visible: panel.choosing === ""

        UiText {
            width: Math.min(640, parent.width)
            role: "body"
            wrapMode: Text.Wrap
            text: "Mod packages add circuits, cars and liveries. Packages contain data only (never code) and stay in your mods folder until removed."
        }

        Item {
            width: parent.width
            height: actions.height

            Flow {
                id: actions

                width: parent.width - howTo.width - 16
                spacing: 8

                Button {
                    id: importZip

                    objectName: "modsImportZip"
                    variant: "primary"
                    size: "sm"
                    icon: "mods"
                    text: "Import .zip"
                    enabled: panel.mods.busy === ""
                    onClicked: panel.choose("zip")
                }
                Button {
                    id: importFolder

                    objectName: "modsImportFolder"
                    size: "sm"
                    text: "Import folder"
                    enabled: panel.mods.busy === ""
                    onClicked: panel.choose("folder")
                }
            }
            LinkText {
                id: howTo

                anchors.right: parent.right
                y: 8
                text: "How to make a mod"
                href: panel.docs
            }
        }

        Row {
            objectName: "modsBusy"
            visible: panel.mods.busy !== ""
            spacing: 12

            LoadingDots {
                anchors.verticalCenter: parent.verticalCenter
                colour: Theme.volt
            }
            UiText {
                role: "body"
                text: (panel.mods.busy === "remove" ? "Removing " : "Importing ") + panel.mods.busyWith + "…"
            }
        }

        // What went wrong stays, with its problems to read and fix
        Well {
            objectName: "modsNote"
            width: parent.width
            height: said.height + 20
            visible: panel.mods.note.title !== undefined

            Column {
                id: said

                x: 14
                y: 10
                width: parent.width - 28
                spacing: 6

                UiText {
                    width: parent.width
                    role: "body"
                    weight: 500
                    color: Theme.caution
                    wrapMode: Text.Wrap
                    text: panel.mods.note.title || ""
                }
                Problems {
                    errors: panel.mods.note.errors || []
                    more: panel.mods.note.more || 0
                }
                UiText {
                    width: parent.width
                    visible: (panel.mods.note.foreign || "") !== ""
                    role: "body"
                    wrapMode: Text.Wrap
                    text: "Circuits and cars from other games are turned into mod packages with the converter in this version's repository."
                }
                LinkText {
                    visible: (panel.mods.note.foreign || "") !== ""
                    text: "How to convert them"
                    href: panel.converting
                }
            }
        }

        Well {
            width: parent.width
            height: again.height + 20
            visible: panel.mods.restartNeeded
            border.color: Theme.info

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                x: 14
                width: again.x - 28
                role: "body"
                wrapMode: Text.Wrap
                color: Theme.chalk
                text: "Restart to apply changes."
            }
            Button {
                id: again

                objectName: "modsRestart"
                x: parent.width - width - 10
                y: 10
                size: "sm"
                text: "Restart now"
                enabled: panel.mods.busy === ""
                onClicked: panel.restart()
            }
        }

        UiText {
            width: parent.width
            visible: panel.mods.packages.length === 0
            topPadding: 24
            bottomPadding: 24
            horizontalAlignment: Text.AlignHCenter
            role: "body"
            wrapMode: Text.Wrap
            text: "No mods installed. Import a .zip package or folder to add circuits, cars and liveries."
        }

        Column {
            width: parent.width

            // Over a count: switching one doesn't make the rows anew, which would lose the cursor
            Repeater {
                model: panel.mods.packages.length

                delegate: PackageRow {}
            }
        }

        Item {
            width: parent.width
            height: Math.max(where.height, open.height)

            UiText {
                id: where

                width: open.x - 16
                role: "hint"
                wrapMode: Text.WrapAnywhere
                text: "Packages in your mods folder also appear here. Add a package by placing its folder there, or delete the folder to remove it.\n" + panel.mods.folder
            }
            Button {
                id: open

                objectName: "modsOpenFolder"
                x: parent.width - width
                size: "sm"
                icon: "browse"
                text: "Open folder"
                onClicked: panel.mods.openFolder()
            }
        }
    }

    ConfirmDialog {
        id: confirm

        objectName: "modsRemoveDialog"
        title: "Remove " + (panel.removing.name || "") + "?"
        text: "Its circuits, cars and liveries will be removed on restart, and its folder goes to the trash. Your best laps on its circuits stay saved."
        confirmLabel: "Remove"
        onConfirmed: {
            // Its row goes: the cursor to one that stays
            importZip.forceActiveFocus();
            panel.mods.remove(panel.removing.id);
        }
    }

    component LinkText: UiText {
        id: link

        property string href

        role: "hint"
        font.underline: true
        color: over.containsMouse ? Theme.chalk : Theme.slate

        MouseArea {
            id: over

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Qt.openUrlExternally(link.href)
        }
    }

    component Problems: Column {
        id: problems

        property var errors: []
        property int more: 0

        width: parent ? parent.width : 0
        visible: errors.length > 0
        spacing: 2

        Repeater {
            model: problems.errors

            delegate: UiText {
                required property string modelData

                width: problems.width
                role: "hint"
                wrapMode: Text.WrapAnywhere
                text: "• " + modelData
            }
        }
        UiText {
            visible: problems.more > 0
            role: "hint"
            text: "• and " + problems.more + (problems.more === 1 ? " more problem" : " more problems")
        }
    }

    component PackageRow: Item {
        id: row

        required property int index
        readonly property var pack: panel.mods.packages[index] || ({})

        objectName: "package-" + (pack.id || "")
        width: parent ? parent.width : 0
        height: lines.height + 24

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Column {
            id: lines

            y: 12
            width: parent.width
            spacing: 6

            Item {
                width: parent.width
                height: Math.max(words.height, 36)

                Column {
                    id: words

                    anchors.verticalCenter: parent.verticalCenter
                    width: controls.x - 12

                    // A long name is cut short, never its version
                    Row {
                        spacing: 6

                        UiText {
                            width: Math.min(implicitWidth, words.width - version.width - 6)
                            role: "rowLabel"
                            elide: Text.ElideRight
                            text: row.pack.name || ""
                        }
                        UiText {
                            id: version

                            width: Math.min(implicitWidth, words.width * 0.45)
                            role: "rowLabel"
                            weight: 400
                            color: Theme.slate
                            elide: Text.ElideRight
                            text: row.pack.version || ""
                        }
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        elide: Text.ElideRight
                        text: row.pack.detail || ""
                    }
                }
                Row {
                    id: controls

                    x: parent.width - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12

                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.pack.source || ""
                        size: "sm"
                        variant: "outline"
                    }
                    Toggle {
                        objectName: "packageOn"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.pack.usable === true
                        checked: row.pack.on === true
                        onToggled: on => panel.mods.switchPackage(row.pack.id, on)
                    }
                    Button {
                        objectName: "packageRemove"
                        visible: row.pack.removable === true
                        variant: "ghost"
                        size: "sm"
                        icon: "delete"
                        text: "Remove"
                        enabled: panel.mods.busy === ""
                        onClicked: {
                            panel.removing = row.pack;
                            confirm.open();
                        }
                    }
                }
            }
            UiText {
                visible: (row.pack.errors || []).length > 0
                role: "hint"
                weight: 500
                color: Theme.caution
                text: "Problems (affected items won't load):"
            }
            Problems {
                errors: row.pack.errors || []
                more: row.pack.more || 0
            }
        }
    }
}
