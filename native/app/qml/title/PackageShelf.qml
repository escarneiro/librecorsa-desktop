pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Where a package to import is chosen, in the place of a browser's file dialog: the folders of the computer, with the
// zips in them, or with the folders that are packages. By keys and pad as any list.
Column {
    id: shelf

    /// ModsModel
    required property QtObject mods
    /// A folder is chosen, not a zip
    property bool folders: false

    signal chosen(string path)
    signal cancelled

    readonly property var at: mods.shelf
    readonly property var entries: at.entries || []

    /// The cursor on the first place to look
    function start() {
        const first = places.itemAt(0);
        (first || back).forceActiveFocus();
    }
    function enter(path) {
        mods.look(path, folders);
        // The rows are others now
        up.visible ? up.forceActiveFocus() : start();
    }

    spacing: 12

    UiText {
        width: parent.width
        role: "h3"
        text: shelf.folders ? "Choose a package's folder" : "Choose a .zip package"
    }
    Flow {
        width: parent.width
        spacing: 8

        Repeater {
            id: places

            model: shelf.visible ? shelf.mods.startingPoints() : []

            delegate: Button {
                required property var modelData

                size: "sm"
                text: modelData.name
                onClicked: shelf.mods.look(modelData.path, shelf.folders)
            }
        }
        Button {
            id: back

            objectName: "shelfCancel"
            size: "sm"
            variant: "ghost"
            text: "Cancel"
            onClicked: shelf.cancelled()
        }
    }
    Item {
        width: parent.width
        height: Math.max(where.height, whole.visible ? whole.height : 0)

        UiText {
            id: where

            anchors.verticalCenter: parent.verticalCenter
            width: (whole.visible ? whole.x : parent.width) - 12
            role: "hint"
            elide: Text.ElideMiddle
            text: shelf.at.shown || ""
        }
        Button {
            id: whole

            objectName: "shelfWhole"
            x: parent.width - width
            visible: shelf.folders
            size: "sm"
            text: "Import this folder"
            onClicked: shelf.chosen(shelf.at.path)
        }
    }
    Column {
        width: parent.width
        spacing: 2

        RailRow {
            id: up

            objectName: "shelfUp"
            width: parent.width
            visible: (shelf.at.above || "") !== ""
            size: "sm"
            icon: "keyUp"
            tone: "slate"
            label: "Up a folder"
            onClicked: shelf.enter(shelf.at.above)
        }
        Repeater {
            model: shelf.entries

            delegate: RailRow {
                required property var modelData

                objectName: "shelf-" + modelData.name
                width: parent ? parent.width : 0
                // Names as they are written, not in capitals
                size: "sm"
                icon: modelData.kind === "folder" ? "browse" : "mods"
                tone: modelData.kind === "folder" ? "slate" : "chalk"
                label: modelData.name
                detail: modelData.detail
                onClicked: modelData.kind === "folder" ? shelf.enter(modelData.path) : shelf.chosen(modelData.path)
            }
        }
    }
    UiText {
        width: parent.width
        visible: shelf.at.more === true || !shelf.entries.some(e => e.kind !== "folder")
        role: "hint"
        wrapMode: Text.Wrap
        text: shelf.at.more === true ? "There is more here than fits: move the package to a folder with less in it."
              : shelf.folders ? "No package in this folder. A package's folder has a mod.json in it."
                              : "No .zip in this folder."
    }
}
