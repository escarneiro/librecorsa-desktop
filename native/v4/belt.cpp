#include "v4/belt.hpp"

#include "v4/rust.hpp"

#include <numbers>

namespace lcd::v4 {

namespace {
constexpr std::array<double, 6> kAxisFrequencyShare{1.0, 0.92, 1.1, 0.86, 0.8, 0.9};

void axis(double& x, double& v, double f, double k, double c, double m, double dt) {
    const double num = v + dt * (f - k * x) / m;
    const double den = 1.0 + dt * c / m + kBeltImplicit * dt * dt * k / m;
    v = num / den;
    x += dt * v;
}
} // namespace

double baseFrequency(double aspect) {
    const double a = std::isfinite(aspect) ? aspect : 0.4;
    return rclamp(98.0 - 70.0 * a, kBeltFrequencyLeast, kBeltFrequencyMost);
}

double pressureScale(double pressurePsi, double optimalPsi, double sensitivity) {
    if (std::isnan(optimalPsi) || optimalPsi <= 0.0 || !std::isfinite(pressurePsi))
        return kPressureScaleLeast;
    const double p = rmax(pressurePsi, 0.0);
    const double rel = (p - optimalPsi) / optimalPsi;
    const double collapse = rmin(p / (kCollapseShare * optimalPsi), 1.0);
    return rclamp((1.0 + sensitivity * rel) * collapse, kPressureScaleLeast, kPressureScaleMost);
}

BeltParams BeltParams::forTyre(double radius, double rimRadius, double width, std::optional<double> tyreMass,
                               TyreConstruction construction) {
    const double r = rmax(radius, 0.1);
    const double rim = rclamp(rimRadius, 0.05, r - 0.02);
    const double w = rmax(width, 0.05);
    const double tau = 2.0 * std::numbers::pi;
    const double tyreKg = tyreMass && *tyreMass > 0.0 && std::isfinite(*tyreMass)
                              ? *tyreMass
                              : arealDensity(construction) * (tau * r * w + tau * (r * r - rim * rim));
    BeltParams p;
    p.mass = kBeltMassShare * tyreKg;
    const double rb = r - 0.01;
    const double spin = p.mass * rb * rb;
    p.inertia = {0.5 * spin, spin, 0.5 * spin};
    p.baseFrequency = v4::baseFrequency((r - rim) / w);
    const std::array<double, 6> m = p.masses();
    for (std::size_t i = 0; i < 6; ++i) {
        const double f =
            rclamp(p.baseFrequency * kAxisFrequencyShare[i], kBeltFrequencyLeast, kBeltFrequencyMost);
        const double om = tau * f;
        p.k0[i] = m[i] * om * om;
        p.c[i] = 2.0 * kBeltDampingRatio * exact::sqrt(p.k0[i] * m[i]);
    }
    return p;
}

std::array<double, 6> BeltParams::masses() const {
    return {mass, mass, mass, inertia[0], inertia[1], inertia[2]};
}

std::array<double, 6> BeltParams::naturalFrequencies(double pressurePsi, double optimalPsi) const {
    const std::array<double, 6> k = stiffness(pressurePsi, optimalPsi);
    const std::array<double, 6> m = masses();
    std::array<double, 6> f{};
    for (std::size_t i = 0; i < 6; ++i)
        f[i] = exact::sqrt(k[i] / m[i]) / (2.0 * std::numbers::pi);
    return f;
}

double BeltParams::lateralCompliance(double loadedRadius) const {
    return 1.0 / k0[1] + loadedRadius * loadedRadius / k0[3];
}

double BeltParams::lateralFrequency() const {
    return exact::sqrt(k0[1] / mass) / (2.0 * std::numbers::pi);
}

void BeltParams::scaleLateral(double f) {
    const double fc = exact::sqrt(f);
    for (const std::size_t ax : {1U, 3U}) {
        k0[ax] *= f;
        c[ax] *= fc;
    }
}

std::array<double, 6> BeltParams::stiffness(double pressurePsi, double optimalPsi) const {
    std::array<double, 6> k{};
    for (std::size_t i = 0; i < 6; ++i)
        k[i] = k0[i] * pressureScale(pressurePsi, optimalPsi, kPressureSensitivity[i]);
    return k;
}

BeltLoads BeltLoads::atPatch(double fx, double fy, double fz, double loadedRadius, double mx, double mz) {
    return {{fx, fy, fz}, {loadedRadius * fy + mx, -loadedRadius * fx, mz}};
}

RimReaction Belt::rimReaction(const BeltParams& p, const std::array<double, 6>& k) const {
    return {k[0] * disp[0] + p.c[0] * vel[0],   k[1] * disp[1] + p.c[1] * vel[1],
            k[2] * disp[2] + p.c[2] * vel[2],   k[3] * rot[0] + p.c[3] * angVel[0],
            k[4] * rot[1] + p.c[4] * angVel[1], k[5] * rot[2] + p.c[5] * angVel[2]};
}

std::array<double, 2> Belt::patchVelocity(double rollingRadius, double loadedRadius) const {
    return {vel[0] - rollingRadius * angVel[1], vel[1] + loadedRadius * angVel[0]};
}

RimReaction Belt::step(const BeltParams& p, const std::array<double, 6>& k, const BeltLoads& loads,
                       double omega, double dt, const PatchCoupling& pc) {
    const auto [rim, link] = stepRim(p, k, loads, omega, dt, pc);
    if (link)
        finishLongitudinal(*link, omega, dt);
    return rimReaction(p, k);
}

std::pair<RimReaction, std::optional<LongitudinalLink>> Belt::stepRim(const BeltParams& p,
                                                                      const std::array<double, 6>& k,
                                                                      const BeltLoads& loads, double omega,
                                                                      double dt, const PatchCoupling& pc) {
    if (std::isnan(dt) || dt <= 0.0)
        return {rimReaction(p, k), std::nullopt};
    const double th = kBeltImplicit;
    const auto diag = [&](double m, double c, double kk) { return m + dt * c + th * dt * dt * kk; };
    const double cLat = std::isfinite(pc.cLat) ? rmax(pc.cLat, 0.0) : 0.0;

    axis(disp[2], vel[2], loads.force[2], k[2], p.c[2], p.mass, dt);

    const LongitudinalLink link = longitudinalLink(p, k, loads, omega, dt, pc);

    {
        const double g = std::isfinite(omega) ? p.inertia[1] * omega : 0.0;
        const double ay = diag(p.mass, p.c[1], k[1]);
        const double a11 = diag(p.inertia[0], p.c[3], k[3]);
        const double a22 = diag(p.inertia[2], p.c[5], k[5]);
        const double a12 = -dt * g;
        const double a21 = dt * g;
        const double det = a11 * a22 - a12 * a21;
        const auto solve = [&](const std::array<double, 3>& v) -> std::array<double, 3> {
            return {v[0] / ay, (v[1] * a22 - a12 * v[2]) / det, (a11 * v[2] - a21 * v[1]) / det};
        };
        const std::array<double, 3> u{1.0, pc.rLoaded, 0.0};
        const double uv = u[0] * vel[1] + u[1] * angVel[0];
        const std::array<double, 3> b{
            p.mass * vel[1] + dt * (loads.force[1] - k[1] * disp[1]) + dt * cLat * u[0] * uv,
            p.inertia[0] * angVel[0] + dt * (loads.moment[0] - k[3] * rot[0]) + dt * cLat * u[1] * uv,
            p.inertia[2] * angVel[2] + dt * (loads.moment[2] - k[5] * rot[2]),
        };
        const std::array<double, 3> y = solve(b);
        const std::array<double, 3> z = solve(u);
        const double s =
            dt * cLat * (u[0] * y[0] + u[1] * y[1]) / (1.0 + dt * cLat * (u[0] * z[0] + u[1] * z[1]));
        vel[1] = y[0] - s * z[0];
        angVel[0] = y[1] - s * z[1];
        angVel[2] = y[2] - s * z[2];
        disp[1] += dt * vel[1];
        rot[0] += dt * angVel[0];
        rot[2] += dt * angVel[2];
    }
    RimReaction rr = rimReaction(p, k);
    const double v = link.vel[0];
    const double w = link.angVel[0];
    rr.fx = k[0] * (disp[0] + dt * v) + p.c[0] * v;
    rr.my = k[4] * (rot[1] + dt * w) + p.c[4] * w;
    return {rr, link};
}

LongitudinalLink Belt::longitudinalLink(const BeltParams& p, const std::array<double, 6>& k,
                                        const BeltLoads& loads, double omega, double dt,
                                        const PatchCoupling& pc) const {
    const double th = kBeltImplicit;
    const double c = std::isfinite(pc.cLong) ? rmax(pc.cLong, 0.0) : 0.0;
    const double r = pc.rRoll;
    const double m = p.mass;
    const double ib = p.inertia[1];
    const double a0 = m + dt * p.c[0] + th * dt * dt * k[0];
    const double a1 = ib + dt * p.c[4] + th * dt * dt * k[4];
    const double v0 = vel[0];
    const double w0 = angVel[1];
    const double s0 = v0 - r * w0;
    const double m00 = a0 + dt * c;
    const double m01 = -dt * c * r;
    const double m11 = a1 + dt * c * r * r;
    const std::array<double, 2> b{m * v0 + dt * (loads.force[0] - k[0] * disp[0]) + dt * c * s0,
                                  ib * w0 + dt * (loads.moment[1] - k[4] * rot[1]) - dt * c * r * s0};
    const std::array<double, 2> e{dt * c * r, -ib - dt * c * r * r};
    const double det = m00 * m11 - m01 * m01;
    const auto solve = [&](const std::array<double, 2>& v) -> std::array<double, 2> {
        return {(m11 * v[0] - m01 * v[1]) / det, (m00 * v[1] - m01 * v[0]) / det};
    };
    const std::array<double, 2> y = solve(b);
    const std::array<double, 2> z = solve(e);
    const double lever = p.c[4] + dt * k[4];
    return {omega, {y[0], z[0]}, {y[1], z[1]}, {k[4] * rot[1] + lever * y[1], lever * z[1]}};
}

void Belt::finishLongitudinal(const LongitudinalLink& link, double omega, double dt) {
    const double d = std::isfinite(omega - link.omega) ? omega - link.omega : 0.0;
    vel[0] = link.vel[0] + link.vel[1] * d;
    angVel[1] = link.angVel[0] + link.angVel[1] * d;
    disp[0] += dt * vel[0];
    rot[1] += dt * angVel[1];
}

double Belt::energy(const BeltParams& p, const std::array<double, 6>& k) const {
    const std::array<double, 6> m = p.masses();
    double e = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        e += 0.5 * m[i] * vel[i] * vel[i] + 0.5 * k[i] * disp[i] * disp[i];
        e += 0.5 * m[3 + i] * angVel[i] * angVel[i] + 0.5 * k[3 + i] * rot[i] * rot[i];
    }
    return e;
}

} // namespace lcd::v4
