//! Step 14.3's references: V4's ground (`lc-track`) answering made-up questions. `ground` reads the circuit models of
//! `tools/ground-model-reference.ts` (run with `LCTG=1`, so each ground comes with its collider as the game sends it to
//! V4) and asks upstream's collider, its 5-point contact patch and its 3 × 5 one the same questions; `track` asks the
//! rest: the surfaces' functions, the strips' loads, the rubber on the road and the asphalt's heat.
use crate::{Chance, number};
use lc_math::det64;
use lc_track::asphalt_thermal::{AsphaltCell, AsphaltEnv, AsphaltParams, step_cell};
use lc_track::contact_patch::query_contact_patch;
use lc_track::enveloping::{EnvelopedContact, EnvelopingPatch3x5, patch_half_length_m};
use lc_track::evolution::{self, FLUX_SECTORS, SectorFlux64, TrackEvolution, TrackEvolutionSample};
use lc_track::patch_load;
use lc_track::surfaces::{self, DEFAULT_SURFACE_TABLE, SurfaceKind, SurfaceProps};
use lc_track::{FlatGroundQuery, GroundHit, GroundQuery, TrackColliderQuery};
use serde_json::{Value, json};

fn base64(text: &str) -> Vec<u8> {
    const DIGITS: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = Vec::new();
    let (mut buffer, mut bits) = (0u32, 0);
    for c in text.bytes() {
        if c == b'=' {
            break;
        }
        let d = DIGITS.iter().position(|&x| x == c).expect("base64") as u32;
        buffer = buffer << 6 | d;
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push((buffer >> bits) as u8);
        }
    }
    out
}

/// FNV-1a 64 of a text, as hex: which model a case is
fn text_hash(text: &str) -> String {
    let mut h: u64 = 0xcbf2_9ce4_8422_2325;
    for b in text.bytes() {
        h ^= u64::from(b);
        h = h.wrapping_mul(0x0000_0100_0000_01b3);
    }
    format!("{h:016x}")
}

fn f(v: &Value) -> f64 {
    v.as_f64().expect("a number")
}

fn props_list(p: &SurfaceProps) -> Vec<Value> {
    vec![
        number(p.friction),
        number(p.wet_friction),
        number(p.rolling_resistance),
        number(p.bump_height_m),
        number(p.bump_length_m),
        number(p.bump_rise),
        number(p.vibration),
        json!(i32::from(p.valid_track)),
        number(p.max_rise_m),
    ]
}

/// A hit as `ground-model-reference.ts` lists it, numbers JSON has none for as words
fn listed(found: bool, h: &GroundHit, ground: Option<&TrackColliderQuery>) -> Value {
    if !found {
        return json!([0]);
    }
    let mut out = vec![json!(1), number(h.height), number(h.nx), number(h.ny), number(h.nz), json!(h.surface as u8), number(h.grip)];
    out.extend(props_list(&h.props));
    let name = ground.and_then(|g| g.layer_name(h.layer_idx)).unwrap_or(h.source);
    out.push(json!(name));
    Value::Array(out)
}

fn enveloped(found: bool, e: &EnvelopedContact, ground: Option<&TrackColliderQuery>) -> Value {
    if !found {
        return json!([0]);
    }
    json!([
        listed(true, &e.hit, ground),
        number(e.slope_eff),
        number(e.road_camber_eff),
        [number(e.strip_dz[0]), number(e.strip_dz[1]), number(e.strip_dz[2])],
        number(e.kerb_fraction),
        e.hits
    ])
}

/// A tyre's contact patch on `ground`, near a place that has some: both patches' answers
fn patch<G: GroundQuery + ?Sized>(chance: &mut Chance, ground: &G, collider: Option<&TrackColliderQuery>, x: f64, z: f64, y: f64) -> Value {
    let unit = |c: &mut Chance| ((c.next() >> 11) as f64) / (1u64 << 53) as f64;
    let spread = if unit(chance) < 0.5 { 0.2 } else { 1.5 };
    let (px, pz) = (x + (unit(chance) * 2.0 - 1.0) * spread, z + (unit(chance) * 2.0 - 1.0) * spread);
    let probe = y + if unit(chance) < 0.8 { 0.05 + unit(chance) * 0.6 } else { -0.5 + unit(chance) * 0.5 };
    let angle = unit(chance) * 2.0 * std::f64::consts::PI;
    let (fx, fz) = (det64::cos(angle), det64::sin(angle));
    let radius = 0.28 + unit(chance) * 0.1;
    let deflection = match chance.next() % 10 {
        0 => -0.01,
        1 => radius + 0.1,
        _ => unit(chance) * 0.05,
    };
    let tread = if chance.next() % 12 == 0 { 0.0 } else { 0.18 + unit(chance) * 0.2 };
    let max_slope = if chance.next() % 4 == 0 { 0.2 + unit(chance) } else { 0.6 };
    let p = EnvelopingPatch3x5::for_tyre(radius, deflection, tread);
    let mut e = EnvelopedContact::default();
    let found = p.envelope(ground, px, pz, probe, fx, fz, &mut e);
    let mut h = GroundHit::default();
    let half_width = tread * 0.5;
    let touched = query_contact_patch(ground, px, pz, probe, fx, fz, p.half_length, half_width, radius, max_slope, &mut h);
    json!({
        "at": [px, pz, probe, fx, fz],
        "tyre": [radius, deflection, tread, max_slope],
        "halfLength": p.half_length,
        "envelope": enveloped(found, &e, collider),
        "contact": listed(touched, &h, collider),
    })
}

/// The circuit models' grounds, as upstream's collider answers them
pub fn ground(models_file: &str) -> Value {
    let text = std::fs::read_to_string(models_file).expect("the models' file");
    let models: Value = serde_json::from_str(&text).expect("JSON");
    let mut chance = Chance(0x5bd1_e995_1234_5678);
    let mut cases = Vec::new();
    for case in models["cases"].as_array().expect("cases") {
        let model = json!(text_hash(case["glb"].as_str().expect("glb")));
        let Some(web) = case["ground"].as_object() else {
            cases.push(json!({"model": model, "ground": null}));
            continue;
        };
        let g = TrackColliderQuery::from_lctg_bytes(&base64(web["lctg"].as_str().expect("LCTG=1"))).expect("a collider");
        let mut hits = Vec::new();
        let mut near = Vec::new();
        for q in web["hits"].as_array().unwrap() {
            let at = &q["at"];
            let mut h = GroundHit::default();
            let found = g.query(f(&at[0]), f(&at[1]), f(&at[2]), &mut h);
            if found {
                near.push((f(&at[0]), f(&at[1]), h.height));
            }
            hits.push(json!({"at": at, "hit": listed(found, &h, Some(&g))}));
        }
        let mut many = Vec::new();
        for q in web["many"].as_array().unwrap() {
            let xs: Vec<f64> = q["xs"].as_array().unwrap().iter().map(f).collect();
            let zs: Vec<f64> = q["zs"].as_array().unwrap().iter().map(f).collect();
            let full = q["full"].as_u64().unwrap() as usize;
            let mut outs = [GroundHit::default(); 8];
            let found = g.query_many(&xs, &zs, f(&q["probe"]), &mut outs, full).expect("the collider answers at once");
            let mut answers = vec![json!(found)];
            for k in 0..xs.len() {
                if (found >> k) & 1 == 1 {
                    answers.push(if k < full { listed(true, &outs[k], Some(&g)) } else { number(outs[k].height) });
                }
            }
            many.push(json!({"xs": q["xs"], "zs": q["zs"], "probe": q["probe"], "full": full, "answers": answers}));
        }
        let mut base = Vec::new();
        for q in web["base"].as_array().unwrap() {
            let at = &q["at"];
            let mut h = GroundHit::default();
            let found = g.query_base(f(&at[0]), f(&at[1]), f(&at[2]), &mut h).expect("the collider has a base");
            base.push(json!({"at": at, "hit": listed(found, &h, Some(&g))}));
        }
        let mut patches = Vec::new();
        for k in 0..if near.is_empty() { 0 } else { 60 } {
            let (x, z, y) = near[k * 7 % near.len()];
            patches.push(patch(&mut chance, &g, Some(&g), x, z, y));
        }
        cases.push(json!({
            "model": model, "fitted": case["fitted"], "scanRunoff": case.get("scanRunoff").cloned().unwrap_or(json!(false)),
            "ground": {"layers": web["layers"], "hits": hits, "many": many, "base": base, "patches": patches}
        }));
    }
    // A smooth ground answers from the patch's middle alone
    let mut flat = Vec::new();
    for k in 0..40 {
        let kind = SurfaceKind::ALL[k % 7];
        let height = (k as f64) * 0.1 - 1.0;
        let ground = FlatGroundQuery::with_surface(height, kind);
        let mut v = patch(&mut chance, &ground, None, 0.0, 0.0, height);
        v["flat"] = json!([height, kind as u8]);
        flat.push(v);
    }
    json!({"revision": lc_sim::V4_PHYSICS_REVISION, "cases": cases, "flat": flat})
}

// ---- The rest of lc-track

fn unit(c: &mut Chance) -> f64 {
    ((c.next() >> 11) as f64) / (1u64 << 53) as f64
}

fn between(c: &mut Chance, low: f64, high: f64) -> f64 {
    low + unit(c) * (high - low)
}

/// A surface's props, at times a made-up one
fn some_props(c: &mut Chance) -> (Value, SurfaceProps) {
    let kind = SurfaceKind::ALL[(c.next() % 7) as usize];
    let mut p = *DEFAULT_SURFACE_TABLE.get(kind);
    if c.next() % 2 == 0 {
        p.bump_height_m = between(c, -0.002, 0.03);
        p.bump_length_m = between(c, -0.1, 3.0);
        p.bump_rise = if c.next() % 2 == 0 { 0.0 } else { between(c, -0.1, 1.2) };
    }
    (json!([kind as u8, p.bump_height_m, p.bump_length_m, p.bump_rise]), p)
}

fn surfaces_part(c: &mut Chance) -> Value {
    let drag: Vec<Value> = (0..600)
        .map(|_| {
            let rr = if c.next() % 8 == 0 { 0.0 } else { between(c, -0.01, 0.6) };
            let (fz, speed) = (between(c, -500.0, 9000.0), between(c, -5.0, 80.0));
            json!([rr, fz, speed, number(surfaces::surface_drag_n(rr, fz, speed))])
        })
        .collect();
    let kerb: Vec<Value> = (0..300)
        .map(|_| {
            let x = between(c, -0.5, 1.6);
            json!([x, number(surfaces::kerb_profile_m(x))])
        })
        .collect();
    let ripple: Vec<Value> = (0..1200)
        .map(|_| {
            let (which, p) = some_props(c);
            let (along, fade) = (between(c, -50.0, 3000.0), between(c, 0.0, 1.0));
            json!([which, along, fade, number(surfaces::surface_ripple_m(&p, along, fade))])
        })
        .collect();
    json!({"drag": drag, "kerb": kerb, "ripple": ripple})
}

fn strips_part(c: &mut Chance) -> Value {
    let shares: Vec<Value> = (0..800)
        .map(|_| {
            let input = [
                between(c, -0.1, 0.1),
                between(c, 15.0, 35.0),
                if c.next() % 10 == 0 { 0.0 } else { between(c, 18.0, 30.0) },
                between(c, 0.0, 0.5),
                between(c, 0.0, 0.02),
                if c.next() % 3 == 0 { patch_load::STRIP_CAMBER_SHIFT } else { between(c, -1.0, 9.0) },
                between(c, -2.0, 2.0),
            ];
            let mut out = [0.0; 3];
            patch_load::compute_contact_band_load_shares(&mut out, input[0], input[1], input[2], input[3], input[4], input[5], input[6]);
            json!([input, [number(out[0]), number(out[1]), number(out[2])]])
        })
        .collect();
    let moment: Vec<Value> = (0..800)
        .map(|_| {
            let fz = if c.next() % 10 == 0 { -10.0 } else { between(c, 0.0, 9000.0) };
            let fy = between(c, -12000.0, 12000.0);
            let width = between(c, 0.15, 0.4);
            let inward = if c.next() % 2 == 0 { -1.0 } else { 1.0 };
            let s0 = between(c, 0.06, 0.6);
            let s1 = between(c, 0.14, 0.62);
            let shares = [s0, s1, 1.0 - s0 - s1];
            let cfa = if c.next() % 8 == 0 { 0.0 } else { between(c, 10_000.0, 300_000.0) };
            let sigma = if c.next() % 8 == 0 { 0.0 } else { between(c, 0.05, 0.6) };
            let mx = patch_load::compute_overturning_moment_nm(fz, fy, width, inward, &shares, cfa, sigma);
            json!([[fz, fy, width, inward, shares, cfa, sigma], number(mx)])
        })
        .collect();
    json!({"shares": shares, "moment": moment})
}

fn asphalt_env(c: &mut Chance) -> (Value, AsphaltEnv) {
    let env = AsphaltEnv {
        air_temp_c: between(c, -5.0, 42.0),
        solar_w_m2: if c.next() % 4 == 0 { 0.0 } else { between(c, -50.0, 1100.0) },
        cloud_cover: between(c, -0.2, 1.2),
        wind_ms: between(c, -1.0, 15.0),
        relative_humidity: between(c, 0.1, 1.1),
        water_mm: if c.next() % 2 == 0 { 0.0 } else { between(c, -0.05, 3.0) },
        deep_temp_c: between(c, 5.0, 30.0),
    };
    let v = json!([env.air_temp_c, env.solar_w_m2, env.cloud_cover, env.wind_ms, env.relative_humidity, env.water_mm, env.deep_temp_c]);
    (v, env)
}

fn asphalt_part(c: &mut Chance) -> Value {
    let p = AsphaltParams::default();
    let cells: Vec<Value> = (0..1500)
        .map(|_| {
            let mut cell = AsphaltCell { skin_c: between(c, -10.0, 70.0), sub_c: between(c, -5.0, 50.0) };
            let before = [cell.skin_c, cell.sub_c];
            let (e, env) = asphalt_env(c);
            let friction = if c.next() % 2 == 0 { 0.0 } else { between(c, -100.0, 30_000.0) };
            let dt = match c.next() % 4 {
                0 => 0.05,
                1 => 60.0,
                _ => between(c, 0.001, 5.0),
            };
            let q = step_cell(&mut cell, &p, &env, friction, dt);
            let fluxes = [q.solar, q.sky, q.convection, q.evaporation, q.friction, q.to_sub].map(number);
            json!([before, e, friction, dt, [number(cell.skin_c), number(cell.sub_c)], fluxes])
        })
        .collect();
    let extra: Vec<Value> = (0..300)
        .map(|_| {
            let (t, cloud) = (between(c, -60.0, 110.0), between(c, -0.2, 1.2));
            json!([t, cloud, number(lc_track::asphalt_thermal::saturation_vapour_kpa(t)), number(lc_track::asphalt_thermal::sky_temp_k(t, cloud))])
        })
        .collect();
    json!({"cells": cells, "extra": extra})
}

/// The road's whole state, folded as `main.rs`'s rows are
fn road_hash(e: &TrackEvolution) -> String {
    let mut all: Vec<f64> = Vec::new();
    all.extend(e.lane_rubber.iter().map(|&x| f64::from(x)));
    all.extend(e.lane_marbles.iter().map(|&x| f64::from(x)));
    all.extend_from_slice(&e.racing_line_rubber);
    all.extend_from_slice(&e.off_line_marbles);
    all.extend_from_slice(&e.sector_temp_delta_c);
    all.push(e.base_track_temp_c);
    all.push(e.time_scale);
    if let Some(a) = e.asphalt() {
        for cell in &a.cells {
            all.push(cell.skin_c);
            all.push(cell.sub_c);
        }
        all.extend_from_slice(&a.pending_friction_j);
    }
    format!("{:016x}", crate::fold(0xcbf2_9ce4_8422_2325, &all))
}

fn sample_list(s: &TrackEvolutionSample) -> Value {
    json!([
        number(s.grip_multiplier),
        number(s.marble_level),
        number(s.rubber_level),
        number(s.track_temp_c),
        number(s.groove_wet_penalty),
        s.wheel_grip_multiplier.map(number),
        s.wheel_marble_level.map(number)
    ])
}

/// One road through a session: cars and wheels over it, rain, sun, and what a tyre finds at places
fn road_script(c: &mut Chance) -> Value {
    let length = if c.next() % 6 == 0 { between(c, 10.0, 99.0) } else { between(c, 800.0, 7000.0) };
    let base = between(c, 15.0, 45.0);
    let mut e = TrackEvolution::new(length, base);
    let mut ops = Vec::new();
    let place = |c: &mut Chance| if c.next() % 30 == 0 { between(c, -length, 3.0 * length) } else { between(c, 0.0, length) };
    for _ in 0..700 {
        let r = c.next() % 100;
        let (op, got) = match r {
            0..=39 => {
                let (s, lat, line) = (place(c), between(c, -8.0, 8.0), between(c, -2.0, 2.0));
                let power = if c.next() % 3 == 0 { between(c, 0.0, 2000.0) } else { between(c, -100.0, 60_000.0) };
                let dt = if c.next() % 20 == 0 { -0.01 } else { between(c, 0.001, 0.2) };
                let wheel = c.next() % 2 == 0;
                if wheel {
                    e.deposit_wheel_pass(s, lat, line, power, dt);
                } else {
                    e.deposit_car_pass(s, lat, line, power, dt);
                }
                (json!([if wheel { "wheel" } else { "car" }, s, lat, line, power, dt]), Value::Null)
            }
            40..=44 => {
                let (rain, dt) = (between(c, -0.2, 1.2), between(c, 0.01, 30.0));
                e.weather_wash(rain, dt);
                (json!(["wash", rain, dt]), Value::Null)
            }
            45..=54 => {
                let (rain, dt) = (between(c, -0.2, 1.2), between(c, 0.001, 0.2));
                e.rain_on(rain, dt);
                (json!(["rain", rain, dt]), Value::Null)
            }
            55..=62 => {
                let (env_v, env) = asphalt_env(c);
                let dt = between(c, 0.01, 2.0);
                e.step_asphalt_thermal(dt, &env);
                (json!(["asphalt", dt, env_v]), Value::Null)
            }
            63..=64 => {
                let x = [0.0, 1.0, 4.0, -1.0, 0.5][(c.next() % 5) as usize];
                e.time_scale = x;
                (json!(["scale", x]), Value::Null)
            }
            65 => {
                let on = c.next() % 3 == 0;
                e.hold_full_grip(on);
                (json!(["hold", on]), Value::Null)
            }
            66 => {
                let r = between(c, -0.2, 1.2);
                e.reset(r);
                (json!(["reset", r]), Value::Null)
            }
            67..=84 => {
                let (s, lat, line) = (place(c), between(c, -8.0, 8.0), between(c, -2.0, 2.0));
                let wet = if c.next() % 3 == 0 { 0.0 } else { between(c, -0.2, 1.2) };
                let severity = between(c, 0.0, 1.5);
                let got = sample_list(&e.sample(s, lat, line, wet, severity));
                (json!(["sample", s, lat, line, wet, severity]), got)
            }
            85..=89 => {
                let s: [f64; 4] = std::array::from_fn(|_| place(c));
                let lat: [f64; 4] = std::array::from_fn(|_| between(c, -8.0, 8.0));
                let water: [f64; 4] = std::array::from_fn(|_| if c.next() % 2 == 0 { 0.0 } else { between(c, 0.0, 3.0) });
                let (line, wet, severity) = (between(c, -2.0, 2.0), between(c, 0.0, 1.0), between(c, 0.0, 1.5));
                let mut out = TrackEvolutionSample::default();
                e.sample_wheels_into(&s, &lat, line, &water, wet, severity, &mut out);
                (json!(["wheels", s, lat, line, water, wet, severity]), sample_list(&out))
            }
            90..=94 => {
                #[allow(clippy::cast_possible_truncation)]
                let water = between(c, -0.5, 4.0) as f32;
                let mut out = [SectorFlux64::default(); FLUX_SECTORS];
                e.downsample_flux_64(water, &mut out);
                let mut folded: Vec<f64> = Vec::new();
                for o in &out {
                    folded.extend([o.rubber_line, o.wetness_line, o.wetness_offline, o.marbles_offline, o.track_temp_c, o.standing_water_mm, o.ripple_energy].map(f64::from));
                }
                (json!(["flux", f64::from(water)]), json!(format!("{:016x}", crate::fold(0xcbf2_9ce4_8422_2325, &folded))))
            }
            95..=96 => (json!(["mean"]), number(e.mean_racing_line_rubber())),
            _ => (json!(["hash"]), json!(road_hash(&e))),
        };
        ops.push(json!([op, got]));
    }
    json!({"length": length, "base": base, "ops": ops, "end": road_hash(&e)})
}

fn road_part(c: &mut Chance) -> Value {
    let scripts: Vec<Value> = (0..24).map(|_| road_script(c)).collect();
    let helpers: Vec<Value> = (0..600)
        .map(|_| {
            let (water, rubber, wet, weight, severity) =
                (between(c, -0.5, 5.0), between(c, -0.2, 1.2), between(c, -0.2, 1.3), between(c, -0.2, 1.2), between(c, -0.1, 1.5));
            json!([
                [water, rubber, wet, weight, severity],
                number(evolution::wetness_from_water(water)),
                number(evolution::wet_groove_grip_effect(rubber, wet, weight, severity)),
                number(evolution::best_grip(wet))
            ])
        })
        .collect();
    let wheels: Vec<Value> = (0..300)
        .map(|_| {
            let (car_s, car_lat, length) = (between(c, -100.0, 6000.0), between(c, -6.0, 6.0), if c.next() % 8 == 0 { 0.5 } else { between(c, 500.0, 6000.0) });
            let (cx, cz) = (between(c, -500.0, 500.0), between(c, -500.0, 500.0));
            let a = between(c, 0.0, 6.2);
            let (tangent, binormal) = ((det64::cos(a), det64::sin(a)), (-det64::sin(a), det64::cos(a)));
            let wheels: [Option<(f64, f64)>; 4] = std::array::from_fn(|_| match c.next() % 6 {
                0 => None,
                1 => Some((cx + between(c, -8.0, 8.0), cz + between(c, -8.0, 8.0))),
                _ => Some((cx + between(c, -2.0, 2.0), cz + between(c, -1.0, 1.0))),
            });
            let (wheelbase, half_track) = (between(c, 0.0, 4.0), between(c, 0.0, 1.0));
            let (mut s, mut lat) = ([0.0; 4], [0.0; 4]);
            evolution::project_wheels_to_track_s_lat(car_s, car_lat, length, (cx, cz), tangent, binormal, &wheels, wheelbase, half_track, &mut s, &mut lat);
            let listed: Vec<Value> = wheels.iter().map(|w| w.map_or(Value::Null, |(x, z)| json!([x, z]))).collect();
            json!([[car_s, car_lat, length, [cx, cz], [tangent.0, tangent.1], [binormal.0, binormal.1], listed, wheelbase, half_track], s.map(number), lat.map(number)])
        })
        .collect();
    json!({"scripts": scripts, "helpers": helpers, "wheels": wheels})
}

pub fn track() -> Value {
    let mut c = Chance(0x2545_f491_4f6c_dd1d);
    let half: Vec<Value> = (0..300)
        .map(|_| {
            let (r, d) = (between(&mut c, -0.1, 0.5), between(&mut c, -0.05, 0.6));
            json!([r, d, number(patch_half_length_m(r, d))])
        })
        .collect();
    json!({
        "revision": lc_sim::V4_PHYSICS_REVISION,
        "halfLength": half,
        "surfaces": surfaces_part(&mut c),
        "strips": strips_part(&mut c),
        "asphalt": asphalt_part(&mut c),
        "road": road_part(&mut c),
    })
}
