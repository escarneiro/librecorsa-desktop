import QtQuick
import "../ui"

// Not in the web's kit: a sheet over the live scene, to see the glass blur what is behind it
KitGroup {
    title: "Glass over the scene"
    caption: "The scene itself shows here. A sheet blurs it by 20 px and darkens it, as the web's frosted glass does."

    Item {
        width: parent.width
        height: 360

        Sheet {
            x: 40
            y: 40
            width: Math.min(560, parent.width - 80)

            Column {
                width: parent.width
                spacing: 12

                UiText {
                    role: "h3"
                    text: "Pause"
                }
                UiText {
                    width: parent.width
                    role: "body"
                    wrapMode: Text.Wrap
                    text: "The car, the sky and the circuit behind this sheet are blurred; outside it they are sharp."
                }
                Row {
                    spacing: 12

                    Button {
                        variant: "primary"
                        text: "Resume"
                    }
                    Button {
                        text: "Settings"
                        icon: "settings"
                    }
                }
            }
        }
    }
}
