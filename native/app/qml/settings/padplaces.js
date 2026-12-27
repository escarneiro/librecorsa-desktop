// What a gamepad's buttons and sticks are called
.pragma library
.import "rows.js" as Defs

function nameOf(button, family) {
    const own = (Defs.texts.padButtonNames[family] || {})[button];
    return own || Defs.texts.padButtonLabels[button] || "";
}
/// Where a pedal is: {axis, number, sign}, or empty for none
function placeOf(source, family) {
    if (source.axis === undefined)
        return "";
    if (!source.axis)
        return nameOf(source.number, family);
    const way = source.number % 2 === 0 ? (source.sign < 0 ? "left" : "right") : source.sign < 0 ? "up" : "down";
    return `${source.number < 2 ? "Left" : "Right"} stick ${way}`;
}
