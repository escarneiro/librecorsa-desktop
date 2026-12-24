pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../title" as Title
import "../ui"
import "texts.js" as Texts

// The Garage (the web's EngineersGarage): the car, the setups saved by name, and the car's setup sheet page by page.
// Its lists and values are a GarageModel's (garage_model.hpp): each change goes to the car at once and is kept for
// the car's model. In the title screen's Garage panel and on the pause menu's Garage screen.
Column {
    id: sheet

    required property QtObject scene
    readonly property QtObject model: scene.garage
    /// The title screen's car: title, classId, year, quality, picture, livery, swatch, id, skin, skins
    property var car: ({})
    property string className
    property string classColour
    property var qualityBadges: ({})
    /// Change car is offered (the title screen's; the pause menu's isn't ported)
    property bool canChangeCar: true

    signal changeCar
    /// The assists row's Settings: Settings › Driving
    signal openSettings

    readonly property var texts: Texts.texts
    /// A menu.garage text with its {names} filled in
    function tx(key, args) {
        let out = texts[key] || key;
        for (const name in (args || {}))
            out = out.split("{" + name + "}").join(String(args[name]));
        return out;
    }
    /// The import panel, and its list of files
    property bool importOpen: false
    property bool filesOpen: false
    property var files: []
    readonly property var preview: importOpen ? model.preview(codeField.text) : ({ valid: false })
    /// The summary line of a shared setup (`summarizeSharedSetup`)
    function summary(p) {
        const parts = [];
        const aero = { low_downforce: "share.aeroLow", balanced: "share.aeroBalanced", high_downforce: "share.aeroHigh" };
        if (p.aero)
            parts.push(texts[aero[p.aero]]);
        if (p.compound)
            parts.push(texts["share." + p.compound]);
        if (p.chassisChanges > 0)
            parts.push(tx(p.chassisChanges === 1 ? "share.chassisChange" : "share.chassisChanges", { count: p.chassisChanges }));
        if (p.brakeBias)
            parts.push(tx("share.brakeBias", { bias: p.brakeBias }));
        if (parts.length === 0)
            parts.push(texts["share.baseline"]);
        return parts.join(" · ");
    }
    function applyImport(save) {
        model.applyCode(codeField.text, save);
        codeField.text = "";
        importOpen = false;
        filesOpen = false;
    }
    function focusChangeCar() {
        change.forceActiveFocus();
    }

    property string pageId: ""
    readonly property var pages: model.pages
    readonly property var page: pages.find(p => p.id === pageId) || pages[0] || ({ id: "", label: "", rows: [], extras: [] })
    readonly property var values: model.values
    readonly property var counts: model.changedCounts
    readonly property var emptyValue: ({ value: 0, text: "", baseText: "", changed: false })
    /// The short tab names of the long pages (the web's `TAB_NAME`)
    readonly property var tabNames: ({
        aero: "tabAero",
        geometry: "tabGeometry",
        mechanical: "tabMechanical",
        chassis: "tabChassis",
        drivetrain: "tabDrivetrain",
        brakesAero: "tabBrakesAero"
    })
    /// The package on the car: one that is the balanced one's wings counts as it
    readonly property string aeroPackage: model.aeroPackages.includes(model.aeroPackage) ? model.aeroPackage : "balanced"
    readonly property var assistWords: ({ pro: texts.assistOff, semi_pro: texts.assistTcAbs, assisted: texts.assistFull })

    width: parent ? parent.width : 0
    spacing: 12

    // The car: its badges and picture, and the livery
    Card {
        width: parent.width
        title: sheet.car.title || ""
        description: sheet.tx("carFacts", { carClass: sheet.className, year: sheet.car.year || "" })
        action: Button {
            id: change

            objectName: "changeCar"
            visible: sheet.canChangeCar
            size: "sm"
            variant: "secondary"
            icon: "car"
            text: sheet.texts.changeCar
            Nav.entry: sheet.canChangeCar
            onClicked: sheet.changeCar()
        }

        // Its picture, and beside it (below on a narrow sheet) the liveries, which it previews
        Item {
            id: carBox

            readonly property bool picker: (sheet.car.skins || []).length > 0
            readonly property bool beside: picker && width >= 560

            width: parent.width
            height: beside ? Math.max(picture.height, livery.height) : picture.height + 8 + livery.height

            Column {
                id: picture

                width: carBox.beside ? Math.round((carBox.width - 20) / 2.15) : carBox.width
                spacing: 4

                Row {
                    spacing: 6
                    bottomPadding: 4

                    Badge {
                        text: sheet.className
                        colour: sheet.classColour
                        size: "sm"
                    }
                    Badge {
                        readonly property var look: sheet.qualityBadges[sheet.car.quality || ""]

                        visible: look !== undefined
                        text: look ? look[0] : ""
                        tone: look ? look[1] : "neutral"
                        size: "sm"
                        dot: "still"
                    }
                }
                Well {
                    width: parent.width
                    height: Math.min(176, Math.round(width * 9 / 16))

                    Image {
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: status === Image.Ready
                        source: liveries.previewPicture || sheet.car.picture || ""
                        retainWhileLoading: true
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        mipmap: true
                    }
                    Icon {
                        anchors.centerIn: parent
                        visible: !sheet.car.picture
                        name: "car"
                        size: 32
                        colour: Theme.slate
                    }
                }
            }
            Column {
                id: livery

                x: carBox.beside ? picture.width + 20 : 0
                y: carBox.beside ? 0 : picture.height + 8
                width: carBox.width - x
                topPadding: carBox.picker ? 8 : 0
                spacing: 8

                UiText {
                    role: "rowLabel"
                    visible: carBox.picker
                    text: sheet.texts.livery
                }
                Title.LiveryPicker {
                    id: liveries

                    objectName: "garageLiveries"
                    width: parent.width
                    visible: carBox.picker
                    carId: sheet.car.id || ""
                    skins: sheet.car.skins || []
                    value: sheet.car.skin || ""
                    gap: Theme.carbon
                    onChosen: id => sheet.scene.chooseSkin(sheet.car.id, id)
                }
                SettingRow {
                    visible: !carBox.picker
                    label: sheet.texts.livery
                    hint: sheet.car.livery || sheet.texts.factoryLivery
                }
            }
        }
    }

    // The setups saved by name
    Card {
        width: parent.width
        title: sheet.texts.savedSetups
        action: Button {
            objectName: "garageResetAll"
            size: "sm"
            variant: "ghost"
            icon: "reset"
            text: sheet.texts.resetAll
            Nav.skip: true
            onClicked: sheet.model.resetAll()
        }

        // The name and Save, then the share buttons beside them, or below on a narrow sheet
        Flow {
            id: saveFlow

            width: parent.width
            spacing: 8

            // 18rem at least for the name and Save, as the web's
            readonly property bool oneLine: width - shareRow.width - spacing >= 288 + save.width + 8

            Row {
                width: saveFlow.oneLine ? saveFlow.width - shareRow.width - saveFlow.spacing : saveFlow.width
                spacing: 8

                TextField {
                    id: nameField

                    objectName: "garageName"
                    width: parent.width - save.width - parent.spacing
                    label: sheet.texts.name
                    placeholder: sheet.texts.namePlaceholder
                    maximumLength: 32
                    onAccepted: sheet.save()
                }
                Button {
                    id: save

                    objectName: "garageSave"
                    anchors.bottom: parent.bottom
                    size: "md"
                    variant: "secondary"
                    icon: "add"
                    text: sheet.texts.save
                    onClicked: sheet.save()
                }
            }
            // The field's height, so the row reads as one line beside it
            Item {
                width: shareRow.width
                height: saveFlow.oneLine ? nameField.height : shareRow.height

                Row {
                    id: shareRow

                    anchors.bottom: parent.bottom
                    spacing: 8

                    Button {
                        objectName: "garageShareCode"
                        size: "md"
                        variant: "secondary"
                        icon: sheet.model.copied === "current" ? "copied" : "share"
                        text: sheet.model.copied === "current" ? sheet.texts.shareCodeCopied : sheet.texts.shareCode
                        onClicked: sheet.model.copyCode("", nameField.text)
                    }
                    Button {
                        objectName: "garageImport"
                        size: "md"
                        variant: sheet.importOpen ? "primary" : "secondary"
                        icon: "copy"
                        text: sheet.texts["import"]
                        onClicked: {
                            sheet.importOpen = !sheet.importOpen;
                            sheet.filesOpen = false;
                        }
                    }
                    IconButton {
                        objectName: "garageExport"
                        size: "md"
                        variant: "secondary"
                        icon: "download"
                        label: sheet.texts.exportAria
                        onClicked: sheet.model.exportFile(nameField.text, sheet.car.title || "")
                    }
                }
            }
        }
        // A code or JSON pasted, or a file read, and what it holds
        Item {
            objectName: "garageImportPanel"
            width: parent.width
            height: visible ? importWell.height + 8 : 0
            visible: sheet.importOpen

            Well {
                id: importWell

                y: 8
                width: parent.width
                height: importColumn.height + 24
                color: Qt.rgba(Theme.well.r, Theme.well.g, Theme.well.b, 0.8)
                radius: Theme.tileRadius

                Column {
                    id: importColumn

                    x: 12
                    y: 12
                    width: parent.width - 24
                    spacing: 8

                    Row {
                        width: parent.width
                        spacing: 8

                        TextField {
                            id: codeField

                            objectName: "garageCode"
                            width: parent.width - loadFile.width - parent.spacing
                            label: sheet.texts.pasteLabel
                            placeholder: "LC1-..."
                        }
                        Button {
                            id: loadFile

                            objectName: "garageLoadFile"
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 6
                            size: "sm"
                            variant: sheet.filesOpen ? "primary" : "secondary"
                            text: sheet.texts.loadFile
                            onClicked: {
                                sheet.files = sheet.model.importFiles();
                                sheet.filesOpen = !sheet.filesOpen;
                            }
                        }
                    }
                    // The port's own: the .json files of the usual folders, where a browser would open a picker
                    Column {
                        objectName: "garageFiles"
                        width: parent.width
                        visible: sheet.filesOpen
                        spacing: 2

                        UiText {
                            width: parent.width
                            role: "hint"
                            wrapMode: Text.Wrap
                            text: sheet.files.length > 0 ? sheet.tx("port.filesHint") : sheet.tx("port.noFiles")
                        }
                        Repeater {
                            model: sheet.filesOpen ? sheet.files : []

                            Button {
                                id: fileEntry

                                required property var modelData

                                objectName: "garageFile-" + modelData.name
                                width: parent.width
                                size: "sm"
                                variant: "ghost"
                                text: modelData.name + "  ·  " + modelData.folder
                                onClicked: {
                                    const code = sheet.model.readFile(fileEntry.modelData.path);
                                    sheet.filesOpen = false;
                                    if (code !== "")
                                        codeField.text = code;
                                }
                            }
                        }
                    }
                    // What the text holds, with Apply and Save & apply
                    Rectangle {
                        objectName: "garagePreview"
                        width: parent.width
                        height: previewColumn.height + 20
                        visible: codeField.text.trim() !== "" && sheet.preview.valid === true
                        radius: Theme.rowRadius
                        color: Qt.rgba(Theme.carbon.r, Theme.carbon.g, Theme.carbon.b, 0.8)
                        border.width: 1
                        border.color: Qt.rgba(1, 1, 1, 0.1)

                        Column {
                            id: previewColumn

                            x: 10
                            y: 10
                            width: parent.width - 20
                            spacing: 8

                            Item {
                                width: parent.width
                                height: Math.max(previewName.height, previewCar.height)

                                UiText {
                                    id: previewName

                                    width: parent.width - previewCar.width - 8
                                    role: "body"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: Theme.chalk
                                    elide: Text.ElideRight
                                    text: sheet.preview.name || sheet.texts.sharedSetup
                                }
                                UiText {
                                    id: previewCar

                                    anchors.right: parent.right
                                    role: "mono"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: Theme.fog
                                    text: sheet.preview.car || ""
                                }
                            }
                            UiText {
                                width: parent.width
                                role: "hint"
                                wrapMode: Text.Wrap
                                text: sheet.summary(sheet.preview)
                            }
                            UiText {
                                width: parent.width
                                visible: sheet.preview.differentCar === true
                                role: "body"
                                font.pixelSize: 12
                                color: Theme.caution
                                wrapMode: Text.Wrap
                                text: sheet.tx("builtFor", { car: sheet.preview.car || "" })
                            }
                            Row {
                                spacing: 6

                                Button {
                                    objectName: "garageApply"
                                    size: "sm"
                                    variant: "primary"
                                    text: sheet.texts.apply
                                    onClicked: sheet.applyImport(false)
                                }
                                Button {
                                    objectName: "garageSaveApply"
                                    size: "sm"
                                    variant: "secondary"
                                    text: sheet.texts.saveApply
                                    onClicked: sheet.applyImport(true)
                                }
                            }
                        }
                    }
                    UiText {
                        objectName: "garageInvalidCode"
                        width: parent.width
                        visible: codeField.text.trim() !== "" && sheet.preview.valid !== true
                        role: "body"
                        font.pixelSize: 12
                        color: Theme.loss
                        wrapMode: Text.Wrap
                        text: sheet.texts.invalidCode
                    }
                }
            }
        }
        // Two columns, so a row isn't a line of empty button
        Grid {
            objectName: "garagePresets"
            width: parent.width
            visible: sheet.model.presets.length > 0
            columns: width >= 640 ? 2 : 1
            columnSpacing: 12
            rowSpacing: 4
            topPadding: 8

            Repeater {
                model: sheet.model.presets

                Row {
                    id: entry

                    required property var modelData

                    width: (parent.width - (parent.columns - 1) * parent.columnSpacing) / parent.columns
                    spacing: 4

                    Button {
                        objectName: "preset-" + entry.modelData.name
                        width: parent.width - copy.width - remove.width - 2 * parent.spacing
                        size: "sm"
                        variant: "ghost"
                        text: entry.modelData.name
                        onClicked: sheet.model.loadPreset(entry.modelData.id)
                    }
                    IconButton {
                        id: copy

                        objectName: "sharePreset-" + entry.modelData.name
                        size: "sm"
                        variant: "ghost"
                        icon: sheet.model.copied === entry.modelData.id ? "copied" : "share"
                        label: sheet.tx("copyAria", { name: entry.modelData.name })
                        onClicked: sheet.model.copyCode(entry.modelData.id, "")
                    }
                    IconButton {
                        id: remove

                        objectName: "deletePreset-" + entry.modelData.name
                        size: "sm"
                        variant: "ghost"
                        icon: "delete"
                        label: sheet.tx("deleteAria", { name: entry.modelData.name })
                        onClicked: sheet.model.deletePreset(entry.modelData.id)
                    }
                }
            }
        }
        UiText {
            width: parent.width
            visible: sheet.model.presets.length === 0
            topPadding: 4
            role: "hint"
            wrapMode: Text.Wrap
            text: sheet.texts.noSetups
        }
        // The last thing done; Undo where it can be
        Item {
            objectName: "garageNote"
            width: parent.width
            height: note.height + 8
            visible: sheet.model.note.key !== undefined

            Toast {
                id: note

                y: 8
                width: parent.width
                endRoom: noteActions.visible ? noteActions.width + 8 : 0
                text: sheet.model.note.key !== undefined ? sheet.tx(sheet.model.note.key, sheet.model.note) : ""
            }
            Row {
                id: noteActions

                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: note.verticalCenter
                visible: sheet.model.note.undo === true
                spacing: 4

                Button {
                    objectName: "garageUndo"
                    size: "sm"
                    variant: "ghost"
                    text: sheet.texts.undo
                    onClicked: sheet.model.undo()
                }
                IconButton {
                    size: "sm"
                    variant: "ghost"
                    icon: "close"
                    label: sheet.texts.dismiss
                    onClicked: sheet.model.dismissNote()
                }
            }
        }
    }

    // The sheet's pages
    Tabs {
        objectName: "garagePages"
        width: parent.width
        Nav.zone: "garage-pages"
        size: "sm"
        value: sheet.page.id
        tabs: sheet.pages.map(p => {
            const key = sheet.tabNames[p.id];
            // A page whose own name is already short keeps it
            const short = key && sheet.texts[key] !== p.label ? sheet.texts[key] : "";
            const n = sheet.counts[p.id] || 0;
            return { id: p.id, label: short || p.label, dot: n > 0 ? Theme.info : "" };
        })
        onChosen: id => sheet.pageId = id
    }

    Card {
        objectName: "garagePage"
        width: parent.width
        action: Button {
            objectName: "garageResetPage"
            readonly property int count: sheet.counts[sheet.page.id] || 0

            visible: count > 0
            size: "sm"
            variant: "ghost"
            icon: "reset"
            text: sheet.tx("resetPage", { count: count })
            Nav.skip: true
            onClicked: sheet.model.resetPage(sheet.page.id)
        }

        // The choices above the rows (those this version has)
        SettingRow {
            visible: sheet.page.extras.includes("compound") && sheet.model.onlyTyre !== ""
            label: sheet.texts.tyreCompound
            hint: sheet.tx("specCompound", { tyre: sheet.model.onlyTyre })
        }
        SettingRow {
            objectName: "row-compound"
            visible: sheet.page.extras.includes("compound") && sheet.model.compounds.length > 0
            stacked: true
            label: sheet.texts.tyreCompound

            Segmented {
                width: parent.parent.parent.width - 16
                fill: true
                byContent: true
                value: sheet.model.compound
                options: sheet.model.compounds.map(id => ({ id: id, label: sheet.texts["compound." + id], icon: id }))
                iconPart: CompoundGlyph {
                    property string icon
                    compound: icon
                }
                onChosen: id => sheet.model.setCompound(id)
            }
        }
        SettingRow {
            objectName: "row-aeroPackage"
            visible: sheet.page.extras.includes("aeroPackage") && sheet.model.choosesAero
            stacked: true
            label: sheet.texts.aeroPackage
            hint: {
                const hints = { low_downforce: "lowDownforceHint", balanced: "balancedHint", high_downforce: "highDownforceHint" };
                const kind = sheet.aeroPackage;
                const effect = sheet.model.aeroEffect;
                // Empty with only one package beside the balanced one, and that one on the car
                return effect.speed === undefined ? sheet.texts[hints[kind]] : sheet.texts[hints[kind]] + " "
                    + sheet.tx(kind === "balanced" ? "aeroPackageRange" : "aeroPackageVsBalanced", effect);
            }

            Segmented {
                width: parent.parent.parent.width - 16
                fill: true
                value: sheet.aeroPackage
                options: [
                    { id: "low_downforce", label: sheet.texts.lowDownforce },
                    { id: "balanced", label: sheet.texts.balanced },
                    { id: "high_downforce", label: sheet.texts.highDownforce }
                ].filter(o => sheet.model.aeroPackages.includes(o.id))
                onChosen: id => sheet.model.setAeroPackage(id)
            }
        }
        SettingRow {
            objectName: "row-assists"
            visible: sheet.page.extras.includes("assists")
            label: sheet.texts.assists
            hint: {
                const preset = sheet.scene.settingValues.assistPreset;
                return sheet.assistWords[preset] || preset || "";
            }

            Button {
                size: "sm"
                variant: "secondary"
                icon: "settings"
                text: sheet.texts.settings
                onClicked: sheet.openSettings()
            }
        }
        Repeater {
            model: sheet.page.rows

            Loader {
                id: any

                required property var modelData

                width: parent.width
                sourceComponent: modelData.toggle ? toggleRow : sliderRow
                onLoaded: item.row = Qt.binding(() => any.modelData)
            }
        }
    }

    // The live car's tyres and brakes, on a page that has them, while a car is out
    Card {
        objectName: "garageTyresNow"
        visible: sheet.page.extras.includes("liveTyres") && sheet.model.liveTyres.corners !== undefined
        width: parent.width
        title: sheet.texts.tyresNow

        TyreCard {
            width: parent.width
            readings: sheet.model.liveTyres
            texts: sheet.texts
        }
    }
    readonly property bool watchesTyres: visible && page.extras.includes("liveTyres")
    onWatchesTyresChanged: model.watching = watchesTyres

    function save() {
        model.savePreset(nameField.text);
        nameField.text = "";
    }

    // One row of the sheet: the label, a hint, the control; a changed one shows the dot and resets
    component SetupRow: SettingRow {
        id: r

        property var row: ({ id: "", label: "", dial: "", tuner: false, base: 0, min: 0, max: 1, step: 1, more: "", less: "" })
        readonly property var v: sheet.values[row.id] || sheet.emptyValue
        /// Which way it last moved: the dials have no baseline, so their hint follows it
        property int moved: 0
        readonly property bool near: activeFocus || hovered
        readonly property int invert: row.invert ? -1 : 1
        readonly property int way: (row.tuner ? moved : Math.sign(v.value - row.base)) * invert

        function change(value) {
            if (value !== v.value)
                moved = Math.sign(value - v.value);
            sheet.model.setValue(row.id, value);
        }

        objectName: "row-" + row.id
        label: row.dial ? sheet.texts[row.dial] : row.label
        hint: {
            const right = invert > 0 ? row.more : row.less;
            const left = invert > 0 ? row.less : row.more;
            if (near)
                return sheet.tx("hintBothWays", { right: right, left: left });
            return way > 0 ? row.more : way < 0 ? row.less : "";
        }
        changed: v.changed
        resettable: v.changed
        resetLabel: sheet.tx("resetRow", { setting: label.toLowerCase(), value: v.baseText })
        onReset: change(row.base)
    }
    Component {
        id: sliderRow

        SetupRow {
            id: r

            Slider {
                objectName: "control-" + r.row.id
                value: r.v.value
                from: r.row.min
                to: r.row.max
                step: r.row.step
                format: x => sheet.model.textOf(r.row.id, x)
                defaultValue: r.row.tuner ? undefined : r.row.base
                onMoved: x => r.change(x)
            }
        }
    }
    Component {
        id: toggleRow

        SetupRow {
            id: r

            Segmented {
                objectName: "control-" + r.row.id
                value: r.v.value >= 1 ? "on" : "off"
                options: [{ id: "off", label: sheet.texts.toggleOff }, { id: "on", label: sheet.texts.toggleOn }]
                onChosen: id => r.change(id === "on" ? 1 : 0)
            }
        }
    }
}
