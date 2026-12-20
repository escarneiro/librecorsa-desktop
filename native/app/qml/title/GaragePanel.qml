import QtQuick
import LibreCorsa.Native
import "../ui"

// The car Drive starts with: what it is, its tyres and livery, the assists on. Its setup and the cars to choose from
// come in steps 5.5 and 5.6; `--car` opens another.
Column {
    id: panel

    property var car: ({})
    property string className
    property string classColour

    width: parent ? parent.width : 0
    spacing: 16

    Column {
        width: parent.width
        spacing: 8

        UiText {
            width: parent.width
            role: "h3"
            size: 24
            wrapMode: Text.Wrap
            text: panel.car.title || ""
        }
        Badge {
            text: panel.className
            colour: panel.classColour
            size: "sm"
        }
    }

    Facts {
        width: parent.width
        rows: {
            const list = [];
            if (panel.car.tyres)
                list.push({ label: "Tyres", value: panel.car.tyres });
            if (panel.car.livery)
                list.push({ label: "Livery", value: panel.car.livery, swatch: panel.car.swatch || [] });
            list.push({ label: "Assists", value: "TC + ABS" });
            return list;
        }
    }

    UiText {
        width: parent.width
        role: "hint"
        size: 13
        wrapMode: Text.Wrap
        text: "The only car in this version so far. Another opens with --car FILE, a converted mod's model."
    }
}
