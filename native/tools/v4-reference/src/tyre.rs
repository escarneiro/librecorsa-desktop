//! Milestone 14.4's reference: V4's tyre parts (brush, slide, belt; heat, flat spots, water) on made-up inputs

use crate::{Chance, number};
use lc_sim::brush_tyre::BrushTyre;
use lc_sim::v4::belt::{BeltLoads, BeltParams, PatchCoupling, RigidRingBelt, TyreConstruction, pressure_scale};
use lc_sim::v4::brush_v4::{self, BrushV4Input, BrushV4Output, BrushV4Params};
use lc_sim::v4::slide_v4::{self, Slide};
use lc_sim::config::WetTyreTraits;
use lc_sim::v4::flat_spot_v4::{self, FlatSpotV4};
use lc_sim::v4::thermal_v4::{self, CureParams, PadParams, ThermalV4Corner, ThermalV4Input, ThermalV4Params, TreadConditionParams};
use lc_sim::v4::wet_v4::{self, WetV4Input};
use serde_json::{Value, json};

fn unit(c: &mut Chance) -> f64 {
    ((c.next() >> 11) as f64) / (1u64 << 53) as f64
}

fn between(c: &mut Chance, low: f64, high: f64) -> f64 {
    low + unit(c) * (high - low)
}

/// Now and then an awkward number in place of one of a useful size
fn odd(c: &mut Chance, low: f64, high: f64) -> f64 {
    if c.next() % 24 == 0 { [0.0, -0.0, f64::NAN, f64::INFINITY, -1.0, 1.0][(c.next() % 6) as usize] } else { between(c, low, high) }
}

fn nums(v: &[f64]) -> Value {
    Value::Array(v.iter().map(|x| number(*x)).collect())
}

fn slide_list(s: &Slide) -> Vec<f64> {
    vec![s.level, s.level_turning, s.level_across, s.fade_ms, s.floor_ms]
}

fn some_slide(c: &mut Chance) -> Slide {
    let base = [slide_v4::SLICK, slide_v4::ROAD, slide_v4::PERIOD, slide_v4::WET][(c.next() % 4) as usize];
    if c.next() % 3 == 0 { base.at(between(c, 0.0, 1.0)) } else { base }
}

fn slide_part(c: &mut Chance) -> Value {
    let rows: Vec<Value> = (0..1500)
        .map(|_| {
            let s = some_slide(c);
            let (surface, slide, across, theta, wet) = (odd(c, -40.0, 60.0), odd(c, 0.0, 40.0), between(c, 0.0, 1.0), odd(c, 0.0, 6.0), between(c, 0.0, 1.0));
            let built = [TyreConstruction::RadialSlick, TyreConstruction::BiasSlick, TyreConstruction::F1Slick, TyreConstruction::Treaded][(c.next() % 4) as usize];
            let mut out = slide_list(&s);
            out.extend([surface, slide, across, theta, wet, built as u8 as f64]);
            out.extend(slide_list(&s.turning(surface, slide)));
            out.extend(slide_list(&s.toward(across)));
            out.extend(slide_list(&s.at(wet)));
            out.extend(slide_list(&s.built(built)));
            out.push(s.share(slide, theta));
            out.push(s.turning(surface, slide).toward(across).share(slide, theta));
            nums(&out)
        })
        .collect();
    json!(rows)
}

fn brush_params(c: &mut Chance) -> (BrushV4Params, Vec<f64>) {
    let p = BrushV4Params {
        tan_peak: odd(c, 0.02, 0.25),
        long_stiffness_mult: odd(c, 0.5, 2.5),
        half_length_m: between(c, 0.04, 0.2),
        width_m: between(c, 0.15, 0.4),
        slide: some_slide(c),
        strip_rate_n_m: if c.next() % 4 == 0 { 0.0 } else { between(c, 1e4, 4e5) },
    };
    let mut l = vec![p.tan_peak, p.long_stiffness_mult, p.half_length_m, p.width_m, p.strip_rate_n_m];
    l.extend(slide_list(&p.slide));
    (p, l)
}

fn curve(c: &mut Chance) -> Option<BrushTyre> {
    if c.next() % 3 == 0 {
        return None;
    }
    Some(BrushTyre {
        tan_peak0: 0.1,
        tan_peak_per_ref_load: 0.0,
        peak_load_ref_n: 4000.0,
        peak_pressure_gain: 0.0,
        long_stiffness_mult: 1.0,
        exponent: if c.next() % 2 == 0 { 2.0 } else { between(c, 1.5, 3.0) },
        fullness: if c.next() % 2 == 0 { 0.0 } else { between(c, -0.1, 0.3) },
        falloff_level: 0.8,
        falloff_speed: 0.0,
        speed_sensitivity: if c.next() % 3 == 0 { 0.0 } else { between(c, 0.0, 0.02) },
        relaxation_length: 0.3,
    })
}

fn brush_part(c: &mut Chance) -> Value {
    let rows: Vec<Value> = (0..3000)
        .map(|_| {
            let (p, mut row) = brush_params(c);
            let t = curve(c);
            row.extend(t.map_or(vec![-1.0, 0.0, 0.0], |t| vec![t.exponent, t.fullness, t.speed_sensitivity]));
            let a = between(c, 0.0, 1.0);
            let b = between(c, 0.0, 1.0 - a);
            let inp = BrushV4Input {
                fz: odd(c, -200.0, 9000.0),
                mu_x: between(c, 0.8, 2.0),
                mu_y: between(c, 0.8, 2.0),
                kappa: if c.next() % 3 == 0 { odd(c, -1.0, 4.0) } else { odd(c, -0.2, 0.2) },
                tan_alpha: if c.next() % 3 == 0 { odd(c, -3.0, 3.0) } else { odd(c, -0.3, 0.3) },
                tan_alpha_camber: between(c, -0.05, 0.05),
                inward: if c.next() % 2 == 0 { -1.0 } else { 1.0 },
                shares: [a, b, 1.0 - a - b],
                strip_dz: [odd(c, -0.01, 0.01), between(c, -0.01, 0.01), between(c, -0.01, 0.01)],
                vsx: odd(c, -30.0, 30.0),
                vsy: between(c, -30.0, 30.0),
                surface_ms: odd(c, -80.0, 80.0),
            };
            row.extend([inp.fz, inp.mu_x, inp.mu_y, inp.kappa, inp.tan_alpha, inp.tan_alpha_camber, inp.inward]);
            row.extend(inp.shares);
            row.extend(inp.strip_dz);
            row.extend([inp.vsx, inp.vsy, inp.surface_ms]);
            let mut o = BrushV4Output::default();
            brush_v4::brush_v4_curve(&p, t.as_ref(), &inp, &mut o);
            let mut out = vec![o.fx, o.fy, o.mz_align, o.mx_overturn, o.pneumatic_trail_m, o.sliding_fraction, o.slip_norm, o.sliding_grip, o.cornering_stiffness, o.long_stiffness];
            out.extend(o.strip_fz);
            out.extend(o.strip_fx);
            out.extend(o.strip_fy);
            out.extend(o.strip_power_w);
            let exponent = t.map_or(2.0, |t| t.exponent);
            let (slide_ms, free_ms) = (odd(c, 0.0, 3.0), between(c, 0.2, 3.0));
            let (k, ta) = brush_v4::stored_slip(&p, exponent, inp.kappa, inp.tan_alpha, slide_ms, free_ms);
            let (hk, ht) = brush_v4::hold_slips(inp.kappa * 8.0, inp.tan_alpha);
            out.extend([slide_ms, free_ms, k, ta, hk, ht]);
            json!({"in": nums(&row), "out": nums(&out)})
        })
        .collect();
    json!(rows)
}

fn helpers_part(c: &mut Chance) -> Value {
    let rows: Vec<Value> = (0..1000)
        .map(|_| {
            let (x, eps, a, theta) = (odd(c, -3.0, 3.0), between(c, 1e-4, 1.0), between(c, 0.03, 0.2), odd(c, -0.5, 1.5));
            let shares = [between(c, 0.0, 0.6), between(c, 0.0, 0.6), between(c, 0.0, 0.6)];
            let dz = [odd(c, -0.02, 0.02), odd(c, -0.02, 0.02), between(c, -0.02, 0.02)];
            let (fz, rate) = (odd(c, -100.0, 8000.0), between(c, 0.0, 5e5));
            let l = brush_v4::strip_loads(fz, &shares, &dz, rate);
            let mut v = vec![x, eps, a, theta, fz, rate];
            v.extend(shares);
            v.extend(dz);
            v.extend([brush_v4::smooth_sign(x, eps), brush_v4::force_share(theta), brush_v4::pneumatic_trail(a, theta), brush_v4::rack_pneumatic_trail(a, theta), brush_v4::rack_output_theta(theta)]);
            v.extend(l);
            nums(&v)
        })
        .collect();
    json!(rows)
}

fn construction(c: &mut Chance) -> TyreConstruction {
    TyreConstruction::ALL[(c.next() % 4) as usize]
}

fn belt_params(c: &mut Chance) -> (BeltParams, Vec<f64>) {
    let (r, rim, w) = (odd(c, 0.2, 0.4), between(c, 0.15, 0.3), between(c, 0.15, 0.4));
    let mass = if c.next() % 2 == 0 { -1.0 } else { odd(c, 5.0, 15.0) };
    let built = construction(c);
    let mut p = BeltParams::for_tyre_of_mass(r, rim, w, if mass < 0.0 { None } else { Some(mass) }, built);
    let scale = if c.next() % 3 == 0 { between(c, 0.5, 2.0) } else { 1.0 };
    if scale != 1.0 {
        p.scale_lateral(scale);
    }
    (p, vec![r, rim, w, mass, built as u8 as f64, scale])
}

fn params_list(p: &BeltParams) -> Vec<f64> {
    let mut v = vec![p.mass_kg];
    v.extend(p.inertia);
    v.extend(p.k0);
    v.extend(p.c);
    v.push(p.base_freq_hz);
    v
}

fn belt_part(c: &mut Chance) -> Value {
    let params: Vec<Value> = (0..600)
        .map(|_| {
            let (p, mut row) = belt_params(c);
            let (psi, opt, lr) = (odd(c, 0.0, 40.0), odd(c, 15.0, 30.0), between(c, 0.2, 0.35));
            row.extend([psi, opt, lr]);
            let mut out = params_list(&p);
            out.extend(p.natural_frequencies_hz(psi, opt));
            out.extend(p.stiffness(psi, opt));
            out.extend([p.lateral_compliance_m_per_n(lr), p.lateral_frequency_hz(), pressure_scale(psi, opt, between(c, 0.0, 1.0))]);
            json!({"in": nums(&row), "out": nums(&out)})
        })
        .collect();
    let scripts: Vec<Value> = (0..25)
        .map(|_| {
            let (p, row) = belt_params(c);
            let (psi, opt) = (between(c, 15.0, 35.0), 26.0);
            let k = p.stiffness(psi, opt);
            let mut b = RigidRingBelt::default();
            let steps: Vec<Value> = (0..200)
                .map(|_| {
                    let fz = between(c, 0.0, 8000.0);
                    let lr = between(c, 0.25, 0.32);
                    let loads = BeltLoads::at_patch(between(c, -6000.0, 6000.0), between(c, -6000.0, 6000.0), fz, lr, between(c, -50.0, 50.0), between(c, -200.0, 200.0));
                    let omega = odd(c, -20.0, 250.0);
                    let dt = if c.next() % 30 == 0 { odd(c, -0.001, 0.004) } else { 0.002 };
                    let pc = PatchCoupling { c_long: odd(c, 0.0, 2e5), c_lat: odd(c, 0.0, 2e5), r_roll: between(c, 0.25, 0.32), r_loaded: lr };
                    let kind = c.next() % 3;
                    let mut out = vec![kind as f64, omega, dt, pc.c_long, pc.c_lat, pc.r_roll, pc.r_loaded];
                    out.extend(loads.force);
                    out.extend(loads.moment);
                    let rr = match kind {
                        0 => b.step(&p, &k, &loads, omega, dt),
                        1 => b.step_coupled(&p, &k, &loads, omega, dt, &pc),
                        _ => {
                            let (rr, link) = b.step_coupled_rim(&p, &k, &loads, omega, dt, &pc);
                            let later = omega + between(c, -2.0, 2.0);
                            out.push(later);
                            if let Some(l) = link {
                                out.extend([l.omega, l.vel[0], l.vel[1], l.ang_vel[0], l.ang_vel[1], l.torque[0], l.torque[1]]);
                                b.finish_longitudinal(&l, later, dt);
                            }
                            rr
                        }
                    };
                    out.extend([rr.fx_rim, rr.fy_rim, rr.fz_rim, rr.mx_rim, rr.my_rim, rr.mz_rim]);
                    out.extend(b.disp);
                    out.extend(b.rot);
                    out.extend(b.vel);
                    out.extend(b.ang_vel);
                    out.extend(b.patch_velocity(pc.r_roll, lr));
                    out.push(b.energy(&p, &k));
                    nums(&out)
                })
                .collect();
            json!({"in": nums(&row), "psi": psi, "steps": steps})
        })
        .collect();
    json!({"params": params, "scripts": scripts})
}

fn heat_params(c: &mut Chance) -> (ThermalV4Params, Vec<f64>) {
    let cure = if c.next() % 2 == 0 {
        CureParams::default()
    } else {
        CureParams { pre_exp_per_s: between(c, 1e7, 1e9), activation_j_mol: between(c, 6e4, 1e5), onset_c: between(c, 60.0, 110.0), onset_width_c: between(c, 2.0, 20.0), green_loss: between(c, 0.0, 0.03), aged_loss: between(c, 0.0, 0.1), plateau: [between(c, 0.2, 0.4), between(c, 0.5, 0.8)] }
    };
    let steel = c.next() % 2 == 0;
    let p = ThermalV4Params {
        c_surf: between(c, 200.0, 1500.0),
        c_bulk: between(c, 800.0, 4000.0),
        c_carcass: between(c, 2000.0, 9000.0),
        g_surf_bulk: between(c, 5.0, 60.0),
        g_bulk_carcass: between(c, 5.0, 60.0),
        g_band_surf: 2.0,
        g_band_bulk: 10.0,
        g_carcass_gas: between(c, 0.0, 20.0),
        g_rim_gas: between(c, 0.0, 20.0),
        c_gas: between(c, 20.0, 80.0),
        c_rim: between(c, 3000.0, 9000.0),
        disc_rim_emissivity: between(c, 0.3, 0.9),
        disc_rim_area_m2: between(c, 0.01, 0.1),
        disc_rim_conv_wk: [between(c, 0.0, 5.0), between(c, 0.0, 0.5)],
        rim_air_wk: [between(c, 0.0, 10.0), between(c, 0.0, 1.0)],
        surf_air: [between(c, 0.0, 5.0), between(c, 0.0, 30.0), if c.next() % 2 == 0 { 0.0 } else { between(c, 0.0, 0.01) }],
        carcass_air_wk: [between(c, 0.0, 10.0), between(c, 0.0, 1.0)],
        road_wk: if c.next() % 5 == 0 { 0.0 } else { between(c, 5.0, 60.0) },
        tread_heat_share: between(c, 0.3, 0.9),
        fric_to_bulk: between(c, 0.0, 0.5),
        roll_to_bulk: between(c, 0.2, 0.9),
        hysteresis: between(c, 0.0, 0.05),
        surface_hysteresis: if c.next() % 2 == 0 { 0.0 } else { between(c, 0.0, 0.01) },
        roll_ref_c: between(c, 60.0, 110.0),
        pressure_rolling_gain: if c.next() % 2 == 0 { 0.0 } else { between(c, 0.0, 1.0) },
        cold_psi: between(c, 14.0, 30.0),
        cold_ref_c: between(c, 10.0, 40.0),
        stretch_per_psi: if c.next() % 2 == 0 { 0.0 } else { between(c, 0.0, 0.01) },
        optimal_psi: between(c, 18.0, 30.0),
        cure,
        tread: TreadConditionParams { blister_onset_c: between(c, 100.0, 140.0), blister_rate: 0.0035, blister_cliff: thermal_v4::BLISTER_CLIFF, blister_cliff_loss: thermal_v4::BLISTER_CLIFF_LOSS },
        pad: PadParams::for_compound(if steel { lc_sim::brake_physics::BrakeCompoundKind::EnduranceSteel } else { lc_sim::brake_physics::BrakeCompoundKind::CarbonCeramic }),
    };
    let mut l = vec![p.c_surf, p.c_bulk, p.c_carcass, p.g_surf_bulk, p.g_bulk_carcass, p.g_band_surf, p.g_band_bulk, p.g_carcass_gas, p.g_rim_gas, p.c_gas, p.c_rim, p.disc_rim_emissivity, p.disc_rim_area_m2];
    l.extend(p.disc_rim_conv_wk);
    l.extend(p.rim_air_wk);
    l.extend(p.surf_air);
    l.extend(p.carcass_air_wk);
    l.extend([p.road_wk, p.tread_heat_share, p.fric_to_bulk, p.roll_to_bulk, p.hysteresis, p.surface_hysteresis, p.roll_ref_c, p.pressure_rolling_gain, p.cold_psi, p.cold_ref_c, p.stretch_per_psi, p.optimal_psi]);
    let q = &p.cure;
    l.extend([q.pre_exp_per_s, q.activation_j_mol, q.onset_c, q.onset_width_c, q.green_loss, q.aged_loss, q.plateau[0], q.plateau[1]]);
    l.extend([p.tread.blister_onset_c, if steel { 1.0 } else { 0.0 }]);
    (p, l)
}

fn corner_list(k: &ThermalV4Corner) -> Vec<f64> {
    let mut v = k.t_surf.to_vec();
    v.extend(k.t_bulk);
    v.extend([k.t_carcass, k.t_gas, k.t_rim, k.t_disc, k.t_pad, k.xi_cure, k.grain, k.blister, k.gas_mass_ratio, k.leak_per_s, k.pressure_psi, k.pad_interface_c]);
    v
}

fn heat_part(c: &mut Chance) -> Value {
    let laws: Vec<Value> = (0..1500)
        .map(|_| {
            let (p, _) = heat_params(c);
            let (xi, bulk, grain, blister, v) = (odd(c, -0.1, 1.1), odd(c, 20.0, 160.0), odd(c, -0.2, 1.2), between(c, 0.0, 1.0), odd(c, -80.0, 80.0));
            let mut row = vec![p.cure.pre_exp_per_s, p.cure.activation_j_mol, p.cure.onset_c, p.cure.onset_width_c, p.cure.green_loss, p.cure.aged_loss, p.cure.plateau[0], p.cure.plateau[1]];
            row.extend(p.surf_air);
            row.extend([xi, bulk, grain, blister, v]);
            row.extend([thermal_v4::cure_rate(xi, bulk, &p.cure), thermal_v4::cure_grip(xi, &p.cure), thermal_v4::blister_cliff_grip(blister, &p.tread), thermal_v4::tread_condition_grip(xi, grain, blister, &p.cure), thermal_v4::band_air_conductance(&p, v)]);
            nums(&row)
        })
        .collect();
    let scripts: Vec<Value> = (0..25)
        .map(|_| {
            let (p, row) = heat_params(c);
            let (tyre, disc) = (between(c, 10.0, 90.0), between(c, 20.0, 500.0));
            let mut k = ThermalV4Corner::at(tyre, disc, p.cold_psi);
            let steps: Vec<Value> = (0..240)
                .map(|_| {
                    if c.next() % 200 == 0 {
                        k.puncture(odd(c, 0.0, 2.0));
                    }
                    let a = between(c, 0.0, 1.0);
                    let b = between(c, 0.0, 1.0 - a);
                    let inp = ThermalV4Input {
                        strip_power_w: [between(c, -100.0, 20000.0), between(c, 0.0, 20000.0), between(c, 0.0, 20000.0)],
                        shares: [a, b, 1.0 - a - b],
                        fz: odd(c, -100.0, 8000.0),
                        wheel_speed_ms: between(c, -5.0, 80.0),
                        car_speed_ms: between(c, -5.0, 80.0),
                        ambient_c: between(c, 0.0, 40.0),
                        track_temp_c: between(c, 0.0, 60.0),
                        heat_scale: between(c, 0.5, 1.0),
                        road_extra_wk: between(c, 0.0, 20.0),
                        carcass_extra_wk: between(c, 0.0, 5.0),
                        rim_extra_wk: between(c, 0.0, 5.0),
                        disc_surface_c: between(c, 20.0, 900.0),
                        disc_core_c: between(c, 20.0, 700.0),
                        brake_power_w: between(c, -10.0, 3e5),
                    };
                    let dt = if c.next() % 40 == 0 { odd(c, -0.001, 0.01) } else { 0.002 };
                    let mut out = inp.strip_power_w.to_vec();
                    out.extend(inp.shares);
                    out.extend([inp.fz, inp.wheel_speed_ms, inp.car_speed_ms, inp.ambient_c, inp.track_temp_c, inp.heat_scale, inp.road_extra_wk, inp.carcass_extra_wk, inp.rim_extra_wk, inp.disc_surface_c, inp.disc_core_c, inp.brake_power_w, dt]);
                    let psi = thermal_v4::step_thermal_v4(&mut k, &p, &inp, dt);
                    out.push(psi);
                    out.extend(corner_list(&k));
                    out.extend([k.tyre_heat_j(&p), k.deflated_gas_ratio(&p)]);
                    nums(&out)
                })
                .collect();
            json!({"in": nums(&row), "at": [tyre, disc], "steps": steps})
        })
        .collect();
    json!({"laws": laws, "scripts": scripts})
}

fn flat_part(c: &mut Chance) -> Value {
    let positions: Vec<Value> = (0..600).map(|_| { let r = odd(c, -200.0, 200.0); nums(&[r, flat_spot_v4::bin_position(r)]) }).collect();
    let scripts: Vec<Value> = (0..40)
        .map(|_| {
            let mut f = FlatSpotV4::default();
            let steps: Vec<Value> = (0..150)
                .map(|n| {
                    let cleared = c.next() % 150 == 0;
                    if cleared {
                        f.clear();
                    }
                    let (rot, omega, r, vx, kappa, power, a, wear, dt) = (odd(c, -100.0, 600.0), odd(c, -5.0, 60.0), odd(c, 0.25, 0.35), odd(c, -5.0, 70.0), if c.next() % 3 == 0 { between(c, -0.2, 0.2) } else { odd(c, -1.0, -0.2) }, odd(c, 0.0, 4e5), odd(c, 0.04, 0.2), odd(c, 0.0, 3.0), if c.next() % 30 == 0 { odd(c, -0.002, 0.01) } else { 0.002 });
                    f.abrade(rot, omega, r, vx, kappa, power, a, wear, dt);
                    let (rot2, omega2, a2) = (odd(c, -100.0, 600.0), odd(c, -60.0, 200.0), odd(c, -0.05, 0.3));
                    let s = f.sample(rot2, omega2, r, a2);
                    let mut out = vec![if cleared { 1.0 } else { 0.0 }, rot, omega, r, vx, kappa, power, a, wear, dt, rot2, omega2, a2, s.radius_drop_m, s.radius_drop_rate_ms, s.flat_chord_alignment, f.severity(), f.peak_phase_rad(), f.max_drop_m];
                    // The bins now and then: each of them shows in what the patch reads
                    if n % 25 == 24 {
                        out.extend(f.drop_m);
                    }
                    nums(&out)
                })
                .collect();
            json!(steps)
        })
        .collect();
    json!({"positions": positions, "scripts": scripts})
}

fn water_part(c: &mut Chance) -> Value {
    let rows: Vec<Value> = (0..3000)
        .map(|_| {
            let tread = match c.next() % 4 {
                0 => None,
                1 => Some(0.0),
                _ => Some(between(c, 1.0, 8.0)),
            };
            let t = WetTyreTraits { dry_grip: 1.0, wet_grip: between(c, 0.5, 1.0), clear_mm: odd(c, 0.0, 4.0), tread_depth_mm: tread, temp_shift_c: 0.0, dry_wear_scale: 1.0, dry_heat_scale: 1.0, wet_wear_scale: 1.0 };
            let a = between(c, 0.0, 1.0);
            let b = between(c, 0.0, 1.0 - a);
            let inp = WetV4Input {
                fz: odd(c, -100.0, 8000.0),
                shares: [a, b, 1.0 - a - b],
                half_length_m: odd(c, 0.0, 0.2),
                width_m: odd(c, 0.1, 0.4),
                pressure_psi: odd(c, 0.0, 35.0),
                water_mm: if c.next() % 6 == 0 { 0.0 } else { odd(c, 0.0, 5.0) },
                speed_ms: odd(c, -10.0, 90.0),
                wear: odd(c, -0.2, 1.2),
                severity: odd(c, 0.0, 1.5),
            };
            let o = wet_v4::wet_v4(&t, &inp);
            let mut row = vec![t.wet_grip, t.clear_mm, tread.unwrap_or(-1.0), inp.fz];
            row.extend(inp.shares);
            row.extend([inp.half_length_m, inp.width_m, inp.pressure_psi, inp.water_mm, inp.speed_ms, inp.wear, inp.severity]);
            row.extend(o.strip_kpa);
            row.extend(o.v_crit_ms);
            row.extend(o.lift);
            row.extend([o.hydroplane_ratio, o.grip_load_share]);
            row.extend(o.grip_shares);
            row.extend([o.half_length_scale, o.film_grip, o.clear_mm, o.drag_n, o.water_flux_l_s]);
            row.extend([wet_v4::clearing_mm(&t, inp.wear), wet_v4::critical_speed_ms(inp.pressure_psi * 7.0, inp.water_mm, t.clear_mm), wet_v4::planing_speed_ms(inp.pressure_psi * 7.0, inp.water_mm, t.clear_mm), wet_v4::film_grip(&t, inp.water_mm, inp.severity)]);
            nums(&row)
        })
        .collect();
    json!(rows)
}

pub fn tyre() -> Value {
    let mut c = Chance(0x7e4a_11d3_0c5b_9a27);
    json!({
        "revision": lc_sim::V4_PHYSICS_REVISION,
        "slide": slide_part(&mut c),
        "brush": brush_part(&mut c),
        "helpers": helpers_part(&mut c),
        "belt": belt_part(&mut c),
        "heat": heat_part(&mut c),
        "flat": flat_part(&mut c),
        "water": water_part(&mut c),
    })
}
