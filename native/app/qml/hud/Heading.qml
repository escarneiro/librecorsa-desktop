import QtQuick
import "../ui"

// Words in the display face, bold and slanted (lc-disp), in a box as high as their size
Text {
    property real size: 16

    height: size
    verticalAlignment: Text.AlignVCenter
    font.family: Theme.display
    font.pixelSize: size
    font.bold: true
    font.italic: true
    font.capitalization: Font.AllUppercase
    color: Theme.chalk
}
