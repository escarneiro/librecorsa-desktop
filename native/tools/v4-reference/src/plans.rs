//! `plans CARS`: the computer drivers' plans on V4 (lc-ai's `spline`, `planner`, `ggv_tables`, `wet_plan`,
//! `lock_line`, `beside`, `world/limits`) on three made-up circuits whose centreline samples go into the reference:
//! a stadium between the world scenes' two barriers (which take a strip of its road), a lumpy, banked ring with
//! dips, and a track with two hairpins tighter than a formula car's lock, between the same barriers. For each: the AI track's arrays (hashed),
//! points projected onto it with and without a hint, and, for every car of the list, its limits, drive plans (on
//! the line and on a wavy one, dry, with the engine's whole pull, on water), a plan made a little at a time, the
//! line within its lock and the speeds beside the line. For each car besides: what water leaves of its grip, its
//! rubber's grip after a drive in the wet, and its g-g-v table measured on its own physics, and one given.
use std::sync::Arc;

use lc_ai::beside::BesideSpeeds;
use lc_ai::ggv_tables::{ggv_table, has_ggv_table};
use lc_ai::ggv_tables_v4::ggv_table_v4;
use lc_ai::lock_line::line_within;
use lc_ai::planner::{CarLimits, DrivePlan, PlanWork, open_speeds, path_geometry};
use lc_ai::spline::{AiTrack, CenterlineSample, circuit_air_density_at, resample_periodic};
use lc_ai::wet_plan::{WetShare, rubber_grip};
use lc_ai::{Ground, MAX_GRID_CARS, SimWorld};
use lc_math::det64;
use lc_sim::vehicle::{VehicleInputs, VehiclePhysics};
use lc_track::{FlatGroundQuery, TrackWallQuery};
use serde_json::{Value, json};

use crate::world::{lctw, walls};
use crate::{fold, number};

const SEED: u64 = 0xcbf2_9ce4_8422_2325;

fn hash(xs: &[f64]) -> String {
    format!("{:016x}", fold(SEED, xs))
}

fn numbers(xs: &[f64]) -> Value {
    Value::Array(xs.iter().map(|&x| number(x)).collect())
}

fn sample(x: f64, y: f64, z: f64, width: f64, bank_rad: f64, kerb_l: bool, kerb_r: bool) -> CenterlineSample {
    CenterlineSample { x, y, z, width, bank_rad, kerb_l, kerb_r }
}

/// Two straights along z and two half circles of radius `r`, the first straight on x = 0
#[allow(clippy::cast_precision_loss)]
fn stadium(r: f64, straight: f64, width: f64, m: usize) -> (Vec<CenterlineSample>, f64) {
    let half = core::f64::consts::PI * r;
    let len = 2.0 * straight + 2.0 * half;
    let samples = (0..m)
        .map(|i| {
            let s = len * i as f64 / m as f64;
            let (x, z) = if s < straight {
                (0.0, s)
            } else if s < straight + half {
                let a = (s - straight) / r;
                (r - r * det64::cos(a), straight + r * det64::sin(a))
            } else if s < 2.0 * straight + half {
                (2.0 * r, straight - (s - straight - half))
            } else {
                let a = (s - 2.0 * straight - half) / r;
                (r + r * det64::cos(a), -r * det64::sin(a))
            };
            sample(x, 0.0, z, width, 0.0, i % 50 < 6, i % 70 > 60)
        })
        .collect();
    (samples, len)
}

#[allow(clippy::cast_precision_loss)]
fn lumpy_ring() -> (Vec<CenterlineSample>, f64) {
    let samples = (0..700)
        .map(|i| {
            let a = core::f64::consts::TAU * f64::from(i) / 700.0;
            let r = 220.0 + 90.0 * det64::cos(3.0 * a) + 25.0 * det64::sin(7.0 * a);
            sample(r * det64::cos(a), 6.0 * det64::sin(2.0 * a) + 0.4 * det64::sin(31.0 * a), r * det64::sin(a), 12.0 + 2.0 * det64::cos(5.0 * a), 0.05 * det64::sin(5.0 * a), false, false)
        })
        .collect();
    (samples, 1900.0)
}

fn samples_json(samples: &[CenterlineSample]) -> Value {
    Value::Array(samples.iter().map(|s| json!([s.x, s.y, s.z, s.width, s.bank_rad, u8::from(s.kerb_l), u8::from(s.kerb_r)])).collect())
}

fn track_json(t: &AiTrack) -> Value {
    let kl: Vec<f64> = t.kerb_l.iter().map(|&k| f64::from(k)).collect();
    let kr: Vec<f64> = t.kerb_r.iter().map(|&k| f64::from(k)).collect();
    json!({
        "n": t.n, "ds": t.ds, "lengthM": t.length_m,
        "hashes": [hash(&t.x), hash(&t.y), hash(&t.z), hash(&t.tx), hash(&t.tz), hash(&t.rx), hash(&t.rz), hash(&t.kappa), hash(&t.width), hash(&t.bank), hash(&t.slope), hash(&t.vcurv), hash(&kl), hash(&kr), hash(&t.cut_l), hash(&t.cut_r)],
        "some": (0..t.n).step_by(37).map(|i| numbers(&[t.x[i], t.kappa[i], t.slope[i], t.vcurv[i], t.cut_l[i], t.cut_r[i]])).collect::<Vec<_>>(),
    })
}

/// Points about the track, some far off it, some not finite, projected with no hint, a near one and a wrong one
#[allow(clippy::cast_precision_loss)]
fn projections(t: &AiTrack) -> Value {
    let mut out = Vec::new();
    for k in 0..60u32 {
        let s = t.length_m * f64::from(k) / 60.0 + 0.37;
        let off = 9.0 * det64::sin(f64::from(k) * 1.7) + if k % 11 == 0 { 40.0 } else { 0.0 };
        let (x, _, z) = t.world_pos(s, off);
        let (x, z) = if k == 7 { (f64::NAN, z) } else { (x, z) };
        for hint in [None, Some(s - 3.0), Some(s + 0.5 * t.length_m)] {
            let p = t.project(x, z, hint);
            out.push(numbers(&[p.s, p.lateral_m, p.tx, p.tz, p.rx, p.rz, p.width, p.bank, p.kappa, p.slope]));
        }
        let (px, py, pz) = t.world_pos(s, off);
        out.push(numbers(&[px, py, pz, t.heading_rad(s), t.wrap(s - 2.0 * t.length_m), t.delta_s(s, s + 0.7 * t.length_m)]));
    }
    Value::Array(out)
}

fn plan_json(p: &DrivePlan) -> Value {
    json!([hash(&p.n), hash(&p.v), hash(&p.v_open), hash(&p.v_expected), hash(&p.kappa), hash(&p.dnds), number(p.lap_s), number(p.limits.lock_kappa)])
}

fn limits_json(l: &CarLimits) -> Value {
    let mut xs = vec![l.lock_kappa, l.max_kappa(), l.top_speed_ms()];
    for v in [0.0, 7.0, 15.0, 31.5, 55.0, 85.0, 97.0] {
        for g in [6.0, 9.81, 14.0] {
            xs.extend([l.lateral(v, g), l.braking(v, g)]);
        }
        xs.push(l.traction(v));
    }
    numbers(&xs)
}

/// The car `name` (its envelope) alone on flat ground: its registration as the world keeps it, and the world
fn car_world(name: &str, envelope: &Value, water_mm: f64) -> SimWorld {
    let mut w = SimWorld::new(Ground::Flat(FlatGroundQuery::new(0.0)), None);
    w.register_car_config_json(70, &envelope.to_string()).unwrap_or_else(|e| panic!("{name}: {e}"));
    w.spawn_car(0, 70, 0.0, 0.0, 0.0, 0.0, 20.0).unwrap_or_else(|e| panic!("{name}: {e}"));
    w.set_water_mm(water_mm);
    w
}

fn vehicle(w: &mut SimWorld) -> &mut VehiclePhysics {
    &mut w.cars_mut()[0].vehicle
}

/// The stadium's and hairpins' roads, less what the barriers take
fn road(t: &AiTrack) -> impl Fn(f64) -> (f64, f64) + '_ {
    |s| {
        let half = 0.5 * t.at(&t.width, s);
        (t.at(&t.cut_l, s) - half, half - t.at(&t.cut_r, s))
    }
}

#[allow(clippy::cast_precision_loss, clippy::too_many_lines)]
pub fn plans(cars_file: &str) -> Value {
    let cars: Value = serde_json::from_str(&std::fs::read_to_string(cars_file).expect("the cars' file")).expect("the cars");
    let cars = cars["cars"].as_object().expect("cars").clone();
    let w = walls();
    let wall_query = TrackWallQuery::from_lctw_bytes(&lctw(&w)).expect("the barriers");
    let circuits = [("stadium", stadium(100.0, 200.0, 16.0, 1000), true), ("lumpy ring", lumpy_ring(), false), ("hairpins", stadium(6.5, 180.0, 15.6, 520), true)];
    let mut out_circuits = Vec::new();
    // Every car's limits, as a driver plans on them: its model's V4 table where it has one, else V3's
    let mut limits = Vec::new();
    for (name, envelope) in &cars {
        let mut world = car_world(name, envelope, 0.0);
        let v = vehicle(&mut world);
        let table = ggv_table_v4(name).unwrap_or_else(|| ggv_table(name));
        let dry = CarLimits::new(table, 0.97).with_lock_of(&v.config).with_full_pull_out(true);
        let given = CarLimits::for_config(&v.config, name, 1.03).expect("a table of its own");
        limits.push((name.clone(), dry, given, has_ggv_table(name)));
    }
    for (name, (samples, len), walled) in &circuits {
        let mut t = AiTrack::from_centerline(samples, *len).expect("a track");
        t.keep_off_barriers(if *walled { Some(&wall_query) } else { None });
        let wavy: Vec<f64> = (0..t.n).map(|i| 0.3 * (0.5 * t.width[i] - 2.0) * det64::sin(i as f64 * 0.031)).collect();
        let mut per_car = Vec::new();
        for (car, dry, given, own) in &limits {
            let mut plans = Vec::new();
            for l in [*dry, given.with_full_pull_out(false)] {
                plans.push(plan_json(&DrivePlan::new(&t, &vec![0.0; t.n], l)));
            }
            let line = DrivePlan::new(&t, &wavy, *dry);
            plans.push(plan_json(&line));
            let open = open_speeds(&t, dry, &path_geometry(&t, &wavy));
            // The same line on other limits, a little at a time
            let line = Arc::new(line);
            let mut work = PlanWork::new(&line, given.with_full_pull_out(false));
            let mut goes = 0u32;
            let made = loop {
                goes += 1;
                if let Some(p) = work.go_on(&t, 1000) {
                    break p;
                }
            };
            let locked = line_within(&t, &vec![0.0; t.n], dry).map(|l| {
                let mut lent = *dry;
                lent.lock_kappa = l.lock_kappa;
                let p = DrivePlan::new(&t, &l.line, lent);
                json!({"line": hash(&l.line), "lockKappa": number(l.lock_kappa), "plan": plan_json(&p), "some": numbers(&l.line.iter().copied().step_by(11).collect::<Vec<_>>())})
            });
            let beside = BesideSpeeds::new(&t, &line, road(&t));
            let mut shares = Vec::new();
            for k in 0..40u32 {
                let s = t.length_m * f64::from(k) / 40.0 + 1.3;
                for off in [-7.0, -4.1, -1.5, -0.6, 0.0, 0.2, 1.5, 2.9, 6.0, 9.5] {
                    shares.push(beside.at(s, off));
                }
            }
            per_car.push(json!({
                "car": car, "ownTable": own, "plans": plans, "open": hash(&open), "work": plan_json(&made), "goes": goes,
                "locked": locked, "beside": hash(&shares), "besideSome": numbers(&shares[..40]),
            }));
        }
        let resampled = resample_periodic(&(0..333).map(|i| det64::sin(f64::from(i) * 0.05)).collect::<Vec<_>>(), &t);
        out_circuits.push(json!({
            "name": name, "walls": walled, "lengthM": len, "samples": samples_json(samples), "track": track_json(&t),
            "projections": projections(&t), "resampled": hash(&resampled), "cars": per_car,
        }));
    }
    let mut out_cars = Vec::new();
    for ((name, envelope), (_, dry, given, _)) in cars.iter().zip(&limits) {
        // What water leaves of the car's grip, on new tyres and worn
        let mut world = car_world(name, envelope, 0.0);
        let mut wet = Vec::new();
        for (water, wear) in [(0.0, 0.0), (0.3, 0.0), (1.1, 0.25), (2.5, 0.0), (5.0, 1.0)] {
            let share = WetShare::of(vehicle(&mut world), dry.table, water, wear);
            let mut xs = Vec::new();
            for v in [0.0, 4.0, 10.0, 33.0, 71.5, 100.0, 130.0] {
                xs.extend([share.lateral(v), share.braking(v)]);
            }
            let wet_limits = dry.on_water(share.of_it(0.9));
            xs.extend([wet_limits.lateral(40.0, 9.81), wet_limits.braking(40.0, 9.81), wet_limits.traction(40.0), wet_limits.traction(12.0)]);
            wet.push(numbers(&xs));
        }
        // Its rubber's grip after a drive on water
        let mut world = car_world(name, envelope, 1.4);
        let mut inp = [VehicleInputs::default(); MAX_GRID_CARS];
        let mut grips = Vec::new();
        for k in 0..600 {
            inp[0].throttle = if k < 300 { 0.6 } else { 0.0 };
            inp[0].brake = if k < 300 { 0.0 } else { 0.5 };
            world.step_500hz(&inp);
            if k % 100 == 99 {
                grips.push(rubber_grip(vehicle(&mut world)));
            }
        }
        // Its table measured on its own physics, as a car with no model's table plans, and one given
        let mut world = SimWorld::new(Ground::Flat(FlatGroundQuery::new(0.0)), None);
        world.register_car_config_json(71, &envelope["config"].to_string()).expect("the bare config");
        let measured = world.car_limits_json(71, "{}");
        let given_table = world.car_limits_json(71, r#"{"speedsMs":[10,30,60],"latG":[1.1,1.4,2.2],"brakeG":[1.2,1.5,2.0],"accelG":[0.7,0.4,-0.1]}"#);
        let refused: Vec<Value> = [r#"{"speedsMs":[10,5],"latG":[1,1],"brakeG":[1,1],"accelG":[1,1]}"#, r#"{"speedsMs":[10,20],"latG":[1,0],"brakeG":[1,1],"accelG":[1,1]}"#, r#"{"speedsMs":[10,20],"latG":[1,1]}"#, r#"{"what":1}"#, "[]"]
            .iter()
            .map(|j| json!(world.car_limits_json(71, j).is_err()))
            .collect();
        let mut model = car_world(name, envelope, 0.0);
        let with_id = model.car_limits_json(70, "{}").is_err();
        out_cars.push(json!({
            "car": name, "limits": limits_json(dry), "given": limits_json(given), "wet": wet, "rubberGrip": numbers(&grips),
            "measured": measured.map_or(Value::Null, |m| serde_json::from_str::<Value>(&m).expect("json")),
            "givenTable": given_table.map_or(Value::Null, |m| serde_json::from_str::<Value>(&m).expect("json")),
            "refused": refused, "refusedWithId": with_id,
        }));
    }
    let air: Vec<f64> = [(0.0, 27.0), (350.0, 12.0), (2200.0, 35.0), (-20.0, -5.0)].iter().map(|&(e, c)| circuit_air_density_at(e, c)).collect();
    json!({
        "walls": {"segments": w.segments, "minX": w.min_x, "minZ": w.min_z, "nx": w.nx, "nz": w.nz, "cellStart": w.cell_start, "cellSegs": w.cell_segs},
        "circuits": out_circuits, "cars": out_cars, "air": numbers(&air),
    })
}
