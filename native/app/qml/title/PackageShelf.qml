pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Where something on the computer is chosen, in the place of a browser's file dialog: a zip, a package's folder, a folder
// to keep packages in, or another game's cars and circuits, of which several can be picked. By keys and pad as any list.
Column {
    id: shelf

    /// ModsModel
    required property QtObject mods
    /// "zip", "folder", "place" or "game"
    property string what: "zip"
    readonly property bool game: what === "game"

    signal chosen(string path)
    signal cancelled

    readonly property var at: mods.shelf
    readonly property var entries: {
        const all = at.entries || [];
        const wanted = search.text.trim().toLowerCase();
        return !game || wanted === "" ? all : all.filter(e => (e.name + " " + e.detail).toLowerCase().includes(wanted));
    }
    /// Those the converter takes
    readonly property var takes: (at.entries || []).filter(e => e.key !== undefined)

    /// The cursor on the first place to look
    function start() {
        const first = places.itemAt(0);
        (first || back).forceActiveFocus();
    }
    function enter(path) {
        search.text = "";
        mods.look(path, what);
        // The rows are others now
        up.visible ? up.forceActiveFocus() : start();
    }

    readonly property var titles: ({ zip: "Choose a .zip package", folder: "Choose a package's folder", place: "Choose your mods folder",
                                     game: "Import from another game" })

    spacing: 12

    UiText {
        width: parent.width
        role: "h3"
        text: shelf.titles[shelf.what]
    }
    UiText {
        width: parent.width
        visible: shelf.game || shelf.what === "place"
        role: "body"
        wrapMode: Text.Wrap
        text: shelf.game ? "Pick cars and circuits of Assetto Corsa or Speed Dreams, unpacked or in a .zip, and they are converted into mod packages."
                         : "Packages are imported into this folder, and read from it. Those in the one used now stay where they are."
    }
    ToolsCheck {
        width: parent.width
        // While they are fetched, the card above says it all
        visible: shelf.game && shelf.mods.converter.running !== "tools"
        converter: shelf.mods.converter
    }
    Flow {
        width: parent.width
        spacing: 8

        Repeater {
            id: places

            model: shelf.visible ? shelf.mods.startingPoints(shelf.what) : []

            delegate: Button {
                required property var modelData

                size: "sm"
                text: modelData.name
                onClicked: {
                    search.text = "";
                    shelf.mods.look(modelData.path, shelf.what);
                }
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
            visible: shelf.what === "folder" || shelf.what === "place"
            size: "sm"
            text: shelf.what === "place" ? "Use this folder" : "Import this folder"
            onClicked: shelf.chosen(shelf.at.path)
        }
    }
    // What is picked, over the list: it may be a long one
    Well {
        width: parent.width
        height: picks.height + 24
        visible: shelf.game && (shelf.takes.length > 0 || shelf.mods.picked.length > 0)

        Column {
            id: picks

            x: 14
            y: 12
            width: parent.width - 28
            spacing: 12

            Item {
                width: parent.width
                height: convert.height

                Button {
                    id: convert

                    objectName: "shelfConvert"
                    variant: "primary"
                    size: "sm"
                    icon: "mods"
                    text: shelf.mods.picked.length === 0 ? "Convert" : "Convert " + shelf.mods.picked.length
                    enabled: shelf.mods.picked.length > 0 && shelf.mods.converter.tools === "ready" && shelf.mods.converter.running === ""
                    onClicked: {
                        shelf.mods.convertPicked();
                        shelf.cancelled();
                    }
                }
                Button {
                    objectName: "shelfAll"
                    x: convert.width + 8
                    size: "sm"
                    text: shelf.mods.picked.length > 0 ? "Pick none" : "Pick all " + shelf.takes.length
                    onClicked: shelf.mods.pickAll(shelf.mods.picked.length === 0)
                }
                TextField {
                    id: search

                    x: parent.width - width
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(260, parent.width - 2 * convert.width - 180)
                    visible: shelf.takes.length > 8 && width > 120
                    placeholder: "Search"
                }
            }
            Row {
                visible: shelf.mods.picked.length > 0 && shelf.pickedCircuits
                spacing: 12

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "hint"
                    text: "The computer's racing lines"
                }
                Segmented {
                    objectName: "shelfLines"
                    size: "sm"
                    options: [{ id: "quick", label: "Quick" }, { id: "good", label: "Good" }, { id: "best", label: "Best" }]
                    value: shelf.mods.converter.lines
                    onChosen: id => shelf.mods.converter.lines = id
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "hint"
                    text: ({ quick: "Shortest wait; slower opponents", good: "A few minutes more for each layout",
                             best: "Fastest opponents; several times as long" })[shelf.mods.converter.lines]
                }
            }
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
                id: row

                required property var modelData
                readonly property bool taken: modelData.key !== undefined
                readonly property bool isPicked: taken && shelf.mods.picked.includes(modelData.key)

                objectName: "shelf-" + modelData.name
                width: parent ? parent.width : 0
                // Names as they are written, not in capitals
                size: "sm"
                icon: isPicked ? "success" : modelData.kind.endsWith("-car") ? "car" : modelData.kind.endsWith("-track") || modelData.kind === "blender-track" ? "circuit"
                      : modelData.kind === "folder" ? "browse" : modelData.kind === "closed" ? "locked" : "mods"
                chosen: isPicked
                tone: modelData.kind === "folder" || modelData.kind === "closed" ? "slate" : "chalk"
                label: modelData.name
                detail: modelData.detail
                badge: modelData.imported === true ? "Imported" : ""
                onClicked: {
                    if (taken)
                        shelf.mods.pick(modelData.key);
                    else if (modelData.kind === "folder" || (shelf.game && modelData.kind === "zip"))
                        shelf.enter(modelData.path);
                    else if (modelData.kind !== "closed")
                        shelf.chosen(modelData.path);
                }
            }
        }
    }
    Row {
        visible: shelf.at.loading === true
        spacing: 12

        LoadingDots {
            anchors.verticalCenter: parent.verticalCenter
            colour: Theme.volt
        }
        UiText {
            role: "body"
            text: "Looking for cars and circuits…"
        }
    }
    UiText {
        width: parent.width
        visible: text !== ""
        role: "hint"
        wrapMode: Text.Wrap
        text: {
            if (shelf.at.loading === true)
                return "";
            if (shelf.at.more === true)
                return "There is more here than fits: move what you need to a folder with less in it.";
            if (shelf.game)
                return shelf.at.hint || (shelf.entries.length === 0 ? "Nothing here is called that." : "");
            if (shelf.what === "place" || shelf.entries.some(e => e.kind !== "folder"))
                return "";
            return shelf.what === "folder" ? "No package in this folder. A package's folder has a mod.json in it." : "No .zip in this folder.";
        }
    }
    readonly property bool pickedCircuits: mods.pickedCircuits

    // Whether what the converter runs on is there, and what to do when it isn't
    component ToolsCheck: Rectangle {
        id: check

        required property QtObject converter
        readonly property string state_: !converter.available ? "none" : converter.tools
        readonly property bool good: state_ === "ready"

        height: Math.max(told.height, act.visible ? act.height : 0) + 24
        radius: Theme.rowRadius
        color: Theme.well
        border.width: 1
        border.color: good || state_ === "looking" ? Theme.line : state_ === "missing" ? Theme.info : Theme.caution

        Icon {
            id: mark

            x: 14
            y: 13
            name: check.good ? "success" : check.state_ === "missing" || check.state_ === "looking" ? "info" : "warning"
            size: 18
            colour: check.good ? Theme.gain : check.state_ === "missing" ? Theme.info : check.state_ === "looking" ? Theme.slate : Theme.caution
        }
        Column {
            id: told

            x: mark.x + mark.width + 10
            y: 12
            width: (act.visible ? act.x : parent.width) - x - 14
            spacing: 2

            UiText {
                objectName: "toolsState"
                width: parent.width
                role: "rowLabel"
                wrapMode: Text.Wrap
                text: ({ none: "This build of the game has no converter", looking: "Looking for Python…", ready: "The converter is ready",
                         missing: "Python " + check.converter.python + " found: the converter can be set up",
                         noPython: "Python is needed, and wasn't found" })[check.state_]
            }
            UiText {
                width: parent.width
                visible: text !== ""
                role: "hint"
                wrapMode: Text.Wrap
                text: ({ none: "The releases have it. One's own builds need Node.js and the repository's npm packages: see native/README.md.",
                         looking: "", ready: "",
                         missing: "Node.js and the rest it runs on are downloaded once: about 240 MB, 700 MB unpacked, into " + check.converter.toolsFolder + ". Nothing else on your computer changes.",
                         noPython: Qt.platform.os === "windows" ? "Install it from python.org (any version from 3.8), then look again. Node.js isn't needed: the game fetches its own."
                                                                : "Install python3 with your system's package manager (any version from 3.8), then look again. Node.js isn't needed: the game fetches its own." })[check.state_]
            }
        }
        Button {
            id: act

            objectName: "toolsAct"
            x: parent.width - width - 12
            y: 12
            visible: check.state_ === "missing" || check.state_ === "noPython"
            size: "sm"
            variant: check.state_ === "missing" ? "primary" : "secondary"
            text: check.state_ === "missing" ? "Download" : "Look again"
            enabled: check.converter.running === ""
            onClicked: check.state_ === "missing" ? check.converter.fetchTools() : check.converter.look()
        }
    }
}
