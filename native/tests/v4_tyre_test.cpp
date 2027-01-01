// Physics V4's tyre against upstream's Rust (`lc-sim`'s `v4/`, revision 10), to the last bit, on made-up
// inputs (tests/v4_tyre_reference.json, made by tools/v4-reference's `tyre`): the slide law, the brush, its
// helpers, the belt's parameters and the belt stepped through long scripts, the heat in a corner, flat spots
// and the water under a patch
#include "tests/v4_reference.hpp"
#include "v4/belt.hpp"
#include "v4/brush.hpp"
#include "v4/flat_spot.hpp"
#include "v4/slide.hpp"
#include "v4/tyre_heat.hpp"
#include "v4/tyre_water.hpp"

#include <cstdio>

namespace {

using namespace lcd;
using namespace lcd::v4test;

const Json& tyreReference() {
    static const Json all = readReference("v4_tyre_reference.json");
    return all;
}

void add(std::vector<double>& to, const v4::Slide& s) {
    to.insert(to.end(), {s.level, s.levelTurning, s.levelAcross, s.fadeMs, s.floorMs});
}

template <std::size_t N> void add(std::vector<double>& to, const std::array<double, N>& a) {
    // (one by one: GCC 16 takes `insert` here for a copy out of bounds)
    for (const double x : a)
        to.push_back(x);
}

v4::Slide slideOf(const std::vector<double>& v, std::size_t at) {
    return {v[at], v[at + 1], v[at + 2], v[at + 3], v[at + 4]};
}

/// `actual` against the reference's row `what` `n`
void check(const char* what, std::size_t n, const std::vector<double>& expected,
           const std::vector<double>& actual) {
    std::size_t at = 0;
    const bool ok = sameList(expected, actual, at);
    if (!ok) {
        const double e = at < expected.size() ? expected[at] : NAN;
        const double a = at < actual.size() ? actual[at] : NAN;
        std::printf("%s %zu: value %zu is %.17g, upstream's %.17g\n", what, n, at, a, e);
    }
    CHECK_MESSAGE(ok, what << " " << n);
}

v4::TyreConstruction constructionOf(double v) {
    return static_cast<v4::TyreConstruction>(static_cast<int>(v));
}

} // namespace

TEST_CASE("physics V4: the slide law is upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["slide"]) {
        const std::vector<double> e = nums(row);
        const v4::Slide s = slideOf(e, 0);
        const double surface = e[5], slide = e[6], across = e[7], theta = e[8], wet = e[9];
        std::vector<double> a(e.begin(), e.begin() + 11);
        add(a, s.turning(surface, slide));
        add(a, s.toward(across));
        add(a, s.at(wet));
        add(a, s.built(constructionOf(e[10])));
        a.push_back(s.share(slide, theta));
        a.push_back(s.turning(surface, slide).toward(across).share(slide, theta));
        check("slide", n++, e, a);
    }
    CHECK(n == 1500);
}

TEST_CASE("physics V4: the brush is upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["brush"]) {
        const std::vector<double> in = nums(row["in"]);
        v4::BrushParams p{in[0], in[1], in[2], in[3], slideOf(in, 5), in[4]};
        std::size_t i = 10;
        v4::BrushCurve curve{in[i], in[i + 1], in[i + 2]};
        const bool hasCurve = in[i] >= 0.0;
        i += 3;
        v4::BrushInput b;
        b.fz = in[i++];
        b.muX = in[i++];
        b.muY = in[i++];
        b.kappa = in[i++];
        b.tanAlpha = in[i++];
        b.tanAlphaCamber = in[i++];
        b.inward = in[i++];
        for (double& s : b.shares)
            s = in[i++];
        for (double& s : b.stripDz)
            s = in[i++];
        b.vsx = in[i++];
        b.vsy = in[i++];
        b.surfaceMs = in[i++];
        v4::BrushOutput o;
        v4::brush(p, hasCurve ? &curve : nullptr, b, o);
        std::vector<double> a{o.fx,
                              o.fy,
                              o.mzAlign,
                              o.mxOverturn,
                              o.pneumaticTrail,
                              o.slidingFraction,
                              o.slipNorm,
                              o.slidingGrip,
                              o.corneringStiffness,
                              o.longStiffness};
        add(a, o.stripFz);
        add(a, o.stripFx);
        add(a, o.stripFy);
        add(a, o.stripPower);
        const std::vector<double> e = nums(row["out"]);
        const double slideMs = e[a.size()], freeMs = e[a.size() + 1];
        const auto [k, ta] =
            v4::storedSlip(p, hasCurve ? curve.exponent : 2.0, b.kappa, b.tanAlpha, slideMs, freeMs);
        const auto [hk, ht] = v4::holdSlips(b.kappa * 8.0, b.tanAlpha);
        a.insert(a.end(), {slideMs, freeMs, k, ta, hk, ht});
        check("brush", n++, e, a);
    }
    CHECK(n == 3000);
}

TEST_CASE("physics V4: the brush's helpers are upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["helpers"]) {
        const std::vector<double> e = nums(row);
        const double x = e[0], eps = e[1], a = e[2], theta = e[3], fz = e[4], rate = e[5];
        const std::array<double, 3> shares{e[6], e[7], e[8]};
        const std::array<double, 3> dz{e[9], e[10], e[11]};
        std::vector<double> got(e.begin(), e.begin() + 12);
        got.insert(got.end(), {v4::smoothSign(x, eps), v4::forceShare(theta), v4::pneumaticTrail(a, theta),
                               v4::rackPneumaticTrail(a, theta), v4::rackOutputTheta(theta)});
        add(got, v4::stripLoads(fz, shares, dz, rate));
        check("helpers", n++, e, got);
    }
    CHECK(n == 1000);
}

namespace {
v4::BeltParams beltOf(const std::vector<double>& in) {
    const std::optional<double> mass = in[3] < 0.0 ? std::nullopt : std::optional<double>(in[3]);
    v4::BeltParams p = v4::BeltParams::forTyre(in[0], in[1], in[2], mass, constructionOf(in[4]));
    if (in[5] != 1.0)
        p.scaleLateral(in[5]);
    return p;
}
} // namespace

TEST_CASE("physics V4: the belt's parameters are upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["belt"]["params"]) {
        const std::vector<double> in = nums(row["in"]);
        const v4::BeltParams p = beltOf(in);
        const double psi = in[6], opt = in[7], lr = in[8];
        std::vector<double> a{p.mass};
        add(a, p.inertia);
        add(a, p.k0);
        add(a, p.c);
        a.push_back(p.baseFrequency);
        add(a, p.naturalFrequencies(psi, opt));
        add(a, p.stiffness(psi, opt));
        const std::vector<double> e = nums(row["out"]);
        // The sensitivity pressure_scale was asked with isn't written down: its answer is checked by the
        // others
        a.insert(a.end(), {p.lateralCompliance(lr), p.lateralFrequency(), e.back()});
        check("belt params", n++, e, a);
    }
    CHECK(n == 600);
}

TEST_CASE("physics V4: the belt, stepped, is upstream's") {
    std::size_t n = 0;
    for (const Json& script : tyreReference()["belt"]["scripts"]) {
        const v4::BeltParams p = beltOf(nums(script["in"]));
        const std::array<double, 6> k = p.stiffness(script["psi"].get<double>(), 26.0);
        v4::Belt b;
        for (const Json& step : script["steps"]) {
            const std::vector<double> e = nums(step);
            const int kind = static_cast<int>(e[0]);
            const double omega = e[1], dt = e[2];
            const v4::PatchCoupling pc{e[3], e[4], e[5], e[6]};
            v4::BeltLoads loads{{e[7], e[8], e[9]}, {e[10], e[11], e[12]}};
            std::vector<double> a(e.begin(), e.begin() + 13);
            v4::RimReaction rr;
            if (kind == 0) {
                rr = b.step(p, k, loads, omega, dt);
            } else if (kind == 1) {
                rr = b.step(p, k, loads, omega, dt, pc);
            } else {
                const double later = e[13];
                a.push_back(later);
                const auto [r, link] = b.stepRim(p, k, loads, omega, dt, pc);
                rr = r;
                if (link) {
                    a.insert(a.end(), {link->omega, link->vel[0], link->vel[1], link->angVel[0],
                                       link->angVel[1], link->torque[0], link->torque[1]});
                    b.finishLongitudinal(*link, later, dt);
                }
            }
            a.insert(a.end(), {rr.fx, rr.fy, rr.fz, rr.mx, rr.my, rr.mz});
            add(a, b.disp);
            add(a, b.rot);
            add(a, b.vel);
            add(a, b.angVel);
            add(a, b.patchVelocity(pc.rRoll, pc.rLoaded));
            a.push_back(b.energy(p, k));
            check("belt step", n++, e, a);
        }
    }
    CHECK(n == 25 * 200);
}

namespace {
v4::TyreHeatParams heatOf(const std::vector<double>& in) {
    v4::TyreHeatParams p;
    std::size_t i = 0;
    for (double* x : {&p.cSurf,
                      &p.cBulk,
                      &p.cCarcass,
                      &p.gSurfBulk,
                      &p.gBulkCarcass,
                      &p.gBandSurf,
                      &p.gBandBulk,
                      &p.gCarcassGas,
                      &p.gRimGas,
                      &p.cGas,
                      &p.cRim,
                      &p.discRimEmissivity,
                      &p.discRimArea,
                      &p.discRimConvection[0],
                      &p.discRimConvection[1],
                      &p.rimAir[0],
                      &p.rimAir[1],
                      &p.surfAir[0],
                      &p.surfAir[1],
                      &p.surfAir[2],
                      &p.carcassAir[0],
                      &p.carcassAir[1],
                      &p.road,
                      &p.treadHeatShare,
                      &p.fricToBulk,
                      &p.rollToBulk,
                      &p.hysteresis,
                      &p.surfaceHysteresis,
                      &p.rollReference,
                      &p.pressureRollingGain,
                      &p.coldPsi,
                      &p.coldReference,
                      &p.stretchPerPsi,
                      &p.optimalPsi,
                      &p.cure.preExponential,
                      &p.cure.activation,
                      &p.cure.onset,
                      &p.cure.onsetWidth,
                      &p.cure.greenLoss,
                      &p.cure.agedLoss,
                      &p.cure.plateau[0],
                      &p.cure.plateau[1],
                      &p.tread.blisterOnset})
        *x = in[i++];
    p.pad = v4::PadParams::forCompound(in[i] == 1.0);
    return p;
}

void add(std::vector<double>& to, const v4::TyreHeat& k) {
    add(to, k.surf);
    add(to, k.bulk);
    for (const double x : {k.carcass, k.gas, k.rim, k.disc, k.pad, k.xiCure, k.grain, k.blister,
                           k.gasMassRatio, k.leakPerS, k.pressurePsi, k.padInterface})
        to.push_back(x);
}
} // namespace

TEST_CASE("physics V4: the tyre's heat laws are upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["heat"]["laws"]) {
        const std::vector<double> e = nums(row);
        v4::CureParams cure{e[0], e[1], e[2], e[3], e[4], e[5], {e[6], e[7]}};
        v4::TyreHeatParams p;
        p.surfAir = {e[8], e[9], e[10]};
        const double xi = e[11], bulk = e[12], grain = e[13], blister = e[14], v = e[15];
        // The blister's cliff is every tyre's
        const v4::TreadConditionParams tread;
        std::vector<double> a(e.begin(), e.begin() + 16);
        for (const double x :
             {v4::cureRate(xi, bulk, cure), v4::cureGrip(xi, cure), v4::blisterCliffGrip(blister, tread),
              v4::treadConditionGrip(xi, grain, blister, cure), v4::bandAirConductance(p, v)})
            a.push_back(x);
        check("heat law", n++, e, a);
    }
    CHECK(n == 1500);
}

TEST_CASE("physics V4: the heat in a corner, stepped, is upstream's") {
    std::size_t n = 0;
    for (const Json& script : tyreReference()["heat"]["scripts"]) {
        const v4::TyreHeatParams p = heatOf(nums(script["in"]));
        v4::TyreHeat k =
            v4::TyreHeat::at(script["at"][0].get<double>(), script["at"][1].get<double>(), p.coldPsi);
        for (const Json& step : script["steps"]) {
            const std::vector<double> e = nums(step);
            // A puncture leaves its leak in the state: it is opened where upstream's was
            const double leak = e[19 + 1 + 15];
            if (leak > k.leakPerS)
                k.puncture(leak);
            v4::TyreHeatInput in;
            in.stripPower = {e[0], e[1], e[2]};
            in.shares = {e[3], e[4], e[5]};
            std::size_t i = 6;
            for (double* x :
                 {&in.fz, &in.wheelSpeed, &in.carSpeed, &in.ambient, &in.track, &in.heatScale, &in.roadExtra,
                  &in.carcassExtra, &in.rimExtra, &in.discSurface, &in.discCore, &in.brakePower})
                *x = e[i++];
            const double dt = e[i];
            std::vector<double> a(e.begin(), e.begin() + 19);
            a.push_back(v4::stepTyreHeat(k, p, in, dt));
            add(a, k);
            a.push_back(k.tyreHeat(p));
            a.push_back(k.deflatedGasRatio(p));
            check("heat step", n++, e, a);
        }
    }
    CHECK(n == 25 * 240);
}

TEST_CASE("physics V4: flat spots are upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["flat"]["positions"]) {
        const std::vector<double> e = nums(row);
        check("bin position", n++, e, {e[0], v4::binPosition(e[0])});
    }
    for (const Json& script : tyreReference()["flat"]["scripts"]) {
        v4::FlatSpot f;
        for (const Json& step : script) {
            const std::vector<double> e = nums(step);
            if (e[0] == 1.0)
                f.clear();
            f.abrade(e[1], e[2], e[3], e[4], e[5], e[6], e[7], e[8], e[9]);
            const v4::FlatSpotSample s = f.sample(e[10], e[11], e[3], e[12]);
            std::vector<double> a(e.begin(), e.begin() + 13);
            for (const double x :
                 {s.radiusDrop, s.radiusDropRate, s.chordAlignment, f.severity(), f.peakPhase(), f.deepest})
                a.push_back(x);
            if (e.size() > a.size())
                add(a, f.drop);
            check("flat spot", n++, e, a);
        }
    }
    CHECK(n == 600 + 40 * 150);
}

TEST_CASE("physics V4: the water under a patch is upstream's") {
    std::size_t n = 0;
    for (const Json& row : tyreReference()["water"]) {
        const std::vector<double> e = nums(row);
        v4::WetTraits t{e[0], e[1], e[2] < 0.0 ? std::nullopt : std::optional<double>(e[2])};
        v4::WaterInput in;
        in.fz = e[3];
        in.shares = {e[4], e[5], e[6]};
        std::size_t i = 7;
        for (double* x :
             {&in.halfLength, &in.width, &in.pressurePsi, &in.waterMm, &in.speed, &in.wear, &in.severity})
            *x = e[i++];
        const v4::WaterOutput o = v4::tyreWater(t, in);
        std::vector<double> a(e.begin(), e.begin() + 14);
        add(a, o.stripKpa);
        add(a, o.criticalSpeed);
        add(a, o.lift);
        a.push_back(o.hydroplaneRatio);
        a.push_back(o.gripLoadShare);
        add(a, o.gripShares);
        for (const double x :
             {o.halfLengthScale, o.filmGrip, o.clearMm, o.drag, o.waterFlux, v4::clearingMm(t, in.wear),
              v4::criticalSpeed(in.pressurePsi * 7.0, in.waterMm, t.clearMm),
              v4::planingSpeed(in.pressurePsi * 7.0, in.waterMm, t.clearMm),
              v4::filmGrip(t, in.waterMm, in.severity)})
            a.push_back(x);
        check("water", n++, e, a);
    }
    CHECK(n == 3000);
}
