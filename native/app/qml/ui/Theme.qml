pragma Singleton
import QtQuick

// The design system "Racing Line" (docs/DESIGN.md) as the web's globals.css and palette.css have it: colours, the
// semantic palette, radii, shadows, motion, fonts and type roles.
QtObject {
    id: theme

    // Accents
    readonly property color volt: "#ccff00"
    readonly property color voltHi: "#d9ff33"
    readonly property color voltDim: "#99bf00"
    readonly property color crimson: "#ff2a3c"
    readonly property color cyan: "#00e5ff"
    readonly property color purple: "#b845ff"
    readonly property color green: "#00e676"
    readonly property color amber: "#ffb300"
    readonly property color pink: "#ff6b8a"
    readonly property color crimsonHi: "#fc5d6c"
    readonly property color purpleHi: "#c772fe"
    readonly property color podiumGold: "#ffd43b"
    readonly property color podiumSilver: "#cfd6e3"
    readonly property color podiumBronze: "#e09152"
    // For the colour-blind palettes
    readonly property color azure: "#4da6ff"
    readonly property color tangerine: "#ff8a1f"
    readonly property color lemon: "#f2e24a"
    readonly property color copper: "#d98162"

    // Surfaces, darkest first
    readonly property color well: "#050608"
    readonly property color void_: "#08090d"
    readonly property color carbon: "#11131a"
    readonly property color titanium: "#1b1f2b"
    readonly property color line: "#262b3d"
    readonly property color keyline: "#3a4157"

    // Text, dimmest first
    readonly property color dim: "#5b6275"
    readonly property color slate: "#8e96aa"
    readonly property color fog: "#c5cbd8"
    readonly property color chalk: "#f5f7fa"

    /// "standard", "protan", "deutan" or "tritan" (palette.css). The volt cursor is the same in all.
    property string palette: "standard"
    readonly property bool redGreen: palette === "protan" || palette === "deutan"
    readonly property bool blueYellow: palette === "tritan"

    // What a colour means
    readonly property color gain: redGreen ? azure : green
    readonly property color loss: redGreen ? tangerine : crimson
    readonly property color best: redGreen ? copper : purple
    readonly property color bestInk: redGreen ? copper : purpleHi
    readonly property color lossInk: redGreen ? tangerine : crimsonHi
    readonly property color caution: blueYellow ? pink : amber
    readonly property color info: redGreen || blueYellow ? chalk : cyan
    readonly property color cold: redGreen ? azure : blueYellow ? chalk : cyan
    readonly property color ideal: redGreen ? chalk : green
    readonly property color hot: redGreen ? tangerine : crimson
    readonly property color throttle: redGreen ? azure : green
    readonly property color brake: redGreen ? tangerine : crimson

    // Radii
    readonly property real sheetRadius: 26
    readonly property real cardRadius: 20
    readonly property real tileRadius: 16
    readonly property real rowRadius: 12
    readonly property real nubRadius: 8

    /// White at this opacity, for hairlines and tints written as white/N in the web
    function white(alpha) {
        return Qt.rgba(1, 1, 1, alpha);
    }
    /// A colour at this opacity, for the web's colour/N
    function alpha(c, a) {
        return Qt.rgba(c.r, c.g, c.b, a);
    }

    // Shadows. A blur is the web's blur radius, twice the standard deviation.
    /// A CSS border's width as Chromium draws and lays it out: whole device pixels, rounded down, at least one
    function borderWidth(cssWidth, pixelRatio) {
        return Math.max(1, Math.floor(cssWidth * pixelRatio)) / pixelRatio;
    }
    /// A badge's colours (the web's Badge SWATCH) by tone or data colour and variant: fill, ink, edge, dot, inkDot
    function badgeLook(name, variant) {
        const tones = { neutral: null, player: volt, info: info, good: gain, best: best, warn: caution, bad: loss };
        const inks = { best: bestInk, bad: lossInk, crimson: crimsonHi, purple: purpleHi };
        if (name === "neutral") {
            return {
                fill: variant === "solid" ? line : variant === "soft" ? alpha(slate, 0.12) : "transparent",
                ink: variant === "solid" ? chalk : variant === "soft" ? fog : slate,
                edge: line, dot: slate, inkDot: chalk
            };
        }
        const palette = { crimson: crimson, amber: amber, azure: azure, lemon: lemon, green: green, cyan: cyan, purple: purple, pink: pink,
                          chalk: chalk, slate: slate };
        const hue = tones[name] !== undefined ? tones[name] : palette[name];
        const lighter = inks[name] !== undefined ? inks[name] : hue;
        return {
            fill: variant === "solid" ? hue : variant === "soft" ? alpha(hue, 0.12) : "transparent",
            ink: variant === "solid" ? void_ : lighter,
            edge: hue, dot: hue, inkDot: void_
        };
    }
    readonly property var popShadow: ({ x: 0, y: 10, blur: 28, colour: Qt.rgba(0, 0, 0, 0.52) })
    readonly property var sheetShadow: ({ x: 0, y: 24, blur: 64, colour: Qt.rgba(0, 0, 0, 0.5) })
    /// The cursor's halo: a ring this wide outside the part
    readonly property real haloWidth: 3
    readonly property color halo: Qt.rgba(0.8, 1, 0, 0.18)

    // Motion: one curve, cubic-bezier(0.2, 0.8, 0.2, 1)
    readonly property var ease: [0.2, 0.8, 0.2, 1, 1, 1]
    /// Every state change
    readonly property int stateMs: 150
    readonly property int moveMs: 200

    // Fonts
    readonly property FontLoader geistLoader: FontLoader {
        source: "qrc:/fonts/geist.woff2"
    }
    readonly property FontLoader monoLoader: FontLoader {
        source: "qrc:/fonts/geist-mono.woff2"
    }
    readonly property FontLoader chakraLoader: FontLoader {
        source: "qrc:/fonts/chakra-petch-700-italic.woff2"
    }
    readonly property FontLoader chakra600Loader: FontLoader {
        source: "qrc:/fonts/chakra-petch-600-italic.woff2"
    }
    readonly property string sans: geistLoader.name
    readonly property string mono: monoLoader.name
    readonly property string display: chakraLoader.name

    /// The type roles of DESIGN.md §2, one per class in globals.css: family, size and line height in px,
    /// weight, italic, capitals, tracking in em, colour (undefined: the parent's), tabular figures
    readonly property var roles: ({
            "h1": { family: display, size: 44, lineHeight: 0.95, weight: 700, italic: true, upper: true },
            "disp": { family: display, size: 44, lineHeight: 0.95, weight: 700, italic: true, upper: true },
            "h2": { family: display, size: 34, lineHeight: 1, weight: 700, italic: true, upper: true },
            "h3": { family: display, size: 18, lineHeight: 1.1, weight: 700, italic: true, upper: true, colour: chalk },
            "title": { family: display, size: 16, weight: 700, italic: true, upper: true },
            "rowLabel": { family: sans, size: 15, lineHeight: 1.25, weight: 600, colour: chalk },
            "body": { family: sans, size: 14, lineHeight: 1.45, weight: 400, colour: fog },
            "hint": { family: sans, size: 12, lineHeight: 1.4, weight: 400, colour: slate },
            "fieldLabel": { family: sans, size: 13, lineHeight: 1.3, weight: 500, colour: fog },
            "lbl": { family: mono, size: 11, weight: 600, upper: true, tracking: 0.16, colour: slate },
            "chipText": { family: mono, size: 11, weight: 800, upper: true, tracking: 0.08 },
            "data": { family: mono, size: 16, weight: 700, tabular: true },
            "mono": { family: mono, size: 16, weight: 400, tabular: true },
            "hudLbl": { family: mono, size: 9, weight: 700, upper: true, tracking: 0.18, colour: slate }
        })
}
