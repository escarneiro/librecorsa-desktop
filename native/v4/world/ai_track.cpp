#include "v4/world/ai_track.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"
#include "v4/world/session.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace lcd::v4 {

namespace {

/// How far short of a barrier standing in the road the road ends (m)
constexpr double kBarrierRoomM = 0.2;
/// The height over the road a car would hit a barrier at (m)
constexpr double kBumperM = 0.3;
/// A cut is eased in and out over this much lap either way (m)
constexpr double kCutEaseM = 20.0;

/// `Math.round` as spline.rs has it: halves up
double halfUp(double x) {
    return std::floor(x + 0.5);
}

std::size_t index(double f, std::size_t n) {
    return std::isfinite(f) ? std::min(static_cast<std::size_t>(f), n - 1) : 0;
}

/// `smoothCircular`: a box of ±`half` points round the loop
std::vector<double> smoothCircular(const std::vector<double>& a, std::size_t half) {
    const std::size_t n = a.size();
    const auto w = static_cast<double>(2 * half + 1);
    std::vector<double> out(n);
    for (std::size_t i = 0; i < n; i++) {
        double sum = 0.0;
        for (std::size_t k = 0; k <= 2 * half; k++)
            sum += a[(i + n + k - half) % n];
        out[i] = sum / w;
    }
    return out;
}

/// `v` round the loop, eased: its running maximum over ±`reach` points, averaged under a raised cosine as
/// wide
std::vector<double> easedOver(const std::vector<double>& v, std::size_t reach) {
    const std::size_t n = v.size();
    if (reach == 0 || 4 * reach >= n || std::all_of(v.begin(), v.end(), [](double x) { return x == 0.0; }))
        return v;
    std::vector<double> peak(n);
    for (std::size_t i = 0; i < n; i++) {
        double m = 0.0;
        for (std::size_t k = 0; k <= 2 * reach; k++)
            m = js::max(m, v[(i + n + k - reach) % n]);
        peak[i] = m;
    }
    std::vector<double> weight(2 * reach + 1);
    const auto r = static_cast<double>(reach);
    for (std::size_t k = 0; k <= 2 * reach; k++)
        weight[k] = 1.0 + exact::cos(std::numbers::pi * (static_cast<double>(k) - r) / (r + 1.0));
    double sum = 0.0;
    for (const double w : weight)
        sum += w;
    std::vector<double> out(n);
    for (std::size_t i = 0; i < n; i++) {
        double s = 0.0;
        for (std::size_t k = 0; k <= 2 * reach; k++)
            s += weight[k] * peak[(i + n + k - reach) % n];
        out[i] = s / sum;
    }
    return out;
}

/// `Math.sign(x) || 1`
double signOrOne(double x) {
    return x < 0.0 ? -1.0 : 1.0;
}

} // namespace

std::size_t gridIndex(double s, double ds, std::size_t n) {
    const auto nf = static_cast<double>(n);
    double k = std::fmod(halfUp(s / ds), nf);
    k = std::fmod(k + nf, nf);
    return std::isfinite(k) ? std::min(static_cast<std::size_t>(k), n - 1) : 0;
}

double sampleGrid(const std::vector<double>& arr, double s, double ds) {
    const std::size_t n = arr.size();
    const auto nf = static_cast<double>(n);
    const double k = s / ds;
    const double f = std::floor(k);
    const double t = k - f;
    const std::size_t i0 = index(std::fmod(std::fmod(f, nf) + nf, nf), n);
    const std::size_t i1 = (i0 + 1) % n;
    const double a = arr[i0];
    const double b = arr[i1];
    if (t == 0.0 || a == b)
        return a;
    if (!std::isfinite(a) || !std::isfinite(b))
        return std::isfinite(a) ? a : b;
    return a + (b - a) * t;
}

AiTrack AiTrack::fromTrackDataJson(const std::string& json) {
    using Json = nlohmann::json;
    Json v;
    try {
        v = Json::parse(json);
    } catch (const Json::parse_error& e) {
        throw std::runtime_error(std::string("track data: ") + e.what());
    }
    const auto number = [](const Json& x) -> std::optional<double> {
        if (!x.is_number() || !std::isfinite(x.get<double>()))
            return std::nullopt;
        return x.get<double>();
    };
    const Json* meta = v.is_object() && v.contains("metadata") ? &v["metadata"] : nullptr;
    if (meta == nullptr || !meta->is_object() || !meta->contains("lengthMeters") ||
        !(*meta)["lengthMeters"].is_number())
        throw std::runtime_error("track data: metadata.lengthMeters is not a number");
    const double lengthM = (*meta)["lengthMeters"].get<double>();
    if (!v.contains("samples") || !v["samples"].is_array())
        throw std::runtime_error("track data: samples is not a list");
    const Json& list = v["samples"];
    std::vector<CenterlineSample> samples;
    samples.reserve(list.size());
    for (std::size_t i = 0; i < list.size(); i++) {
        const Json& s = list[i];
        const auto bad = [&] {
            return std::runtime_error("track data: sample " + std::to_string(i) +
                                      " is not {p: [x, y, z], w, b?, kL?, kR?}");
        };
        if (!s.is_object() || !s.contains("p") || !s["p"].is_array() || s["p"].size() != 3)
            throw bad();
        const Json& p = s["p"];
        const auto px = number(p[0]);
        const auto py = number(p[1]);
        const auto pz = number(p[2]);
        if (!px || !py || !pz || !s.contains("w"))
            throw bad();
        const auto w = number(s["w"]);
        if (!w)
            throw bad();
        double bank = 0.0;
        if (s.contains("b")) {
            const auto b = number(s["b"]);
            if (!b)
                throw bad();
            bank = *b;
        }
        const auto kerb = [&](const char* k) {
            return s.contains(k) && s[k].is_number_unsigned() && s[k].get<std::uint64_t>() == 1;
        };
        samples.push_back({*px, *py, *pz, *w, bank, kerb("kL"), kerb("kR")});
    }
    std::optional<AiTrack> t = fromCenterline(samples, lengthM);
    if (!t)
        throw std::runtime_error("track data: fewer than 4 samples, or a length that is not > 0");
    return std::move(*t);
}

std::optional<AiTrack> AiTrack::fromCenterline(const std::vector<CenterlineSample>& samples, double lengthM) {
    const std::size_t m = samples.size();
    if (m < 4 || !std::isfinite(lengthM) || lengthM <= 0.0)
        return std::nullopt;
    AiTrack t;
    const auto n = static_cast<std::size_t>(js::max(16.0, halfUp(lengthM / kAiTrackDs)));
    const double ds = lengthM / static_cast<double>(n);
    const double h = lengthM / static_cast<double>(m);
    t.lengthM = lengthM;
    t.ds = ds;
    t.n = n;
    t.x.assign(n, 0.0);
    t.y.assign(n, 0.0);
    t.z.assign(n, 0.0);
    t.width.assign(n, 0.0);
    t.bank.assign(n, 0.0);
    t.kerbL.assign(n, 0);
    t.kerbR.assign(n, 0);
    for (std::size_t i = 0; i < n; i++) {
        const double k = (static_cast<double>(i) * ds) / h;
        const double f = std::floor(k);
        const double u = k - f;
        const std::size_t i0 = static_cast<std::size_t>(f) % m;
        const std::size_t i1 = (i0 + 1) % m;
        const CenterlineSample& a = samples[i0];
        const CenterlineSample& b = samples[i1];
        const auto lerp = [u](double p, double q) { return p + (q - p) * u; };
        t.x[i] = lerp(a.x, b.x);
        t.y[i] = lerp(a.y, b.y);
        t.z[i] = lerp(a.z, b.z);
        t.width[i] = lerp(a.width, b.width);
        t.bank[i] = lerp(a.bankRad, b.bankRad);
        const CenterlineSample& near = u < 0.5 ? a : b;
        t.kerbL[i] = near.kerbL ? 1 : 0;
        t.kerbR[i] = near.kerbR ? 1 : 0;
    }
    // Tangents and heading from the positions over ±2 points; right is the tangent turned a quarter clockwise
    t.tx.assign(n, 0.0);
    t.tz.assign(n, 0.0);
    t.rx.assign(n, 0.0);
    t.rz.assign(n, 0.0);
    std::vector<double> heading(n, 0.0);
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = (i + n - 2) % n;
        const std::size_t b = (i + 2) % n;
        const double dx = t.x[b] - t.x[a];
        const double dz = t.z[b] - t.z[a];
        double l = jsHypot(dx, dz);
        l = l > 0.0 ? l : 1.0;
        t.tx[i] = dx / l;
        t.tz[i] = dz / l;
        t.rx[i] = -t.tz[i];
        t.rz[i] = t.tx[i];
        heading[i] = exact::atan2(dx, dz);
    }
    // Curvature: heading change a metre over ±3 points, + right
    std::vector<double> kRaw(n, 0.0);
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = (i + n - 3) % n;
        const std::size_t b = (i + 3) % n;
        double d = heading[b] - heading[a];
        d = exact::atan2(exact::sin(d), exact::cos(d));
        const double towardRight =
            signOrOne(t.tx[b] * t.rx[i] + t.tz[b] * t.rz[i] - (t.tx[a] * t.rx[i] + t.tz[a] * t.rz[i]));
        kRaw[i] = (std::fabs(d) / (6.0 * ds)) * towardRight;
    }
    t.kappa = smoothCircular(kRaw, 2);
    // Slope and vertical curvature from the heights, smoothed (the scans carry centimetres of noise)
    const std::vector<double> ys = smoothCircular(smoothCircular(t.y, 3), 3);
    t.slope.assign(n, 0.0);
    std::vector<double> vcurvRaw(n, 0.0);
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = (i + n - 1) % n;
        const std::size_t b = (i + 1) % n;
        t.slope[i] = exact::atan((ys[b] - ys[a]) / (2.0 * ds));
        const std::size_t a5 = (i + n - 5) % n;
        const std::size_t b5 = (i + 5) % n;
        vcurvRaw[i] = (ys[b5] - 2.0 * ys[i] + ys[a5]) / (25.0 * ds * ds);
    }
    t.vcurv = smoothCircular(vcurvRaw, 3);
    t.cutL.assign(n, 0.0);
    t.cutR.assign(n, 0.0);
    return t;
}

void AiTrack::keepOffBarriers(const WallQuery* walls) {
    std::vector<double> l(n, 0.0);
    std::vector<double> r(n, 0.0);
    if (walls != nullptr) {
        std::vector<int> ids(1024, 0);
        const std::span<const float> segs = walls->segments();
        for (std::size_t i = 0; i < n; i++) {
            const double half = 0.5 * width[i];
            const std::size_t count = walls->near(x[i], z[i], half + ds, ids);
            for (std::size_t j = 0; j < count; j++) {
                const std::size_t o = static_cast<std::size_t>(ids[j]) * kWallSegmentStride;
                const auto w = [&](std::size_t k) { return static_cast<double>(segs[o + k]); };
                if (w(4) > y[i] + kBumperM || w(5) < y[i] + kBumperM)
                    continue;
                const auto ends = across(i, w(0), w(1), w(2), w(3));
                if (!ends)
                    continue;
                const auto [a, b] = *ends;
                if (a > 0.0 && b > 0.0)
                    r[i] = js::max(r[i], half - js::min(a, b) + kBarrierRoomM);
                else if (a < 0.0 && b < 0.0)
                    l[i] = js::max(l[i], half + js::max(a, b) + kBarrierRoomM);
            }
        }
    }
    const auto ease = static_cast<std::size_t>(halfUp(kCutEaseM / ds));
    cutL = easedOver(l, ease);
    cutR = easedOver(r, ease);
}

std::optional<std::pair<double, double>> AiTrack::across(std::size_t i, double px, double pz, double qx,
                                                         double qz) const {
    const auto to = [&](double px_, double pz_) {
        const double dx = px_ - x[i];
        const double dz = pz_ - z[i];
        return std::pair{dx * tx[i] + dz * tz[i], dx * rx[i] + dz * rz[i]};
    };
    const auto [sp, np] = to(px, pz);
    const auto [sq, nq] = to(qx, qz);
    const double reach = 0.5 * ds + 0.05;
    if (js::max(sp, sq) < -reach || js::min(sp, sq) > reach)
        return std::nullopt;
    if (sp == sq)
        return std::pair{np, nq};
    const auto at = [&](double s) {
        return np + (nq - np) * (aiClamp(s, js::min(sp, sq), js::max(sp, sq)) - sp) / (sq - sp);
    };
    return std::pair{at(-reach), at(reach)};
}

double AiTrack::wrap(double s) const {
    const double w = std::fmod(s, lengthM);
    return w < 0.0 ? w + lengthM : w;
}

double AiTrack::deltaS(double from, double to) const {
    const double d = wrap(to - from);
    return d > 0.5 * lengthM ? d - lengthM : d;
}

Vec3 AiTrack::worldPos(double s, double lateralM) const {
    const double px = sampleGrid(x, s, ds) + sampleGrid(rx, s, ds) * lateralM;
    const double pz = sampleGrid(z, s, ds) + sampleGrid(rz, s, ds) * lateralM;
    const double py = sampleGrid(y, s, ds) - lateralM * exact::sin(sampleGrid(bank, s, ds));
    return {px, py, pz};
}

double AiTrack::headingRad(double s) const {
    return exact::atan2(sampleGrid(tx, s, ds), sampleGrid(tz, s, ds));
}

double AiTrack::dist2(std::size_t i, double px, double pz) const {
    const double dx = px - x[i];
    const double dz = pz - z[i];
    return dx * dx + dz * dz;
}

TrackProjection AiTrack::project(double px, double pz, std::optional<double> hintS) const {
    constexpr std::size_t kWindow = 30;
    // A point that isn't finite (a car whose state blew up) is the track's own point at its hint, else the
    // start
    if (!(std::isfinite(px) && std::isfinite(pz))) {
        const std::size_t i = hintS && std::isfinite(*hintS) ? gridIndex(*hintS, ds, n) : 0;
        return project(x[i], z[i], std::nullopt);
    }
    constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();
    std::size_t best = kNone;
    double bestD2 = std::numeric_limits<double>::infinity();
    if (hintS && std::isfinite(*hintS)) {
        const std::size_t c = gridIndex(*hintS, ds, n);
        for (std::size_t k = 0; k <= 2 * kWindow; k++) {
            const std::size_t i = (c + n + k - kWindow) % n;
            const double d2 = dist2(i, px, pz);
            if (d2 < bestD2) {
                bestD2 = d2;
                best = i;
            }
        }
        const bool edge = best == (c + n - kWindow) % n || best == (c + kWindow) % n;
        const double far = width[best] + 20.0;
        if (edge || bestD2 > far * far) {
            best = kNone;
            bestD2 = std::numeric_limits<double>::infinity();
        }
    }
    if (best == kNone) {
        for (std::size_t i = 0; i < n; i++) {
            const double d2 = dist2(i, px, pz);
            if (d2 < bestD2) {
                bestD2 = d2;
                best = i;
            }
        }
    }
    // Onto the nearer segment: (best - 1, best) or (best, best + 1)
    const auto seg = [&](std::size_t a, std::size_t b) {
        const double ax = x[a];
        const double az = z[a];
        const double ex = x[b] - ax;
        const double ez = z[b] - az;
        const double l2 = ex * ex + ez * ez;
        const double u = l2 > 0.0 ? aiClamp(((px - ax) * ex + (pz - az) * ez) / l2, 0.0, 1.0) : 0.0;
        const double qx = ax + ex * u - px;
        const double qz = az + ez * u - pz;
        return std::pair{u, qx * qx + qz * qz};
    };
    const std::size_t prev = (best + n - 1) % n;
    const std::size_t next = (best + 1) % n;
    const auto [uNext, dNext] = seg(best, next);
    const auto [uPrev, dPrev] = seg(prev, best);
    const double k =
        dNext <= dPrev ? static_cast<double>(best) + uNext : static_cast<double>(best) - 1.0 + uPrev;
    const double s = wrap(k * ds);
    const double cx = sampleGrid(x, s, ds);
    const double cz = sampleGrid(z, s, ds);
    TrackProjection p;
    p.s = s;
    p.rx = sampleGrid(rx, s, ds);
    p.rz = sampleGrid(rz, s, ds);
    p.lateralM = (px - cx) * p.rx + (pz - cz) * p.rz;
    p.tx = sampleGrid(tx, s, ds);
    p.tz = sampleGrid(tz, s, ds);
    p.width = sampleGrid(width, s, ds);
    p.bank = sampleGrid(bank, s, ds);
    p.kappa = sampleGrid(kappa, s, ds);
    p.slope = sampleGrid(slope, s, ds);
    return p;
}

double circuitAirDensity(double elevationM) {
    return 1.225 * exact::pow(1.0 - 2.25577e-5 * elevationM, 4.25588);
}

double circuitAirDensityAt(double elevationM, double ambientC) {
    return circuitAirDensity(elevationM) * ((kReferenceAmbientC + 273.15) / (ambientC + 273.15));
}

std::vector<double> resamplePeriodic(const std::vector<double>& values, const AiTrack& track) {
    const std::size_t m = values.size();
    if (m == 0)
        return std::vector<double>(track.n, 0.0);
    const double h = track.lengthM / static_cast<double>(m);
    std::vector<double> out(track.n);
    for (std::size_t i = 0; i < track.n; i++) {
        const double k = (static_cast<double>(i) * track.ds) / h;
        const double f = std::floor(k);
        const double t = k - f;
        const std::size_t i0 = static_cast<std::size_t>(f) % m;
        const std::size_t i1 = (i0 + 1) % m;
        out[i] = values[i0] + (values[i1] - values[i0]) * t;
    }
    return out;
}

} // namespace lcd::v4
