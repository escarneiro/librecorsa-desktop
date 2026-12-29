import QtQuick
import "../ui"

// Every gamepad, wheel and other device plugged in, and which of them drives (the web's ConnectedDevicesCard)
Column {
    id: card

    required property QtObject bindings

    readonly property var kinds: ({ wheel: "Wheel", controller: "Controller", other: "Other device" })

    function count(n, one, many) {
        return `${n} ${n === 1 ? one : many}`;
    }

    spacing: 8

    Repeater {
        model: card.bindings.devices

        Rectangle {
            id: plate

            required property var modelData

            objectName: "device-" + modelData.kind
            width: card.width
            height: 48
            radius: Theme.tileRadius
            color: Theme.white(0.02)
            border.width: 1
            border.color: Theme.line

            Badge {
                id: kind

                x: 14
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                tone: plate.modelData.drives ? "good" : "neutral"
                dot: "still"
                text: card.kinds[plate.modelData.kind]
            }
            UiText {
                anchors.left: kind.right
                anchors.leftMargin: 10
                anchors.right: figures.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                role: "body"
                elide: Text.ElideRight
                text: plate.modelData.name
            }
            UiText {
                id: figures

                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                role: "hint"
                // A gamepad's are the same whatever the make
                text: [plate.modelData.drives ? "Drives the car" : "", plate.modelData.kind === "controller" ? ""
                    : card.count(plate.modelData.axes, "axis", "axes") + ", " + card.count(plate.modelData.buttons, "button", "buttons")]
                    .filter(t => t !== "").join(" · ")
            }
        }
    }
}
