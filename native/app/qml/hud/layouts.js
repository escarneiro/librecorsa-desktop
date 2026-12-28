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
    { id: "gt-sim", label: "ACC-Like", detail: "Timing plate, relative, radar, cluster, and tyres" },
    // After other open-source HUD projects, with their authors (THIRD_PARTY_NOTICES.md has their licences)
    { id: "tinypedal", label: "TinyPedal", detail: "Telemetry bars, trailing trace, relative, and fuel", author: "s-victor", licence: "GPL-3.0", link: "https://github.com/TinyPedal/TinyPedal" },
    { id: "irdashies", label: "irDashies", detail: "Standings, lap timer, inputs and shift lights", author: "tariknz", licence: "MIT", link: "https://github.com/tariknz/irdashies" },
    { id: "racevision", label: "RaceVision", detail: "Standings, relative, input pill and graph", author: "mpavich2", licence: "MIT", link: "https://github.com/mpavich2/RaceVision" },
    { id: "h2h", label: "Head to Head", detail: "Cars ahead and behind, with gaps and lap deltas", author: "emilioSp", licence: "MIT", link: "https://github.com/emilioSp/h2h-iracing" },
    { id: "retro", label: "Retro UI", detail: "Warm instruments: round dial, delta bar, laps", author: "toastbuilds", licence: "MIT", link: "https://github.com/toastbuilds/assetto-corsa-retro-engineering-hud" },
    { id: "blocks", label: "Blocks", detail: "Square dark blocks: timing, sectors, tyres, fuel", author: "C1XTZ", licence: "GPL-3.0", link: "https://github.com/C1XTZ/ac-rennsporthud" },
    { id: "grand-prix", label: "Grand Prix", detail: "Race order, round speed cluster, gear and laps", author: "adamikoo", licence: "MIT", link: "https://github.com/adamikoo", site: "AvgSpots", siteLink: "https://avgspots.com" }
];

/// Any that isn't here shows as Blade
function shown(id) {
    return layouts.some(l => l.id === id) ? id : "blade";
}
