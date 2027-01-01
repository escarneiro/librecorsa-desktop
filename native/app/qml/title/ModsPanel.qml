pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The Mods panel, in two pages: bringing content in (a mod package from an archive or a folder, or another game's cars and
// circuits, which are converted into packages) with the folder it goes to; and the installed packages, switched on and off
// or removed. What a package adds joins the game's lists when it starts, so a change asks for a restart. Files are chosen on
// the shelf (PackageShelf), which takes the page's place meanwhile.
Column {
    id: panel

    /// ModsModel
    required property QtObject mods
    /// "import" or "installed"
    property string page: "import"
    /// "archive", "folder", "game" or "place" while something is chosen
    property string choosing: ""
    property var removing: ({})
    property string filter: "all"

    signal restart

    /// B / Esc: from the shelf back to the page
    function goBack() {
        if (choosing === "")
            return false;
        const from = ({ archive: importArchive, folder: importFolder, game: importGame, place: changeFolder })[choosing];
        choosing = "";
        from.forceActiveFocus();
        return true;
    }
    function choose(kind, path) {
        mods.forgetNote();
        if (kind === "game") {
            mods.pickAll(false);
            mods.converter.look();
        }
        page = "import";
        mods.look(path || "", kind);
        choosing = kind;
        shelf.start();
    }

    readonly property string docs: "https://docs.librecorsa.org/modding/"
    /// Those the filter shows, by their place in the list
    readonly property var shown: {
        const out = [];
        mods.packages.forEach((p, i) => {
            if (filter === "all" || (filter === "off" ? !p.on : p.kind === filter))
                out.push(i);
        });
        return out;
    }

    spacing: 16

    Component.onCompleted: mods.refresh()

    Item {
        width: parent.width
        height: pages.height
        visible: panel.choosing === ""

        Tabs {
            id: pages

            objectName: "modsPages"
            tabs: [{ id: "import", label: "Import", icon: "add" },
                   { id: "installed", label: "Installed", icon: "mods", badge: panel.mods.packages.length > 0 ? String(panel.mods.packages.length) : "" }]
            value: panel.page
            onChosen: id => panel.page = id
        }
        LinkText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: "How to make a mod"
            href: panel.docs
        }
    }

    Well {
        width: parent.width
        height: again.height + 20
        visible: panel.mods.restartNeeded && panel.choosing === ""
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
            icon: "restart"
            text: "Restart now"
            enabled: panel.mods.busy === "" && panel.mods.converter.running === ""
            onClicked: panel.restart()
        }
    }

    ConverterCard {
        objectName: "converterCard"
        width: parent.width
        visible: tells && panel.page === "import"
        converter: panel.mods.converter
    }

    PackageShelf {
        id: shelf

        objectName: "packageShelf"
        width: parent.width
        visible: panel.choosing !== ""
        mods: panel.mods
        what: panel.choosing || "archive"
        onChosen: path => {
            const place = panel.choosing === "place";
            panel.goBack();
            place ? panel.mods.useFolder(path) : panel.mods.importFrom(path);
        }
        onCancelled: panel.goBack()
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
        height: said.height + 24
        visible: panel.mods.note.title !== undefined && panel.choosing === ""

        Column {
            id: said

            // An archive that has to be unpacked first is no use to the converter
            readonly property bool convertible: ["ac-car", "ac-track", "sd"].includes(panel.mods.note.foreign || "")

            x: 14
            y: 12
            width: parent.width - 28
            spacing: 8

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
            Button {
                objectName: "modsConvertIt"
                visible: said.convertible
                size: "sm"
                variant: "primary"
                text: "Convert it into one"
                onClicked: panel.choose("game", panel.mods.note.path)
            }
        }
    }

    Column {
        width: parent.width
        spacing: 16
        visible: panel.choosing === "" && panel.page === "import"

        UiText {
            width: Math.min(720, parent.width)
            role: "body"
            wrapMode: Text.Wrap
            text: "Mods add cars, circuits and liveries. They hold data only, never code."
        }
        Grid {
            id: ways

            readonly property int across: width >= 720 ? 3 : 1
            readonly property real tileWidth: (width - (across - 1) * columnSpacing) / across
            readonly property real tileHeight: Math.max(importArchive.implicitHeight, importFolder.implicitHeight, importGame.implicitHeight)

            width: parent.width
            columns: across
            columnSpacing: 12
            rowSpacing: 12

            SourceTile {
                id: importArchive

                objectName: "modsImportArchive"
                width: ways.tileWidth
                height: ways.tileHeight
                icon: "mods"
                title: "Import .zip, .7z or .rar"
                text: "A LibreCorsa mod package, as downloaded."
                disabled: panel.mods.busy !== ""
                onClicked: panel.choose("archive")
            }
            SourceTile {
                id: importFolder

                objectName: "modsImportFolder"
                width: ways.tileWidth
                height: ways.tileHeight
                icon: "browse"
                title: "Import folder"
                text: "A mod package that is unpacked already."
                disabled: panel.mods.busy !== ""
                onClicked: panel.choose("folder")
            }
            SourceTile {
                id: importGame

                objectName: "modsImportGame"
                width: ways.tileWidth
                height: ways.tileHeight
                icon: "random"
                title: "From another game"
                text: "Assetto Corsa's and Speed Dreams' cars and circuits, converted for you."
                disabled: panel.mods.busy !== "" || panel.mods.converter.running !== ""
                onClicked: panel.choose("game")
            }
        }

        Rectangle {
            width: parent.width
            height: Math.max(place.height, folderButtons.height) + 32
            radius: Theme.tileRadius
            color: Theme.white(0.03)
            border.width: 1
            border.color: panel.mods.folderThere ? Theme.line : Theme.caution

            Column {
                id: place

                x: 18
                anchors.verticalCenter: parent.verticalCenter
                width: folderButtons.x - 34
                spacing: 4

                Row {
                    spacing: 8

                    UiText {
                        role: "rowLabel"
                        text: "Mods folder"
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "outline"
                        text: panel.mods.usualFolder ? "Default" : "Your choice"
                    }
                }
                UiText {
                    objectName: "modsFolder"
                    width: parent.width
                    role: "mono"
                    size: 12
                    color: Theme.fog
                    wrapMode: Text.WrapAnywhere
                    text: panel.mods.folder
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    wrapMode: Text.Wrap
                    color: panel.mods.folderThere ? Theme.slate : Theme.caution
                    text: panel.mods.folderThere ? "Imports go here. Packages you put here yourself are found too."
                                                 : "This folder isn't there now: is its disk connected?"
                }
            }
            Row {
                id: folderButtons

                x: parent.width - width - 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Button {
                    objectName: "modsUsualFolder"
                    visible: !panel.mods.usualFolder
                    enabled: changeFolder.enabled
                    size: "sm"
                    variant: "ghost"
                    text: "Use default"
                    onClicked: {
                        changeFolder.forceActiveFocus();
                        panel.mods.useFolder("");
                    }
                }
                Button {
                    id: changeFolder

                    objectName: "modsChangeFolder"
                    enabled: panel.mods.busy === "" && panel.mods.converter.running === ""
                    size: "sm"
                    text: "Change"
                    onClicked: panel.choose("place")
                }
                Button {
                    objectName: "modsOpenFolder"
                    size: "sm"
                    icon: "externalLink"
                    text: "Open"
                    onClicked: panel.mods.openFolder()
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 12
        visible: panel.choosing === "" && panel.page === "installed"

        UiText {
            width: parent.width
            visible: panel.mods.packages.length === 0
            topPadding: 32
            bottomPadding: 32
            horizontalAlignment: Text.AlignHCenter
            role: "body"
            wrapMode: Text.Wrap
            text: "No mods installed yet. Bring some in under Import."
        }
        Segmented {
            objectName: "modsFilter"
            visible: panel.mods.packages.length > 3
            size: "sm"
            options: {
                const n = kind => panel.mods.packages.filter(p => kind === "off" ? !p.on : p.kind === kind).length;
                const out = [{ id: "all", label: "All" }];
                for (const o of [["car", "Cars"], ["circuit", "Circuits"], ["livery", "Liveries"], ["off", "Switched off"]])
                    if (n(o[0]) > 0 || panel.filter === o[0])
                        out.push({ id: o[0], label: o[1] + " " + n(o[0]) });
                return out;
            }
            value: panel.filter
            onChosen: id => panel.filter = id
        }
        Column {
            width: parent.width
            spacing: 8

            // Over a count: switching one doesn't make the rows anew, which would lose the cursor
            Repeater {
                model: panel.shown.length

                delegate: PackageRow {}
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
            pages.forceActiveFocus();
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

    component PackageRow: Rectangle {
        id: row

        required property int index
        readonly property var pack: panel.mods.packages[panel.shown[index]] || ({})
        readonly property bool isOn: pack.on === true && pack.usable === true
        // The server's newer version of a downloaded one, or its download: {size, state, progress, error}
        readonly property var update: panel.mods.updates[pack.id || ""] || null
        readonly property bool updating: update !== null && ["queued", "downloading", "checking"].indexOf(update.state) >= 0

        objectName: "package-" + (pack.id || "")
        width: parent ? parent.width : 0
        height: lines.height + 24
        radius: Theme.tileRadius
        color: Theme.white(0.03)
        border.width: 1
        border.color: Theme.line

        Column {
            id: lines

            x: 12
            y: 12
            width: parent.width - 28
            spacing: 6

            Item {
                width: parent.width
                height: Math.max(words.height, picture.height)

                Rectangle {
                    id: picture

                    width: 96
                    height: 54
                    radius: Theme.nubRadius
                    color: Theme.titanium
                    clip: true
                    opacity: row.isOn ? 1 : 0.4

                    Icon {
                        anchors.centerIn: parent
                        visible: view.status !== Image.Ready
                        name: ({ car: "car", circuit: "circuit", livery: "livery" })[row.pack.kind] || "warning"
                        size: 24
                        colour: Theme.slate
                    }
                    Image {
                        id: view

                        anchors.fill: parent
                        asynchronous: true
                        source: row.pack.picture || ""
                        sourceSize.width: 192
                        fillMode: Image.PreserveAspectCrop
                    }
                }
                Column {
                    id: words

                    anchors.verticalCenter: parent.verticalCenter
                    x: picture.width + 14
                    width: controls.x - 12 - x

                    // A long name is cut short, never its version
                    Row {
                        spacing: 6

                        UiText {
                            width: Math.min(implicitWidth, words.width - version.width - 6)
                            role: "rowLabel"
                            color: row.isOn ? Theme.chalk : Theme.slate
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

                    // One of another folder can only be switched off here
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.pack.removable !== true || row.pack.downloaded === true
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
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.updating
                        role: "hint"
                        text: !row.update ? ""
                            : row.update.state === "queued" ? "Waiting to update"
                            : row.update.state === "checking" ? "Checking the update"
                            : "Updating " + Math.floor(row.update.progress * 100) + " %"
                    }
                    Button {
                        objectName: "packageUpdate"
                        visible: row.update !== null
                        variant: row.updating ? "ghost" : "primary"
                        size: "sm"
                        icon: row.updating ? "" : "download"
                        text: row.updating ? "Cancel"
                            : row.update && row.update.state === "failed" ? "Try again"
                            : "Update" + (row.update && row.update.size ? ", " + row.update.size : "")
                        onClicked: row.updating ? panel.mods.cancelUpdate(row.pack.id) : panel.mods.updatePackage(row.pack.id)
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
            UiText {
                width: parent.width
                visible: row.update !== null && row.update.state === "failed"
                role: "hint"
                color: Theme.caution
                wrapMode: Text.Wrap
                text: row.update ? row.update.error : ""
            }
        }
    }
}
