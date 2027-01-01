//! `world CARS`: upstream's `SimWorld` with several cars on flat ground between two barriers, each scene a list of the
//! world's calls at set steps and each car's inputs in pieces, all written into the reference so that the port's test
//! replays the very same. Each step every car's state row (`row`, then what the world keeps beside the car) goes into one
//! running FNV-1a hash, kept every 10 steps; every car's rows every half second; the contact incidents at the end. No
//! computer driver and no AI track: those are steps of their own. The player's driver layer (`aids`) steers where a scene
//! gives it: a piece longer than four numbers also carries the player's devices (pad, keys, left, right, rim).
use lc_ai::driver_aids::DriverDevices;
use lc_ai::energy_rules::EnergyButtons;
use lc_ai::{CarSlot, Ground, MAX_GRID_CARS, SimWorld};
use lc_sim::vehicle::VehicleInputs;
use lc_track::FlatGroundQuery;
use serde_json::{Value, json};

use crate::{fold, number, row};

const STEPS: u64 = 3000;
const HASH_EVERY: u64 = 10;
const ROW_EVERY: u64 = 500;
const CELL_M: f64 = 4.0;

/// Two barriers 1.2 m high at x = ±7.5 from z = -50 to 950 in pieces of 25 m, in a 4 m grid: the segments, and each
/// cell's list of the segments whose box it overlaps (in the segments' order), as LCTW carries them
pub(crate) struct Walls {
    pub(crate) segments: Vec<f32>,
    pub(crate) min_x: f64,
    pub(crate) min_z: f64,
    pub(crate) nx: u32,
    pub(crate) nz: u32,
    pub(crate) cell_start: Vec<u32>,
    pub(crate) cell_segs: Vec<u32>,
}

#[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss, clippy::cast_precision_loss)]
pub(crate) fn walls() -> Walls {
    let mut segments = Vec::new();
    for side in [7.5f32, -7.5] {
        for k in 0..40 {
            let z0 = -50.0 + 25.0 * k as f32;
            segments.extend([side, z0, side, z0 + 25.0, 0.0, 1.2]);
        }
    }
    let (min_x, min_z, nx, nz) = (-20.0, -60.0, 10u32, 260u32);
    let mut cells: Vec<Vec<u32>> = vec![Vec::new(); (nx * nz) as usize];
    for (i, s) in segments.chunks_exact(6).enumerate() {
        let cell = |v: f64, lo: f64, n: u32| ((v - lo) / CELL_M).floor().clamp(0.0, f64::from(n) - 1.0) as u32;
        let (x0, x1) = (cell(f64::from(s[0].min(s[2])), min_x, nx), cell(f64::from(s[0].max(s[2])), min_x, nx));
        let (z0, z1) = (cell(f64::from(s[1].min(s[3])), min_z, nz), cell(f64::from(s[1].max(s[3])), min_z, nz));
        for cz in z0..=z1 {
            for cx in x0..=x1 {
                cells[(cz * nx + cx) as usize].push(i as u32);
            }
        }
    }
    let mut cell_start = vec![0u32];
    let mut cell_segs = Vec::new();
    for c in &cells {
        cell_segs.extend(c);
        cell_start.push(cell_segs.len() as u32);
    }
    Walls { segments, min_x, min_z, nx, nz, cell_start, cell_segs }
}

pub(crate) fn lctw(w: &Walls) -> Vec<u8> {
    let mut b = Vec::new();
    b.extend(0x5754_434c_u32.to_le_bytes());
    b.extend(1u32.to_le_bytes());
    b.extend(w.min_x.to_le_bytes());
    b.extend(w.min_z.to_le_bytes());
    b.extend(w.nx.to_le_bytes());
    b.extend(w.nz.to_le_bytes());
    #[allow(clippy::cast_possible_truncation)]
    for n in [w.segments.len() / 6, w.cell_start.len(), w.cell_segs.len(), 0] {
        b.extend((n as u32).to_le_bytes());
    }
    let pad = |b: &mut Vec<u8>| {
        while b.len() % 8 != 0 {
            b.push(0);
        }
    };
    for x in &w.segments {
        b.extend(x.to_le_bytes());
    }
    pad(&mut b);
    for x in &w.cell_start {
        b.extend(x.to_le_bytes());
    }
    pad(&mut b);
    for x in &w.cell_segs {
        b.extend(x.to_le_bytes());
    }
    pad(&mut b);
    b
}

/// The scenes: the cars (name, grid place, x, z, heading, speed), the calls (at a step, 0 before the first), and each
/// grid place's inputs from a step on (throttle, brake, steer)
fn scenes() -> Value {
    json!([
        {"name": "side by side", "cars": [["amg-gt3", 0, 1.5, 0.0, 0.0, 30.0], ["lc-gt3", 1, -1.5, 0.0, 0.0, 30.0]],
         "calls": [[0, "damage", 1, "full"]],
         "inputs": [[0, [[0, 0.6, 0.0, 0.0]]], [1, [[0, 0.6, 0.0, 0.0], [250, 0.6, 0.0, -0.12], [700, 0.6, 0.0, 0.0], [1500, 0.0, 0.4, 0.0]]]]},
        {"name": "into the back", "cars": [["lc-lmdh", 0, 0.0, 60.0, 0.0, 30.0], ["amg-gt3", 1, 0.4, 20.0, 0.0, 38.0]],
         "calls": [[0, "damage", 1, "full"], [0, "damage", 0, "full"]],
         "inputs": [[0, [[0, 0.5, 0.0, 0.0], [250, 0.0, 0.9, 0.0], [1200, 0.3, 0.0, 0.0]]], [1, [[0, 1.0, 0.0, 0.0], [1800, 0.0, 0.5, 0.0]]]]},
        {"name": "into the barrier", "cars": [["lc-gt3", 0, 0.0, 0.0, 0.0, 28.0], ["lc25", 1, 0.0, -15.0, 0.0, 28.0]],
         "calls": [[0, "damage", 0, "full"], [0, "tyres", 1, "{\"compound\":\"medium\"}"]],
         "inputs": [[0, [[0, 0.7, 0.0, 0.0], [400, 0.7, 0.0, 0.08], [1000, 0.2, 0.0, 0.0]]], [1, [[0, 0.9, 0.0, 0.0], [2200, 0.0, 0.6, 0.0]]]]},
        {"name": "rubber and rain", "cars": [["nissan-r33-jgtc", 0, -2.0, 0.0, 0.0, 25.0], ["vw-scirocco-gtx", 1, 2.0, -10.0, 0.0, 22.0]],
         "calls": [
            [0, "surface", "{\"preset\":\"green\",\"timeScale\":50,\"rain\":0.2}"], [0, "evolution", 2000.0, 35.0],
            [0, "sky", 800.0, 0.2, 0.5, 25.0], [0, "wind", 2.0, -1.0], [0, "water", 0.3], [0, "realism", "\"standard\""],
            [0, "weather", 0, "{\"waterMm\":0.6,\"wetness\":0.4,\"ambientC\":18,\"wheelWaterMm\":[0.5,0.6,0.7,0.8],\"windVxMs\":1,\"trackTempC\":22}"],
            [1, "fuelUse", 0, true], [1, "fuelUse", 1, true], [1, "raceFuel", 0, 20.0, true],
            [1, "live", 0, "{\"brakeBiasPct\":58,\"engineMap\":2}"], [1, "aero", 1, "{\"packageDeg\":[-1.5,2]}"],
            [1500, "water", 0.0]],
         "inputs": [[0, [[0, 0.8, 0.0, 0.0], [300, 0.9, 0.0, 0.25], [700, 0.9, 0.0, -0.25], [1100, 0.9, 0.0, 0.25], [1500, 0.4, 0.2, 0.0]]],
                    [1, [[0, 1.0, 0.0, 0.0], [900, 1.0, 0.0, 0.1], [1400, 0.5, 0.0, -0.05]]]]},
        {"name": "a computer's car into the barrier", "cars": [["lc-gt3", 0, -3.0, 0.0, 0.0, 20.0], ["amg-gt3", 1, 2.0, 0.0, 0.0, 34.0]],
         "calls": [[0, "damage", 1, "full"]],
         "inputs": [[0, [[0, 0.5, 0.0, 0.0]]], [1, [[0, 0.8, 0.0, 0.0], [100, 0.8, 0.0, -0.22], [900, 0.6, 0.0, 0.0]]]]},
        {"name": "a swipe", "cars": [["lc-lmdh", 0, 1.4, 0.0, 0.0, 40.0], ["lc-gt3", 1, -1.4, 0.0, 0.0, 40.0]],
         "calls": [[0, "damage", 0, "reduced"], [0, "damage", 1, "reduced"]],
         "inputs": [[0, [[0, 0.7, 0.0, 0.0]]], [1, [[0, 0.75, 0.0, 0.0], [200, 0.75, 0.0, -0.03], [900, 0.75, 0.0, 0.02], [1400, 0.5, 0.0, 0.0]]]]},
        {"name": "a race's start", "cars": [["lc26", 0, 2.5, 0.0, 0.0, 0.0], ["lc26", 1, -2.5, -8.0, 0.0, 0.0], ["lc25", 2, 2.5, -16.0, 0.0, 0.0]],
         "calls": [
            [0, "overtaking", 0, "straight-mode-2026"], [0, "overtaking", 1, "straight-mode-2026"], [0, "overtaking", 2, "drs-rear"],
            [0, "session", 0, "{\"inRace\":true}"], [0, "session", 1, "{\"session\":\"race\"}"], [0, "session", 2, "{\"inRace\":true}"],
            [1, "startRace", 12345, 1], [500, "buttons", 0, true, false], [520, "buttons", 0, false, false],
            [800, "control", 1, "{\"aidsLocked\":true}"], [1000, "buttons", 1, false, true], [1500, "buttons", 1, false, false],
            [1200, "live", 2, "{\"ersMode\":\"PSH\"}"]],
         "inputs": [[0, [[0, 1.0, 0.0, 0.0]]], [1, [[0, 1.0, 0.0, 0.01], [1500, 1.0, 0.0, 0.0]]], [2, [[0, 1.0, 0.0, 0.0], [2000, 0.0, 0.8, 0.0]]]]},
        {"name": "keys through the assist", "cars": [["lc-gt3", 0, 0.0, 0.0, 0.0, 35.0]],
         "calls": [[0, "aids", 0, "{\"version\":1,\"levels\":{\"tc\":3,\"tc2\":4,\"abs\":3},\"steering\":{\"keyboard\":{\"rise_scale\":1.1},\"keyboard_steer\":{\"low_speed_rate\":1.2,\"high_speed_rate\":0.8,\"return_rate\":1.0}},\"car\":{\"pad_lateral_mu\":1.6}}"], [1350, "water", 1.5]],
         "inputs": [[0, [[0, 0.7, 0.0, 0.0], [150, 0.7, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0], [300, 0.7, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
                         [450, 0.7, 0.0, 0.0, 0.0, -1.0, 1.0, 0.0, 0.0], [650, 0.5, 0.0, 0.0, 0.03, 0.0, 0.0, 0.0, 0.0], [900, 0.0, 1.0, 0.0],
                         [1400, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0], [1520, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0], [2300, 0.0, 0.8, 0.0, 0.0, -1.0, 1.0, 0.0, 0.0],
                         [2400, 0.0, 0.8, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]]]]},
        {"name": "a pad with its free wheel", "cars": [["amg-gt3", 0, 0.0, 0.0, 0.0, 30.0]],
         "calls": [[0, "aids", 0, "{\"enabled\":true,\"tc_level\":5,\"tc2_level\":6,\"abs_level\":4,\"auto_shift\":true,\"auto_clutch\":true,\"pad_tuning\":{\"self_steer_strength\":0.6,\"pad_free_wheel\":0.7,\"pad_yaw_steady\":0.6,\"pad_return_ratio\":1.4},\"keyboard_tuning\":{\"sensitivity\":1.2}}"]],
         "inputs": [[0, [[0, 0.8, 0.0, 0.0, 0.3, 0.0, 0.0, 0.0, 0.0], [200, 1.0, 0.0, 0.0, -0.6, 0.0, 0.0, 0.0, 0.0], [400, 1.0, 0.0, 0.0, 0.9, 0.0, 0.0, 0.0, 0.0],
                         [600, 0.3, 0.0, 0.0, -0.2, 0.0, 0.0, 0.0, 0.0], [800, 0.0, 0.9, 0.0, 0.4, 0.0, 0.0, 0.0, 0.0], [1300, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
                         [1700, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0], [1850, 1.0, 0.0, 0.0, 0.5, 0.0, 0.0, 0.0, 0.0], [2100, 0.2, 0.3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]]]]},
        {"name": "a pad on V4's own, wet", "cars": [["lc-lmdh", 0, 0.0, 0.0, 0.0, 30.0]],
         "calls": [[0, "water", 0.8], [0, "aids", 0, "{\"levels\":{\"tc\":2,\"abs\":6},\"car\":{\"endurance_abs_maps\":true,\"tc_slip_angle_dial\":true},\"steering\":{\"controller\":{\"steering_rate\":1.2}}}"],
                   [1000, "live", 0, "{\"tcSlipAngleLevel\":7,\"absLevel\":4}"]],
         "inputs": [[0, [[0, 1.0, 0.0, 0.0, 0.2, 0.0, 0.0, 0.0, 0.0], [300, 1.0, 0.0, 0.0, -0.5, 0.0, 0.0, 0.0, 0.0], [600, 0.0, 1.0, 0.0, 0.3, 0.0, 0.0, 0.0, 0.0],
                         [1200, 1.0, 0.0, 0.0, 0.6, 0.0, 0.0, 0.0, 0.0], [1600, 0.6, 0.0, 0.0, -0.3, 0.0, 0.0, 0.0, 0.0], [2200, 0.0, 0.7, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]]]]},
        {"name": "a wheel's rim and the add-on aids", "cars": [["lc25", 0, 0.0, 0.0, 0.0, 0.0]],
         "calls": [[1, "aids", 0, "{\"enabled\":true,\"tc_level\":8,\"tc_slip_angle_dial\":true,\"tc_slip_angle_level\":4,\"is_non_factory_tc\":true,\"is_non_factory_abs\":true,\"abs_level\":2,\"rim_lock_deg\":360}"],
                   [1000, "live", 0, "{\"tcLevel\":2,\"absLevel\":9}"]],
         "inputs": [[0, [[0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0], [800, 1.0, 0.0, 0.15, 0.0, 0.0, 0.0, 0.0, 1.0], [1100, 1.0, 0.0, -0.1, 0.0, 0.0, 0.0, 0.0, 1.0],
                         [1500, 0.0, 1.0, 0.05, 0.0, 0.0, 0.0, 0.0, 1.0], [2200, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0]]]]},
        {"name": "a road car's TC and a downshift by drive", "cars": [["vw-scirocco-gtx", 0, 0.0, 0.0, 0.0, 5.0]],
         "calls": [[0, "water", 2.0], [0, "aids", 0, "{\"levels\":{\"tc\":9,\"abs\":2},\"auto_shift\":true,\"car\":{\"factory_abs\":false,\"electronics\":{\"tc_style\":\"road\",\"tc_dry_rear_slide\":{\"gain\":0.3,\"from\":0.5},\"tc_steer_tightening\":{\"full_at_rim_deg\":120,\"floor\":0.6}}}}"]],
         "inputs": [[0, [[0, 1.0, 0.0, 0.0], [1200, 0.0, 0.0, 0.0], [1500, 0.02, 0.0, 0.05], [1800, 1.0, 0.0, 0.0], [2400, 0.0, 1.0, 0.0]]]]},
        {"name": "keys left unset, a table of TC levels", "cars": [["nissan-r33-jgtc", 0, 0.0, 0.0, 0.0, 25.0]],
         "calls": [[0, "aids", 0, "{\"enabled\":true,\"tc_level\":1,\"abs_level\":1,\"tc_levels\":[0.3,0.25,0.2,0.18,0.16,0.14,0.12,0.1,0.09,0.08,0.07,0.06],\"keyboard_tuning\":{\"damping_strength\":0.7},\"keyboard_steer\":{\"base_rise_s\":0.3,\"base_return_s\":0.1,\"curve\":{\"low_speed_rate\":1.3,\"high_speed_rate\":0.7,\"return_rate\":1.2}},\"tc_lateral_tightening\":{\"gain\":0.2},\"abs_rear_slip_angle_guard\":{\"gain\":1.2},\"control\":{\"tc_floor\":0.2,\"tc_wet_slide\":{\"gain\":0.3}}}"],
                   [2500, "aids", 0, "{\"enabled\":false}"]],
         "inputs": [[0, [[0, 0.9, 0.0, 0.0], [200, 0.9, 0.0, 0.0, 0.0, -1.0, 1.0, 0.0, 0.0], [330, 0.9, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0], [520, 0.9, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
                         [700, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0], [820, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0], [1400, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
                         [2600, 0.5, 0.0, 0.1]]]]},
        {"name": "a pad catching a slide", "cars": [["amg-gt3", 0, 4.0, 0.0, 0.0, 14.0]],
         "calls": [[0, "aids", 0, "{\"enabled\":true,\"tc_level\":0,\"abs_level\":0,\"pad_tuning\":{\"pad_free_wheel\":1.0,\"self_steer_strength\":0.8}}"]],
         "inputs": [[0, [[0, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0], [250, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0], [450, 1.0, 0.0, 0.0, 0.4, 0.0, 0.0, 0.0, 0.0],
                         [650, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0], [850, 0.6, 0.0, 0.0, 0.6, 0.0, 0.0, 0.0, 0.0], [1100, 0.0, 0.3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]]]]},
        {"name": "a pad in a long corner", "cars": [["lc-gt3", 0, -5.0, 0.0, 0.0, 20.0]],
         "calls": [[0, "aids", 0, "{\"levels\":{\"tc\":4,\"abs\":3}}"]],
         "inputs": [[0, [[0, 0.5, 0.0, 0.0, 0.8, 0.0, 0.0, 0.0, 0.0], [300, 0.55, 0.0, 0.0, 0.9, 0.0, 0.0, 0.0, 0.0], [900, 0.5, 0.0, 0.0, -0.9, 0.0, 0.0, 0.0, 0.0],
                         [1500, 0.5, 0.0, 0.0, 0.85, 0.0, 0.0, 0.0, 0.0], [2100, 0.0, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]]]]}
    ])
}

fn text(v: &Value) -> &str {
    v.as_str().expect("a string")
}

#[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss)]
fn place(v: &Value) -> usize {
    v.as_u64().expect("a grid place") as usize
}

fn call(world: &mut SimWorld, c: &[Value]) {
    let f = |i: usize| c[i].as_f64().expect("a number");
    match text(&c[1]) {
        "damage" => world.set_damage_level(place(&c[2]), text(&c[3])).expect("damage"),
        "tyres" => world.set_tyres_json(place(&c[2]), text(&c[3])).expect("tyres"),
        "surface" => world.set_track_surface_json(text(&c[2])).expect("surface"),
        "evolution" => world.init_track_evolution(f(2), f(3)),
        "sky" => world.set_sky(f(2), f(3), f(4), f(5)).expect("sky"),
        "wind" => world.set_wind(f(2), f(3)),
        "water" => world.set_water_mm(f(2)),
        "realism" => world.set_sim_realism_json(text(&c[2])).expect("realism"),
        "weather" => world.set_weather_json(place(&c[2]), text(&c[3])).expect("weather"),
        "fuelUse" => world.set_fuel_use(place(&c[2]), c[3].as_bool().expect("on")).expect("fuel use"),
        "raceFuel" => world.set_race_fuel(place(&c[2]), Some((f(3), c[4].as_bool().expect("own")))).expect("race fuel"),
        "aids" => world.set_driver_aids(place(&c[2]), text(&c[3])).expect("aids"),
        "live" => world.set_live_controls_json(place(&c[2]), text(&c[3])).expect("live"),
        "aero" => world.set_aero_json(place(&c[2]), text(&c[3])).expect("aero"),
        "overtaking" => world.set_overtaking_rules(place(&c[2]), text(&c[3])).expect("overtaking"),
        "session" => world.set_race_session_json(place(&c[2]), text(&c[3])).expect("session"),
        "control" => world.set_race_control_json(place(&c[2]), text(&c[3])).expect("control"),
        "buttons" => world
            .set_energy_buttons(place(&c[2]), EnergyButtons { overtake: c[3].as_bool().expect("overtake"), manual_override: c[4].as_bool().expect("boost") })
            .expect("buttons"),
        #[allow(clippy::cast_possible_truncation)]
        "startRace" => world.start_race(c[2].as_u64().expect("seed") as u32, c[3].as_u64().expect("count") as u32),
        other => panic!("no call {other}"),
    }
}

/// What the world keeps beside the car, in the order the port reads it
fn slot_row(s: &CarSlot) -> Vec<f64> {
    let b = |x: bool| if x { 1.0 } else { 0.0 };
    let d = &s.damage;
    let mut o = vec![d.front, d.rear, d.left, d.right];
    o.extend(d.suspension);
    o.extend(d.punctured.map(b));
    #[allow(clippy::cast_precision_loss)]
    o.extend([b(d.terminal), d.version as f64, f64::from(s.contact_steps), b(s.contact), b(s.retired), s.odometer_m, s.wall_contact_s, f64::from(s.recoveries)]);
    o.extend([f64::from(s.track_limits.wheel_off_mask), b(s.track_limits.all_four_off)]);
    let e = &s.energy;
    o.extend([b(e.earned), b(e.active), f64::from(e.activations), b(e.in_use), b(e.boost_latched), b(e.auto_now), b(e.motor_push)]);
    #[allow(clippy::cast_precision_loss)]
    o.extend(s.control.as_ref().map_or([-1.0, 0.0, 0.0], |c| [f64::from(c.mode as u8), f64::from(c.spins), b(c.needs_marshal)]));
    o.extend(s.aids.as_ref().map_or([-1.0, -1.0], |a| [a.activity().tc_cut, a.activity().abs_cut]));
    o.push(s.last_steer);
    let w = &s.vehicle.v4_wake;
    o.extend([w.drag_multiplier, w.front_downforce_multiplier, w.rear_downforce_multiplier, w.cooling_airflow_multiplier, w.wake_intensity, w.spray_intensity]);
    o
}

/// Every car's state, slot by slot
fn rows(world: &mut SimWorld) -> Vec<Vec<f64>> {
    world
        .cars_mut()
        .iter_mut()
        .map(|s| {
            let mut r = row(&mut s.vehicle, 0.0);
            r.extend(slot_row(s));
            r
        })
        .collect()
}

fn scene(cars: &Value, s: &Value, w: &Walls, every_row: bool) -> Value {
    let mut world = SimWorld::new(Ground::Flat(FlatGroundQuery::new(0.0)), None);
    world.load_walls_lctw(&lctw(w)).expect("the barriers");
    let names: Vec<&str> = cars["cars"].as_object().expect("cars").keys().map(String::as_str).collect();
    let code_of = |name: &str| 60 + u32::try_from(names.iter().position(|n| *n == name).expect("a car of the list")).expect("a code");
    let calls: Vec<&Value> = s["calls"].as_array().expect("calls").iter().collect();
    let at = |step: u64, world: &mut SimWorld| {
        for c in &calls {
            let c = c.as_array().expect("a call");
            if c[0].as_u64() == Some(step) {
                call(world, c);
            }
        }
    };
    for car in s["cars"].as_array().expect("cars") {
        let name = text(&car[0]);
        world.register_car_config_json(code_of(name), &cars["cars"][name].to_string()).expect("the car");
    }
    at(0, &mut world);
    for car in s["cars"].as_array().expect("cars") {
        let f = |i: usize| car[i].as_f64().expect("a number");
        world.spawn_car(place(&car[1]), code_of(text(&car[0])), f(2), 0.0, f(3), f(4), f(5)).expect("spawned");
    }
    let inputs: Vec<(usize, Vec<Vec<f64>>)> = s["inputs"]
        .as_array()
        .expect("inputs")
        .iter()
        .map(|p| (place(&p[0]), p[1].as_array().expect("pieces").iter().map(|x| x.as_array().expect("a piece").iter().map(|n| n.as_f64().expect("a number")).collect()).collect()))
        .collect();
    let first = rows(&mut world);
    let mut hash = 0xcbf2_9ce4_8422_2325;
    for r in &first {
        hash = fold(hash, r);
    }
    let shown = |rs: &[Vec<f64>]| rs.iter().map(|r| r.iter().map(|x| number(*x)).collect::<Vec<_>>()).collect::<Vec<_>>();
    let mut kept = vec![json!({"step": 0, "rows": shown(&first)})];
    let mut hashes = Vec::new();
    for step in 1..=STEPS {
        at(step, &mut world);
        let mut vin = [VehicleInputs::default(); MAX_GRID_CARS];
        for (place, pieces) in &inputs {
            #[allow(clippy::cast_precision_loss)]
            let piece = pieces.iter().rev().find(|p| p[0] <= (step - 1) as f64).expect("a piece from step 0");
            vin[*place] = VehicleInputs { throttle: piece[1], brake: piece[2], steer: piece[3], ..VehicleInputs::default() };
            if piece.len() > 4 {
                let devices = DriverDevices { steer: piece[3], pad_steer: piece[4], kb_steer: piece[5], steer_left: piece[6], steer_right: piece[7], rim: piece[8] != 0.0 };
                world.set_driver_devices(*place, devices).expect("devices");
            }
        }
        world.step_500hz(&vin);
        let now = rows(&mut world);
        for r in &now {
            hash = fold(hash, r);
        }
        if step % HASH_EVERY == 0 {
            hashes.push(Value::String(format!("{hash:016x}")));
        }
        if every_row || step == 1 || step % ROW_EVERY == 0 {
            kept.push(json!({"step": step, "rows": shown(&now)}));
        }
    }
    let incidents: Vec<Value> = world.incidents().map(|i| json!([i.step, i.a, i.b, number(i.impact_ms), number(i.s_m)])).collect();
    eprintln!("{}: {} incidents, damage {:?}", text(&s["name"]), world.incident_count(), world.cars().iter().map(|c| c.damage.overall()).collect::<Vec<_>>());
    json!({"name": s["name"], "cars": s["cars"], "calls": s["calls"], "inputs": s["inputs"], "hashes": hashes, "rows": kept, "incidents": incidents})
}

pub fn world(cars_file: &str) -> Value {
    let text = std::fs::read_to_string(cars_file).expect("the cars' file");
    let cars: Value = serde_json::from_str(&text).expect("JSON");
    let w = walls();
    let out: Vec<Value> = scenes().as_array().expect("scenes").iter().map(|s| scene(&cars, s, &w, false)).collect();
    json!({
        "revision": lc_sim::V4_PHYSICS_REVISION, "steps": STEPS, "hashEvery": HASH_EVERY, "codes": 60,
        "walls": {"segments": w.segments, "minX": w.min_x, "minZ": w.min_z, "nx": w.nx, "nz": w.nz, "cellStart": w.cell_start, "cellSegs": w.cell_segs},
        "scenes": out
    })
}

/// `world-trace CARS SCENE`: one scene with every step's rows, to find the first number that differs
pub fn trace(cars_file: &str, name: &str) -> Value {
    let text = std::fs::read_to_string(cars_file).expect("the cars' file");
    let cars: Value = serde_json::from_str(&text).expect("JSON");
    let all = scenes();
    let s = all.as_array().expect("scenes").iter().find(|s| s["name"] == name).expect("a scene of that name");
    scene(&cars, s, &walls(), true)
}
