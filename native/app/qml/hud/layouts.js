.pragma library

// The HUD's layouts that are here, in the web's order and words (hud-layouts.ts); an `id` is what `hud.preset` saves
const layouts = [
    { id: "blade", label: "Blade", detail: "Single low instrument bar, everything else out of the way" },
    { id: "trackside", label: "Trackside", detail: "Corner readouts with a rev dial" },
    { id: "pit-wall", label: "Pit wall", detail: "Timing tables and paged detail, no gauges" },
    { id: "endurance", label: "Endurance", detail: "Full standings, tyre wear, rev dial, and car status" },
    { id: "racing-line", label: "Racing line", detail: "Relative standings, delta bar, and compact cluster" },
    { id: "bare", label: "Minimal", detail: "Speed, gear, delta, and lap only" },
    { id: "touring", label: "GT-Like", detail: "Centre lap timer, twin dials, lap list, tyres" },
    { id: "formula", label: "F1-Like", detail: "Race tower, timing pills, energy dial, car status" },
    { id: "gt-sim", label: "ACC-Like", detail: "Timing plate, relative, radar, cluster, and tyres" }
];

/// Any that isn't here shows as Blade
function shown(id) {
    return layouts.some(l => l.id === id) ? id : "blade";
}
