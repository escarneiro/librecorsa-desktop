pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"
import "texts.js" as Texts

// The Garage (the web's EngineersGarage): the car, the setups saved by name, and the car's setup sheet page by page.
// Its lists and values are a GarageModel's (garage_model.hpp): each change goes to the car at once and is kept for
// the car's model. In the title screen's Garage panel and on the pause menu's Garage screen.
Column {
    id: sheet

    required property QtObject scene
    readonly property QtObject model: scene.garage
    /// The title screen's car: title, classId, year, quality, picture, livery, swatch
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
    readonly property var tabNames: ({ aero: "tabAero", geometry: "tabGeometry", mechanical: "tabMechanical" })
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

        Column {
            width: parent.width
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
                    source: sheet.car.picture || ""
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
            // No livery picker in this version: the car's own paint
            SettingRow {
                label: sheet.texts.livery
                hint: sheet.car.livery || sheet.texts.factoryLivery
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

        Row {
            width: parent.width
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
                        width: parent.width - remove.width - parent.spacing
                        size: "sm"
                        variant: "ghost"
                        text: entry.modelData.name
                        onClicked: sheet.model.loadPreset(entry.modelData.id)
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
