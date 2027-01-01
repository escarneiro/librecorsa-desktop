import QtQuick
import LibreCorsa.Native
import "../ui"
import "../career" as Career

// A room's host gives a driver their car number and team, kept by the driver's name (the web's EntryDialog)
Career.ModalSheet {
    id: card

    required property QtObject room
    property var driver: ({})

    function ask(row) {
        driver = row;
        number.text = row.number ?? "";
        team.text = row.team ?? "";
        number.error = "";
        open();
    }
    function save() {
        number.error = room.setEntry(driver.peer, number.text, team.text);
        if (number.error === "")
            close();
    }

    objectName: "roomEntryCard"
    title: `Number and team: ${driver.name ?? ""}`

    TextField {
        id: number

        objectName: "entryNumber"
        Nav.zone: "modalMain"
        width: 160
        label: "Car number"
        hint: "Up to 3 digits. 07 and 7 are different numbers."
        maximumLength: 4
        onTextChanged: error = ""
        onAccepted: card.save()
    }
    TextField {
        id: team

        objectName: "entryTeam"
        Nav.zone: "modalMain"
        width: parent.width
        label: "Team"
        hint: "Leave it empty for no team"
        maximumLength: 32
        onAccepted: card.save()
    }
    UiText {
        width: parent.width
        role: "hint"
        wrapMode: Text.Wrap
        text: "Kept for this driver's name on this computer, for the next race night too. Shown in the lobby and to those who watch."
    }
    footer: Row {
        anchors.right: parent ? parent.right : undefined
        spacing: 8

        Button {
            variant: "ghost"
            text: "Cancel"
            onClicked: card.dismiss()
        }
        Button {
            objectName: "entrySave"
            variant: "primary"
            text: "Save"
            onClicked: card.save()
        }
    }
}
