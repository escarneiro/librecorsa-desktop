.pragma library

// What the layouts say of a battery that the driver uses by hand, each in its own words and order (HudModel::power): the
// boost and the overtake mode first, then what the motor does. Each gives [word, tone], the tone one of Theme's colours.

const motor = {
    boost: ["Boost", "info"],
    overtake: ["Overtake on", "info"],
    deploy: ["Deploying", "info"],
    clipped: ["Clipped", "caution"],
    superclip: ["Super clip", "gain"],
    braking: ["Harvesting", "gain"],
    liftCoast: ["Lift and coast", "gain"],
    trickle: ["Charging", "gain"],
    neutral: ["Neutral", "slate"]
};

function overtakes(power) {
    return power.overtake === "on" || power.overtake === "auto";
}

/// The driver's own extra power is in use
function pushes(power) {
    return overtakes(power) || power.boosts === true;
}

function trackside(power) {
    if (overtakes(power))
        return ["Overtake on", "info"];
    if (power.boosts)
        return ["Boost", "info"];
    if (power.lowGrip)
        return ["Low grip", "fog"];
    if (!["boost", "overtake", "neutral"].includes(power.state ?? "neutral"))
        return motor[power.state];
    if (power.overtake === "available")
        return ["Overtake ready", "info"];
    return power.overtake === "locked" ? ["Overtake locked", "fog"] : ["", "fog"];
}

function racingLine(power) {
    if (overtakes(power))
        return [power.overtake === "on" ? "Overtake on" : "Overtake auto", "info"];
    if (power.lowGrip)
        return ["Low grip", "caution"];
    if (power.state === "boost" || power.state === "overtake")
        return motor[power.state];
    if (power.overtake === "available")
        return ["Overtake ready", "info"];
    if (power.state !== "neutral")
        return motor[power.state] ?? motor.neutral;
    return power.overtake === "locked" ? ["Overtake locked", "slate"] : motor.neutral;
}

function endurance(power) {
    const state = power.overtake === "lowGrip" ? "Low grip"
        : overtakes(power) ? "Overtake on"
        : power.boosts ? (power.of2026 ? "Boost on" : "Overtake on")
        : power.overtake === "available" ? "Overtake ready"
        : power.overtake === "locked" ? "Overtake locked" : "";
    return [power.mode, state].filter(word => word).join(" · ");
}

/// As F1-Like has it: another name for some
function formula(power) {
    const own = { overtake: "Overtake", clipped: "Clipping", trickle: "Trickle charge" };
    const [word, tone] = motor[power.state] ?? motor.neutral;
    return [own[power.state] ?? word, tone];
}

/// Its pill: {word, tone, variant}
function formulaPill(power) {
    const on = overtakes(power);
    if (power.of2026 && power.boosts && !on)
        return { word: "Boost", tone: "info", variant: "solid" };
    if (power.of2026 && !power.overtake)
        return { word: "Boost", tone: "info", variant: "outline" };
    const locked = power.overtake === "locked" || power.overtake === "lowGrip";
    return { word: "Overtake", tone: locked ? "neutral" : "info", variant: on || power.boosts && !power.of2026 ? "solid" : locked ? "soft" : "outline" };
}

/// The battery's colour by its charge
function tone(charge) {
    return charge < 10 ? "loss" : charge < 20 ? "caution" : "info";
}
