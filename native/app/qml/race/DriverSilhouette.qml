import QtQuick
import QtQuick.Shapes
import "../ui"

// A driver in suit and helmet, dark with a rim of light in their colour (the web's DriverSilhouette)
Item {
    id: driver

    property color colour: Theme.chalk

    implicitWidth: height * 220 / 236
    implicitHeight: 112

    component Drawn: ShapePath {
        property alias path: svg.path
        strokeColor: "transparent"
        strokeWidth: 1
        fillColor: "transparent"
        PathSvg {
            id: svg
        }
    }
    function shade(amount) {
        return Theme.alpha(driver.colour, amount);
    }

    Shape {
        width: 220
        height: 236
        scale: driver.height / 236
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        Drawn {
            fillColor: Theme.void_
            path: "M6 236C10 198 29 175 64 164L84 157H136L156 164C191 175 210 198 214 236Z"
        }
        Drawn {
            fillColor: Theme.carbon
            strokeColor: driver.shade(0.45)
            strokeWidth: 1.3
            path: "M35 180L68 166L74 176L43 191Z M185 180L152 166L146 176L177 191Z"
        }
        Drawn {
            fillColor: Theme.void_
            strokeColor: Theme.titanium
            strokeWidth: 1.8
            path: "M61 167C65 151 81 145 110 145C139 145 155 151 159 167L155 202L137 208L133 176C124 181 96 181 87 176L83 208L65 202Z"
        }
        Drawn {
            strokeColor: driver.shade(0.58)
            strokeWidth: 1.8
            path: "M65 166C69 154 84 148 110 148C136 148 151 154 155 166"
        }
        Drawn {
            strokeColor: Theme.alpha(Theme.line, 0.5)
            strokeWidth: 1.6
            path: "M110 181V236"
        }
        Drawn {
            fillColor: Theme.void_
            path: "M112 16C150 16 174 43 175 82C176 103 170 123 160 137C151 149 134 157 112 158C90 158 74 151 63 140C52 128 47 109 48 85C49 46 74 16 112 16Z"
        }
        Drawn {
            fillColor: Theme.void_
            strokeColor: driver.shade(0.62)
            strokeWidth: 1.5
            path: "M50 63C43 72 42 86 47 99L53 95C51 84 52 73 55 65Z"
        }
        // The visor
        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: 62
                y1: 64
                x2: 173
                y2: 109
                GradientStop { position: 0; color: Theme.alpha(Theme.titanium, 0.9) }
                GradientStop { position: 0.45; color: Theme.alpha(Theme.carbon, 0.96) }
                GradientStop { position: 1; color: Theme.void_ }
            }
            PathSvg { path: "M71 71C94 64 131 65 166 75C171 77 173 84 171 94C169 102 164 107 155 107C128 104 98 104 73 108C66 109 62 104 62 95C62 83 65 73 71 71Z" }
        }
        Drawn {
            fillColor: Theme.alpha(Theme.chalk, 0.09)
            path: "M84 70L106 67L93 105L73 106Z"
        }
        Drawn {
            strokeColor: driver.shade(0.92)
            strokeWidth: 5
            capStyle: ShapePath.RoundCap
            path: "M70 74C95 67 132 68 166 77"
        }
        Drawn {
            strokeColor: Theme.alpha(Theme.keyline, 0.7)
            strokeWidth: 1.5
            path: "M65 105C94 101 129 101 164 105"
        }
        ShapePath {
            fillColor: Theme.carbon
            strokeColor: driver.shade(0.78)
            strokeWidth: 1.5
            PathAngleArc { centerX: 65; centerY: 91; radiusX: 4.6; radiusY: 4.6; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            fillColor: Theme.carbon
            strokeColor: driver.shade(0.68)
            strokeWidth: 1.3
            PathAngleArc { centerX: 169; centerY: 92; radiusX: 3.8; radiusY: 3.8; startAngle: 0; sweepAngle: 360 }
        }
        Drawn {
            fillColor: Theme.carbon
            strokeColor: Theme.line
            strokeWidth: 1.3
            path: "M103 129H137L133 140H107Z"
        }
        Drawn {
            strokeColor: Theme.void_
            strokeWidth: 1.8
            path: "M114 130V139 M126 130V139"
        }
        // The rim of light: strong at the sides, faint between. A stroke has no gradient here: the sides are
        // drawn over the faint whole
        Drawn {
            strokeColor: driver.shade(0.15)
            strokeWidth: 3
            path: "M112 16C150 16 174 43 175 82C176 103 170 123 160 137C151 149 134 157 112 158C90 158 74 151 63 140C52 128 47 109 48 85C49 46 74 16 112 16Z M6 236C10 198 29 175 64 164L84 157 M136 157L156 164C191 175 210 198 214 236"
        }
        Drawn {
            strokeColor: driver.shade(0.75)
            strokeWidth: 3
            path: "M63 140C52 128 47 109 48 85C48.6 62 57 43 72 31 M6 236C8 217 14 202 24 190 M172 62C174 68 175 75 175 82C176 103 170 123 160 137 M214 236C212 217 206 202 196 190"
        }
    }
}
