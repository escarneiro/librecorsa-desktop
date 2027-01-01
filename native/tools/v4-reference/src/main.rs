//! Upstream's physics V4, as the game drives a player's car, recorded for the port (see Cargo.toml).
//!
//! `drives CARS`: each car of `v4_cars_reference.json` spawned by the game's world (so with V4's calibration of it),
//! then driven at 500 Hz by `VehiclePhysics::step` over a made-up road, in four drives of 8 s. Each step the whole
//! state goes into one row of numbers (`row`, the order the port reads) and into a running FNV-1a hash of their bits;
//! the hash is kept every 10 steps, the row every second. Numbers JSON can't hold are words ("inf", "-inf", "nan").
//!
//! `drives CARS plain`: the same drives of the bare car, `VehiclePhysics::new` on the car's own data, without the world's
//! calibration, garage and tyres (the port's step 14.5.3; the world's spawn is 14.6's). `trace CARS CAR DRIVE [plain]`:
//! one drive with every step's row, to find the first value that differs.
//!
//! `world CARS`: cars together in upstream's `SimWorld` (`world.rs`).
//!
//! `math`: `lc_math::det64`'s functions, the only transcendental ones V4 uses, on fixed inputs: correctly rounded, so
//! any correctly rounded library gives the same bits.
use lc_ai::SimWorld;
use lc_math::det64;
use lc_sim::vehicle::step::VehicleEnv;
use lc_sim::config::CarPhysicsConfig;
use lc_sim::vehicle::{VehicleEvent, VehicleInputs, VehiclePhysics, VehiclePhysicsOptions};
use lc_track::surfaces::DEFAULT_SURFACE_TABLE;
use lc_track::ground::LAYER_NONE;
use lc_track::{GroundHit, GroundQuery, SurfaceKind};
use serde_json::{Value, json};

mod track;
mod tyre;
mod plans;
mod world;

const CODE: u32 = 60;
const STEPS: u64 = 4000;
const HASH_EVERY: u64 = 10;
const ROW_EVERY: u64 = 500;
const WHEEL: usize = 154;
const BODY: usize = 67;

// ---- The made-up road. Only what the port has too: basic operations and det64's functions

/// Flat to z = 150, then rising 2 cm in 100 m with bumps along and across, which fade in and out by z = 400; a banking
/// of 8 % beyond, whole from z = 450. A road 12 m wide with 1 m kerbs, grass past them. The height is continuous
struct MadeRoad;

impl MadeRoad {
    /// Height, and its slopes along x and z
    fn height(x: f64, z: f64) -> (f64, f64, f64) {
        let (rise, rise_dz) = if z < 150.0 { (0.0, 0.0) } else if z < 400.0 { (0.0002 * (z - 150.0), 0.0002) } else { (0.05, 0.0) };
        let (bank, bank_dz) = if z < 400.0 { (0.0, 0.0) } else if z < 450.0 { (0.08 * (z - 400.0) / 50.0, 0.08 / 50.0) } else { (0.08, 0.0) };
        let (mut h, mut dx, mut dz) = (rise + bank * x, bank, rise_dz + bank_dz * x);
        if (150.0..400.0).contains(&z) {
            let u = (z - 150.0) / 250.0;
            let (fade, fade_dz) = (4.0 * u * (1.0 - u), 4.0 * (1.0 - 2.0 * u) / 250.0);
            let (s, c) = (det64::sin(0.9 * z), det64::cos(0.9 * z));
            let (sx, cx) = (det64::sin(1.7 * x), det64::cos(1.7 * x));
            let bumps = 0.025 * s + 0.008 * sx * c;
            h += fade * bumps;
            dx += fade * 0.008 * 1.7 * cx * c;
            dz += fade_dz * bumps + fade * (0.025 * 0.9 * c - 0.008 * 0.9 * sx * s);
        }
        (h, dx, dz)
    }
    fn kind(x: f64) -> SurfaceKind {
        let side = x.abs();
        if side <= 6.0 {
            SurfaceKind::Road
        } else if side <= 7.0 {
            SurfaceKind::Kerb
        } else {
            SurfaceKind::Grass
        }
    }
}

impl GroundQuery for MadeRoad {
    fn query(&self, x: f64, z: f64, _probe_y: f64, out: &mut GroundHit) -> bool {
        let (h, dx, dz) = Self::height(x, z);
        let length = det64::sqrt(dx * dx + 1.0 + dz * dz);
        let kind = Self::kind(x);
        out.height = h;
        (out.nx, out.ny, out.nz) = (-dx / length, 1.0 / length, -dz / length);
        out.surface = kind;
        out.props = *DEFAULT_SURFACE_TABLE.get(kind);
        out.grip = out.props.friction;
        out.layer_idx = LAYER_NONE;
        true
    }
    fn stateless(&self) -> bool {
        true
    }
}

// ---- The drives

struct Drive {
    name: &'static str,
    x: f64,
    z: f64,
    heading: f64,
    speed: f64,
    wet: f64,
    hands: fn(f64) -> VehicleInputs,
}

fn hands(throttle: f64, brake: f64, steer: f64) -> VehicleInputs {
    VehicleInputs { throttle, brake, steer, ..VehicleInputs::default() }
}

const DRIVES: [Drive; 4] = [
    Drive { name: "standing start", x: 0.0, z: 0.0, heading: 0.0, speed: 0.0, wet: 0.0, hands: |t| {
        hands(if t < 5.0 { 1.0 } else { 0.0 }, if (5.0..7.0).contains(&t) { 0.9 } else { 0.0 }, 0.0)
    } },
    Drive { name: "slalom", x: 0.0, z: 20.0, heading: 0.0, speed: 25.0, wet: 0.0, hands: |t| {
        hands(0.5, 0.0, 0.15 * det64::sin(std::f64::consts::PI * t) * (t / 2.0).min(1.0))
    } },
    Drive { name: "bumps and kerbs", x: 3.0, z: 140.0, heading: 0.0, speed: 38.0, wet: 0.0, hands: |t| {
        let steer = if (1.0..2.5).contains(&t) { 0.03 } else if (3.5..5.0).contains(&t) { -0.05 } else { 0.0 };
        hands(0.7, 0.0, steer)
    } },
    Drive { name: "wet corner", x: 0.0, z: 0.0, heading: 0.3, speed: 40.0, wet: 0.7, hands: |t| {
        let throttle = if t < 3.0 { 0.8 } else if t < 5.0 { 0.0 } else { 0.4 };
        hands(throttle, if (4.0..5.0).contains(&t) { 0.5 } else { 0.0 }, 0.12 * (t / 1.5).min(1.0))
    } },
];

/// The whole state, in the order the port reads it (as `sim/outside_physics.cpp` of the V4 trial did)
fn row(v: &mut VehiclePhysics, pull_mean: f64) -> Vec<f64> {
    let mut hit = [0.0; 3];
    v.drain_events(|e| {
        if let VehicleEvent::WallImpact { speed_ms, local_x, local_z } = e {
            if speed_ms > hit[0] {
                hit = [speed_ms, local_x, local_z];
            }
        }
    });
    let mut o: Vec<f64> = Vec::with_capacity(BODY + 4 * WHEEL);
    let b = |x: bool| if x { 1.0 } else { 0.0 };
    o.extend(v.position.to_array());
    o.extend([v.quaternion.x, v.quaternion.y, v.quaternion.z, v.quaternion.w]);
    o.extend(v.velocity.to_array());
    o.extend(v.angular_velocity.to_array());
    o.extend([v.chassis_twist_rad, v.chassis_twist_vel_rad_s]);
    o.extend([f64::from(v.gear), v.engine_omega, v.ice_plate, v.turbo_boost]);
    for i in 0..4 {
        o.push(v.extra_turbo_boosts.get(i).copied().unwrap_or(0.0));
    }
    o.extend([v.clutch_engagement, v.clutch_slip_norm, v.lsd_lock_torque, v.shaft_twist_mean_rad, v.shaft_twist_half_diff_rad, v.dynamic_brake_bias, v.ice_mechanical_power_w, v.driveshaft_power_w]);
    o.extend([v.shift_timer, v.limiter_timer, v.since_upshift_s, v.since_downshift_s, f64::from(v.pending_shift)]);
    o.push(b(v.stall.stalled()));
    o.extend([v.ride_front, v.ride_rear, v.aero_down_n, v.aero_front_n, v.aero_drag_n, v.aero_yaw_deg]);
    o.extend([v.telemetry.ffb_torque_norm, pull_mean]);
    o.push(b(v.wall_contact_now));
    o.push(v.wall_contact_peak_ms);
    o.push(b(v.wall_contact_step));
    o.push(v.wall_impact_step);
    o.extend(hit);
    o.extend([v.telemetry.lon_g, v.telemetry.lat_g]);
    o.extend(v.force.to_array());
    o.extend(v.torque.to_array());
    o.extend(v.body_specific_force.to_array());
    o.extend([v.fuel_kg, v.total_mass_kg, v.max_steer_rad, v.air_density]);
    assert_eq!(o.len(), BODY, "the body's row");
    for w in &v.wheels {
        let from = o.len();
        o.extend(w.hardpoint.to_array());
        o.extend([w.static_hub_dist, w.spring_preload]);
        o.extend(w.hardpoint_world.to_array());
        o.extend(w.hardpoint_vel.to_array());
        let (g, p) = (&w.ground, &w.ground.props);
        o.extend([g.height, g.nx, g.ny, g.nz, f64::from(g.surface as u8), g.grip, f64::from(g.layer_idx)]);
        o.extend([p.friction, p.wet_friction, p.rolling_resistance, p.bump_height_m, p.bump_length_m, p.bump_rise, p.vibration]);
        o.push(b(p.valid_track));
        o.push(p.max_rise_m);
        o.push(b(w.grounded));
        o.extend([w.contact_y, w.hub_y, w.hub_vy, w.compression, w.compression_vel, w.suspension_force, w.bump_stop_travel]);
        o.extend([w.deflection, w.loaded_radius, w.rolling_radius, w.patch_half_length_m, w.vertical_rate, w.fz]);
        let k = &w.kerb_hit;
        o.extend([k.load_fast_n, k.load_mean_n, k.hit_n, k.hit_pow_n2, k.hit_rate_hz, k.since_hit_s]);
        o.push(b(k.armed));
        o.extend([k.since_felt_s, k.felt_run]);
        o.push(b(k.felt_armed));
        o.extend([w.fx, w.fy, w.mz, w.mz_rack, w.mz_twist, w.mz_twist_rack, w.twist_rad, w.twist_steer_rad, w.mx, w.gyro_steer_nm]);
        o.extend([w.omega, w.rotation_rad, w.steer_rad, w.toe_rad, w.compliance_rad, w.camber_compliance_rad, w.rear_toe_compliance_rad, w.caster_trail_m, w.scrub_radius_m, w.camber_left_rad]);
        o.extend([w.slip_ratio, w.tan_slip_angle, w.slip_angle_rad, w.slip_of_peak, w.peak_slip_angle_rad, w.peak_brake_slip_ratio, w.peak_drive_slip_ratio, w.circle_fraction]);
        o.extend([w.cornering_stiffness, w.mu_y, w.mu_x, w.grip_state, w.thermal_grip, w.condition_grip, w.vx, w.vy, w.slip_vel_x]);
        o.extend(w.band_load_shares);
        o.extend(w.band_temps_c);
        o.extend(w.band_flash_c);
        o.extend(w.band_core_temps_c);
        o.extend(w.band_carcass_temps_c);
        o.extend([w.surface_temp_c, w.flash_temp_c, w.core_temp_c, w.rim_temp_c, w.gas_temp_c]);
        o.extend(w.band_wear);
        o.push(w.wear);
        o.extend(w.circumferential_wear.iter().map(|x| f64::from(*x)));
        o.extend([w.flat_spot_severity, w.grain_level, w.blister_level, w.dirty_level]);
        o.extend(w.band_heat_history_ks);
        o.extend(w.band_wear_grip);
        o.extend(w.band_heat_grip);
        o.extend([w.flat_spot_radius_drop_m, w.cold_pressure_psi, w.pressure_psi]);
        let d = &w.brake_disc;
        o.extend([d.surface_temp_c, d.core_temp_c, d.pad_glazing_factor, d.mu_factor, d.disc_thickness_mm, d.initial_thickness_mm]);
        o.extend([w.brake_pressure, w.brake_friction_torque_nm, w.brake_torque_nm, w.drive_torque_nm]);
        assert_eq!(o.len() - from, WHEEL, "a wheel's row");
    }
    o
}

/// FNV-1a over the numbers' bits, the lowest byte first; NaNs as the canonical one
fn fold(mut hash: u64, numbers: &[f64]) -> u64 {
    for x in numbers {
        let bits = if x.is_nan() { 0x7ff8_0000_0000_0000 } else { x.to_bits() };
        for byte in bits.to_le_bytes() {
            hash ^= u64::from(byte);
            hash = hash.wrapping_mul(0x0000_0100_0000_01b3);
        }
    }
    hash
}

/// A number, or what JSON has none for as a word: "inf", "-inf", "nan"
fn number(x: f64) -> Value {
    if x.is_nan() {
        json!("nan")
    } else if x.is_infinite() {
        json!(if x > 0.0 { "inf" } else { "-inf" })
    } else {
        json!(x)
    }
}

fn drive(envelope: &str, d: &Drive, plain: bool, every_row: bool) -> Value {
    let mut world = SimWorld::on_flat_ground();
    let mut bare = None;
    if plain {
        let value: Value = serde_json::from_str(envelope).expect("JSON");
        let config = CarPhysicsConfig::from_json_value(value["config"].clone()).expect("the car's data");
        bare = Some(VehiclePhysics::new(VehiclePhysicsOptions::new(config)));
    } else {
        world.register_car_config_json(CODE, envelope).expect("the car");
        world.set_tyres_json(0, r#"{"compound": "soft"}"#).expect("its tyres");
        world.spawn_car(0, CODE, 0.0, 0.0, 0.0, 0.0, 0.0).expect("spawned");
    }
    let v = match bare.as_mut() {
        Some(v) => v,
        None => &mut world.cars_mut()[0].vehicle,
    };
    let road = MadeRoad;
    v.auto_shift = true;
    v.auto_clutch = true;
    v.ambient_c = 20.0;
    v.track_temp_c = 30.0;
    v.base_track_temp_c = 30.0;
    v.wetness = d.wet;
    v.water_mm = d.wet;
    v.wheel_water_mm = [d.wet; 4];
    v.reset(d.x, d.z, d.heading, d.speed, false, &road, None);
    let pull = v.take_ffb_average();
    let first = row(v, pull);
    let mut hash = fold(0xcbf2_9ce4_8422_2325, &first);
    let mut hashes = Vec::new();
    let mut rows = vec![json!({"step": 0, "row": first.iter().map(|x| number(*x)).collect::<Vec<_>>()})];
    let env = VehicleEnv::ground(&road);
    for step in 1..=STEPS {
        #[allow(clippy::cast_precision_loss)]
        let t = (step - 1) as f64 * 0.002;
        v.step(0.002, &(d.hands)(t), &env);
        let pull = v.take_ffb_average();
        v.ffb_subframe_len = 0;
        let now = row(v, pull);
        hash = fold(hash, &now);
        if step % HASH_EVERY == 0 {
            hashes.push(Value::String(format!("{hash:016x}")));
        }
        if every_row || step == 1 || step % ROW_EVERY == 0 {
            rows.push(json!({"step": step, "row": now.iter().map(|x| number(*x)).collect::<Vec<_>>()}));
        }
    }
    json!({"name": d.name, "x": d.x, "z": d.z, "heading": d.heading, "speed": d.speed, "wet": d.wet, "hashes": hashes, "rows": rows})
}

fn drives(cars_file: &str, plain: bool) -> Value {
    let text = std::fs::read_to_string(cars_file).expect("the cars' file");
    let cars: Value = serde_json::from_str(&text).expect("JSON");
    let mut out = Vec::new();
    for (id, envelope) in cars["cars"].as_object().expect("cars") {
        let envelope = envelope.to_string();
        for d in &DRIVES {
            out.push(json!({"car": id, "drive": drive(&envelope, d, plain, false)}));
            eprintln!("{id}: {}", d.name);
        }
    }
    json!({"revision": lc_sim::V4_PHYSICS_REVISION, "steps": STEPS, "hashEvery": HASH_EVERY, "body": BODY, "wheel": WHEEL, "plain": plain, "drives": out})
}

fn trace(cars_file: &str, car: &str, name: &str, plain: bool) -> Value {
    let text = std::fs::read_to_string(cars_file).expect("the cars' file");
    let cars: Value = serde_json::from_str(&text).expect("JSON");
    let envelope = cars["cars"][car].to_string();
    let d = DRIVES.iter().find(|d| d.name == name).expect("a drive of that name");
    drive(&envelope, d, plain, true)
}

// ---- The maths

/// xorshift64*: the same numbers on every run
struct Chance(u64);
impl Chance {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 >> 12;
        self.0 ^= self.0 << 25;
        self.0 ^= self.0 >> 27;
        self.0.wrapping_mul(0x2545_f491_4f6c_dd1d)
    }
    /// Any bits a quarter of the time, else a number of a useful size, or one of the awkward ones
    fn input(&mut self, low: f64, high: f64) -> f64 {
        let r = self.next();
        #[allow(clippy::cast_precision_loss)]
        let unit = (self.next() >> 11) as f64 / (1u64 << 53) as f64;
        match r % 16 {
            0..=3 => f64::from_bits(self.next()),
            4 => [0.0, -0.0, 1.0, -1.0, 0.5, -0.5, f64::INFINITY, f64::NEG_INFINITY, f64::NAN, 5e-324, f64::MAX, std::f64::consts::PI, std::f64::consts::FRAC_PI_2, 1e22, 709.78, -745.13][(r >> 8) as usize % 16],
            _ => low + unit * (high - low),
        }
    }
}

fn bits(x: f64) -> Value {
    Value::String(format!("{:016x}", x.to_bits()))
}

fn math() -> Value {
    const COUNT: usize = 4096;
    let one: [(&str, fn(f64) -> f64, f64, f64); 10] = [
        ("sin", det64::sin, -20.0, 20.0),
        ("cos", det64::cos, -20.0, 20.0),
        ("tan", det64::tan, -3.0, 3.0),
        ("asin", det64::asin, -1.0, 1.0),
        ("acos", det64::acos, -1.0, 1.0),
        ("atan", det64::atan, -50.0, 50.0),
        ("exp", det64::exp, -40.0, 40.0),
        ("ln", det64::ln, 0.0, 1000.0),
        ("log10", det64::log10, 0.0, 1000.0),
        ("sqrt", det64::sqrt, 0.0, 1000.0),
    ];
    let two: [(&str, fn(f64, f64) -> f64, f64, f64, f64, f64); 3] = [
        ("atan2", det64::atan2, -10.0, 10.0, -10.0, 10.0),
        ("pow", det64::powf, 0.0, 10.0, -4.0, 4.0),
        ("hypot", det64::hypot, -100.0, 100.0, -100.0, 100.0),
    ];
    let mut chance = Chance(0x9e37_79b9_7f4a_7c15);
    let mut out = serde_json::Map::new();
    for (name, f, low, high) in one.iter() {
        let cases: Vec<Value> = (0..COUNT).map(|_| { let x = chance.input(*low, *high); json!([bits(x), bits(f(x))]) }).collect();
        out.insert((*name).to_string(), Value::Array(cases));
    }
    for (name, f, xl, xh, yl, yh) in two {
        let cases: Vec<Value> = (0..COUNT).map(|_| { let (a, b) = (chance.input(xl, xh), chance.input(yl, yh)); json!([bits(a), bits(b), bits(f(a, b))]) }).collect();
        out.insert(name.to_string(), Value::Array(cases));
    }
    Value::Object(out)
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let out = match args.get(1).map(String::as_str) {
        Some("drives") => drives(args.get(2).expect("the cars' file"), args.get(3).is_some_and(|a| a == "plain")),
        Some("trace") => trace(
            args.get(2).expect("the cars' file"),
            args.get(3).expect("the car"),
            args.get(4).expect("the drive"),
            args.get(5).is_some_and(|a| a == "plain"),
        ),
        Some("math") => math(),
        Some("ground") => track::ground(args.get(2).expect("the circuit models' file")),
        Some("track") => track::track(),
        Some("tyre") => tyre::tyre(),
        Some("plans") => plans::plans(args.get(2).expect("the cars' file")),
        Some("world") => world::world(args.get(2).expect("the cars' file")),
        Some("world-trace") => world::trace(args.get(2).expect("the cars' file"), args.get(3).expect("the scene")),
        _ => panic!("drives CARS [plain] | trace CARS CAR DRIVE [plain] | math | ground MODELS | track | tyre"),
    };
    println!("{out}");
}
