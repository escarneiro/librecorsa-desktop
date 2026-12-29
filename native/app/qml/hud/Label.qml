import QtQuick
import "../ui"

// A label: 10 px, bold, tracked 0.16 em, upper case, slate (LBL)
Mono {
    size: 10
    weight: 700
    tracking: 0.16
    font.capitalization: Font.AllUppercase
    color: Theme.slate
}
