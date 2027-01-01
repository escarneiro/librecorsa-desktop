// A tool, not a check: the autopilot drives a circuit of one's own as the program loads it (the model's
// ground and walls, pit road included), and says where it slows, stops or meets a wall. Does nothing unless
// given a circuit.
//
//   LCD_DRIVE_CIRCUIT=<package>/<layout>/track_data.json lcd_content_tests -tc="drive probe"
//
// LCD_DRIVE_SECONDS (default 120) how long; LCD_DRIVE_EVERY (default 2) seconds between lines; LCD_DRIVE_CAR
// a car's model (.glb), else the Scirocco. The other cases, with the same LCD_DRIVE_CIRCUIT:
//   "drive probe: walls by the road"  every wall face within LCD_DRIVE_MARGIN m of the road's edges, the
//   model's or
//                                     the pit road's
//   "drive probe: walls on the road"  faces standing over road or kerb more than LCD_DRIVE_INSIDE m inside
//   the edge "drive probe: dump"               LCD_DRIVE_DUMP=<folder>: samples, wall faces and
//   (LCD_DRIVE_BOX=x0,z0,x1,z1) the
//                                     ground's layer on a 0.5 m grid, as CSV, for a picture
//   "drive probe: sweep"              LCD_SWEEP_FROM/LCD_SWEEP_TO (m): cars placed across the road and rolled
//   forward,
//                                     a row of marks per place (X: met a wall); with LCD_DRIVE_DUMP also
//                                     sweep.csv
//   "drive probe: standing on a kerb" LCD_KERB_S=<m>: how much a car left standing there still shakes
// Used to find walls an import put on the road (plan step 6.9).
#include "content/car_file.hpp"
#include "content/circuit_walls.hpp"
#include "content/model.hpp"
#include "content/pit_road.hpp"
#include "content/track_file.hpp"
#include "sim/drive_force.hpp"
#include "sim/driven_car.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <vector>

TEST_CASE("drive probe") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    if (!circuit)
        return;
    const double seconds = std::getenv("LCD_DRIVE_SECONDS") ? std::atof(std::getenv("LCD_DRIVE_SECONDS")) : 120;
    const double every = std::getenv("LCD_DRIVE_EVERY") ? std::atof(std::getenv("LCD_DRIVE_EVERY")) : 2;
    const lcd::Track track(lcd::loadTrack(circuit));
    REQUIRE(track.data().mesh.has_value());
    const lcd::CircuitColliders colliders = lcd::circuitColliders(
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url), track);
    REQUIRE(colliders.ground);
    std::printf("%zu wall faces, lap %.0f m\n", colliders.walls->faces().size(), track.length());
    // LCD_DRIVE_CAR: a car's model (.glb), else the Scirocco
    const char* model = std::getenv("LCD_DRIVE_CAR");
    lcd::DrivenCar car(model ? lcd::carOfModel(model).value() : lcd::ownCar("vw-scirocco-gtx"), track,
                       colliders.ground.get(), colliders.walls.get());
    car.toGrid();
    car.autopilotDrives = true;
    std::uint64_t impacts = 0;
    double next = 0;
    double slowFor = 0;
    for (double t = 0; t < seconds; t += 0.01) {
        car.drive(0.01, {});
        const lcd::CarPlace& p = car.place();
        const double kmh = p.forwards * 3.6;
        if (car.wallImpacts() != impacts) {
            impacts = car.wallImpacts();
            std::printf("t %.2f  WALL #%llu at s %.1f lateral %.2f  %.0f km/h  (%.2f, %.2f, %.2f)\n", t,
                        static_cast<unsigned long long>(impacts), p.s, p.lateral, kmh, p.position.x, p.position.y,
                        p.position.z);
            std::array<const lcd::WallFace*, 64> near{};
            const std::size_t n = colliders.walls->near({p.position.x, p.position.z}, 4, near);
            for (std::size_t i = 0; i < n; i++)
                std::printf("    face (%.2f, %.2f)-(%.2f, %.2f) from %.2f to %.2f\n", near[i]->ax, near[i]->az,
                            near[i]->bx, near[i]->bz, near[i]->low, near[i]->high);
        }
        slowFor = std::abs(kmh) < 5 && t > 5 ? slowFor + 0.01 : 0;
        if (t >= next) {
            next += every;
            lcd::GroundHit hit;
            const bool on = colliders.ground->at({p.position.x, p.position.z}, p.position.y + 1, hit);
            std::printf("t %.0f  s %.1f lateral %.2f  %.0f km/h  y %.2f  ground %s\n", t, p.s, p.lateral, kmh,
                        p.position.y, on ? std::string(colliders.ground->layerName(hit.layer)).c_str() : "none");
        }
        if (slowFor > 5) {
            std::printf("STOPPED at t %.1f, s %.1f lateral %.2f\n", t, p.s, p.lateral);
            break;
        }
    }
}

// Every wall face standing within LCD_DRIVE_MARGIN m (default 0.5) of the road's edges or on it, and whether it is the
// model's own (read as step 6.3 reads them) or added by the pit road
TEST_CASE("drive probe: walls by the road") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    if (!circuit)
        return;
    const double margin = std::getenv("LCD_DRIVE_MARGIN") ? std::atof(std::getenv("LCD_DRIVE_MARGIN")) : 0.5;
    const lcd::Track track(lcd::loadTrack(circuit));
    const lcd::Model model =
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url);
    const lcd::CircuitColliders colliders = lcd::circuitColliders(model, track);
    const lcd::Walls own = lcd::circuitWalls(model, track);
    const auto key = [](const lcd::WallFace& f) { return std::array<float, 4>{f.ax, f.az, f.bx, f.bz}; };
    std::set<std::array<float, 4>> owned;
    for (const lcd::WallFace& f : own.faces())
            owned.insert(key(f));
    std::size_t shown = 0;
    for (const lcd::WallFace& f : colliders.walls->faces()) {
        const lcd::Track::Projection p = track.project((f.ax + f.bx) / 2.0, (f.az + f.bz) / 2.0);
        const double past = std::abs(p.lateral) - p.sample.width / 2;
        if (past > margin || std::abs(p.sample.position.y - (f.low + f.high) / 2) > 6)
            continue;
        if (shown++ < 300)
            std::printf("s %7.1f lateral %6.2f (past the edge %5.2f)  %s face (%.2f, %.2f)-(%.2f, %.2f) from %.2f to %.2f\n",
                        p.s, p.lateral, past, owned.contains(key(f)) ? "model's" : "PIT    ", f.ax, f.az, f.bx, f.bz,
                        f.low, f.high);
    }
    std::printf("%zu faces within %.2f m of the road\n", shown, margin);
}

// LCD_DRIVE_DUMP=<folder>: the samples, every wall face and the ground's layer on a 0.5 m grid in LCD_DRIVE_BOX
// (x0,z0,x1,z1), as CSV files for a picture
TEST_CASE("drive probe: dump") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    const char* folder = std::getenv("LCD_DRIVE_DUMP");
    if (!circuit || !folder)
        return;
    const lcd::Track track(lcd::loadTrack(circuit));
    const lcd::Model model =
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url);
    const lcd::CircuitColliders colliders = lcd::circuitColliders(model, track);
    const std::filesystem::path out(folder);
    std::FILE* samples = std::fopen((out / "samples.csv").string().c_str(), "w");
    for (const lcd::TrackSample& q : track.samples())
        std::fprintf(samples, "%.3f,%.3f,%.3f,%.3f,%.5f,%.5f,%.3f\n", q.s, q.position.x, q.position.y, q.position.z,
                     q.binormal.x, q.binormal.z, q.width);
    std::fclose(samples);
    std::FILE* faces = std::fopen((out / "faces.csv").string().c_str(), "w");
    for (const lcd::WallFace& f : colliders.walls->faces())
        std::fprintf(faces, "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", f.ax, f.az, f.bx, f.bz, f.low, f.high);
    std::fclose(faces);
    if (const char* box = std::getenv("LCD_DRIVE_BOX")) {
        double x0, z0, x1, z1;
        REQUIRE(std::sscanf(box, "%lf,%lf,%lf,%lf", &x0, &z0, &x1, &z1) == 4);
        std::FILE* grid = std::fopen((out / "ground.csv").string().c_str(), "w");
        for (double z = z0; z <= z1; z += 0.5)
            for (double x = x0; x <= x1; x += 0.5) {
                lcd::GroundHit hit;
                if (colliders.ground->at({x, z}, 200, hit))
                    std::fprintf(grid, "%.2f,%.2f,%.3f,%s\n", x, z, hit.height,
                                 std::string(colliders.ground->layerName(hit.layer)).c_str());
            }
        std::fclose(grid);
    }
}

// Wall faces standing on the road: every 0.25 m along each face, ground that is road or kerb and the samples' road
// more than LCD_DRIVE_INSIDE m (default 0.3) inside its edge; runs along the lap are printed together
TEST_CASE("drive probe: walls on the road") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    if (!circuit)
        return;
    const double inside = std::getenv("LCD_DRIVE_INSIDE") ? std::atof(std::getenv("LCD_DRIVE_INSIDE")) : 0.3;
    const lcd::Track track(lcd::loadTrack(circuit));
    const lcd::Model model =
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url);
    const lcd::CircuitColliders colliders = lcd::circuitColliders(model, track);
    const lcd::Walls own = lcd::circuitWalls(model, track);
    std::set<std::array<float, 4>> owned;
    for (const lcd::WallFace& f : own.faces())
        owned.insert({f.ax, f.az, f.bx, f.bz});
    struct Hit {
        double s, lateral, past;
        std::string layer;
        bool pit;
    };
    std::vector<Hit> hits;
    for (const lcd::WallFace& f : colliders.walls->faces()) {
        const double len = std::hypot(f.bx - f.ax, f.bz - f.az);
        Hit worst{0, 0, 0, {}, false};
        for (double d = 0; d <= len; d += 0.25) {
            const double t = len > 0 ? d / len : 0;
            const double x = f.ax + (f.bx - f.ax) * t;
            const double z = f.az + (f.bz - f.az) * t;
            lcd::GroundHit hit;
            if (!colliders.ground->at({x, z}, f.high, hit) || hit.height < f.low || hit.height > f.high)
                continue;
            const std::string layer(colliders.ground->layerName(hit.layer));
            if (hit.surface != lcd::Surface::Road && hit.surface != lcd::Surface::Kerb)
                continue;
            const lcd::Track::Projection p = track.project(x, z);
            const double past = std::abs(p.lateral) - p.sample.width / 2;
            if (past < -inside && past < worst.past)
                worst = {p.s, p.lateral, past, layer, !owned.contains({f.ax, f.az, f.bx, f.bz})};
        }
        if (worst.past < 0)
            hits.push_back(worst);
    }
    std::ranges::sort(hits, {}, &Hit::s);
    for (std::size_t i = 0; i < hits.size();) {
        std::size_t j = i;
        double worst = 0;
        while (j < hits.size() && hits[j].s - hits[i].s < 30)
            worst = std::min(worst, hits[j++].past);
        std::printf("s %7.1f to %7.1f: %zu faces, up to %.2f m inside the road (%s, %s side)%s\n", hits[i].s,
                    hits[j - 1].s, j - i, -worst, hits[i].layer.c_str(), hits[i].lateral < 0 ? "left" : "right",
                    hits[i].pit ? " PIT ROAD" : "");
        i = j;
    }
    std::printf("%zu faces on the road\n", hits.size());
}

// Where a car meets a wall: placed every LCD_SWEEP_STEP m (default 2) from LCD_SWEEP_FROM to LCD_SWEEP_TO along the
// lap, every 0.5 m across the road and 2 m past its edges, at 8 m/s along the lap, then left to roll for a second
TEST_CASE("drive probe: sweep") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    if (!circuit || !std::getenv("LCD_SWEEP_FROM"))
        return;
    const double from = std::atof(std::getenv("LCD_SWEEP_FROM"));
    const double to = std::atof(std::getenv("LCD_SWEEP_TO"));
    const double step = std::getenv("LCD_SWEEP_STEP") ? std::atof(std::getenv("LCD_SWEEP_STEP")) : 2;
    const lcd::Track track(lcd::loadTrack(circuit));
    const lcd::CircuitColliders colliders = lcd::circuitColliders(
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url), track);
    lcd::DrivenCar car(lcd::ownCar("vw-scirocco-gtx"), track, colliders.ground.get(), colliders.walls.get());
    // LCD_DRIVE_DUMP: where each started and ended, and whether it met a wall (sweep.csv)
    std::FILE* sweep = std::getenv("LCD_DRIVE_DUMP")
                           ? std::fopen((std::filesystem::path(std::getenv("LCD_DRIVE_DUMP")) / "sweep.csv").string().c_str(), "w")
                           : nullptr;
    for (double s = from; s <= to; s += step) {
        std::string row;
        double width = 0;
        for (const lcd::TrackSample& q : track.samples())
            if (std::abs(q.s - s) < 3)
                width = q.width;
        for (double l = -(width / 2 + 2); l <= width / 2 + 2; l += 0.5) {
            car.toPlace(s, 8, l);
            const std::uint64_t before = car.wallImpacts();
            for (int i = 0; i < 100; i++)
                car.drive(0.01, {});
            row += car.wallImpacts() != before ? 'X' : (std::abs(l) > width / 2 ? ':' : '.');
            if (sweep) {
                car.toPlace(s, 8, l);
                const lcd::Vector3 at = car.place().position;
                for (int i = 0; i < 100; i++)
                    car.drive(0.01, {});
                std::fprintf(sweep, "%.2f,%.2f,%.2f,%.2f,%d\n", at.x, at.z, car.place().position.x,
                             car.place().position.z, car.wallImpacts() != before ? 1 : 0);
            }
        }
        std::printf("s %7.1f  width %5.2f  %s\n", s, width, row.c_str());
    }
    if (sweep)
        std::fclose(sweep);
}

// Cars left standing across the road at LCD_KERB_S (m), LCD_KERB_FROM to LCD_KERB_TO (m, left is positive):
// how much each still shakes after 4 s. LCD_KERB_TRACE=<lateral>: that one's wheels, step by step
TEST_CASE("drive probe: standing on a kerb") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    const char* at = std::getenv("LCD_KERB_S");
    if (!circuit || !at)
        return;
    const auto number = [](const char* name, double usual) {
        return std::getenv(name) ? std::atof(std::getenv(name)) : usual;
    };
    const lcd::Track track(lcd::loadTrack(circuit));
    const lcd::CircuitColliders colliders = lcd::circuitColliders(
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url),
        track);
    const char* model = std::getenv("LCD_DRIVE_CAR");
    const lcd::CarData data = model ? lcd::carOfModel(model).value() : lcd::ownCar("vw-scirocco-gtx");
    const auto stand = [&](double lateral, bool trace) {
        lcd::DrivenCar car(data, track, colliders.ground.get(), colliders.walls.get());
        car.toPlace(std::atof(at), number("LCD_KERB_SPEED", 0.0), lateral);
        // One that rolls along the road is measured at once: against its own mean over a tenth of a second
        if (number("LCD_KERB_SPEED", 0.0) > 0.0) {
            std::vector<double> heights;
            for (int i = 0; i < 500; i++) {
                car.drive(lcd::kVehicleStep, {});
                heights.push_back(car.vehicle().state().position.y);
            }
            double most = 0;
            for (std::size_t i = 25; i + 25 < heights.size(); i++) {
                double mean = 0;
                for (std::size_t k = i - 25; k <= i + 25; k++)
                    mean += heights[k] / 51.0;
                most = std::max(most, std::abs(heights[i] - mean));
            }
            std::printf("lateral %+.2f to %+.2f  body shakes %.2f mm\n", lateral, car.place().lateral,
                        most * 1e3);
            return;
        }
        for (double t = 0; t < 4.0; t += lcd::kVehicleStep)
            car.drive(lcd::kVehicleStep, {});
        double low = 1e9, high = -1e9, fast = 0;
        std::array<double, 4> least, most;
        least.fill(1e9);
        most.fill(-1e9);
        for (int i = 0; i < 1000; i++) {
            car.drive(lcd::kVehicleStep, {});
            const lcd::VehicleState& now = car.vehicle().state();
            low = std::min(low, now.position.y);
            high = std::max(high, now.position.y);
            fast = std::max(fast, std::abs(now.velocity.y));
            for (std::size_t w = 0; w < 4; w++) {
                least[w] = std::min(least[w], now.wheels[w].load);
                most[w] = std::max(most[w], now.wheels[w].load);
            }
            if (trace && i < 40)
                for (std::size_t w = 0; w < 4; w++) {
                    const lcd::VehicleWheel& wheel = now.wheels[w];
                    std::printf("%s%d.%zu x %.6f z %.6f h %.5f n (%+.4f %+.4f) load %6.0f half %.4f defl "
                                "%.5f hub %.5f %s",
                                w ? " | " : "", i, w, wheel.mountPlace.x, wheel.mountPlace.z,
                                wheel.ground.height, wheel.ground.normal.x, wheel.ground.normal.z, wheel.load,
                                wheel.patchHalfLength, wheel.deflection, wheel.hubHeight, w == 3 ? "\n" : "");
                }
        }
        const lcd::VehicleState& now = car.vehicle().state();
        std::printf("lateral %+.2f  body %.2f mm, %.4f m/s; drifts %.4f m/s; loads swing", lateral,
                    (high - low) * 1e3, fast, std::hypot(now.velocity.x, now.velocity.z));
        for (std::size_t w = 0; w < 4; w++)
            std::printf(
                " %5.0f (%s)", most[w] - least[w],
                std::string(lcd::kSurfaceNames[static_cast<std::size_t>(now.wheels[w].ground.surface)])
                    .c_str());
        std::printf("\n");
    };
    if (std::getenv("LCD_KERB_TRACE")) {
        stand(number("LCD_KERB_TRACE", 0), true);
        return;
    }
    for (double lateral = number("LCD_KERB_FROM", -7); lateral <= number("LCD_KERB_TO", 7) + 1e-9;
         lateral += number("LCD_KERB_STEP", 0.5))
        stand(lateral, false);
}

// What the wheel gets on the circuit's kerbs: LCD_FORCE_KMH (120), LCD_FORCE_EVERY (25 m). At each place the
// car rolls 0.35 s with a front wheel on the kerb; the shake is the force's own swing over 60 ms, the buzz
// the kerb cue's level
TEST_CASE("drive probe: force on kerbs") {
    const char* circuit = std::getenv("LCD_DRIVE_CIRCUIT");
    if (!circuit)
        return;
    const auto number = [](const char* name, double usual) {
        return std::getenv(name) ? std::atof(std::getenv(name)) : usual;
    };
    const lcd::Track track(lcd::loadTrack(circuit));
    const lcd::CircuitColliders colliders = lcd::circuitColliders(
        lcd::loadModel(std::filesystem::path(circuit).parent_path().parent_path() / track.data().mesh->url),
        track);
    const char* model = std::getenv("LCD_DRIVE_CAR");
    const lcd::CarData data = model ? lcd::carOfModel(model).value() : lcd::ownCar("vw-scirocco-gtx");
    std::vector<double> feels, shakes, rates;
    // The buzz the wheel plays at the usual settings: its height, of full force
    std::vector<double> played;
    for (double s = 5; s < track.length(); s += number("LCD_FORCE_EVERY", 25)) {
        for (const double side : {-1.0, 1.0}) {
            const double half = track.sampleAt(s).width / 2;
            for (double past = -1.2; past < 0.6; past += 0.3) {
                lcd::DrivenCar car(data, track, colliders.ground.get(), colliders.walls.get());
                car.toPlace(s, number("LCD_FORCE_KMH", 120) / 3.6, side * (half + past));
                std::vector<double> force;
                double feel = 0, rate = 0, buzz = 0;
                lcd::DriveForce drive;
                drive.settings.everyKerb = std::getenv("LCD_FORCE_WEB") == nullptr;
                int on = 0;
                for (int i = 0; i < 175; i++) {
                    car.drive(lcd::kVehicleStep, {});
                    const lcd::FfbTelemetry t = lcd::ffbTelemetry(car, 0);
                    const lcd::VehicleState& now = car.vehicle().state();
                    const bool kerb = now.wheels[0].ground.surface == lcd::Surface::Kerb ||
                                      now.wheels[1].ground.surface == lcd::Surface::Kerb;
                    const double height =
                        (drive.settings.everyKerb ? 0.3 : 0.12) * drive.step(car, 0, std::nullopt, 900).kerb;
                    if (i < 50 || !kerb)
                        continue;
                    on++;
                    buzz += height;
                    force.push_back(t.torque);
                    feel += std::max(t.frontKerbHits[0], t.frontKerbHits[1]);
                    rate += std::max(t.kerbHitRates[0], t.kerbHitRates[1]);
                }
                if (on < 90)
                    continue;
                double swing = 0;
                for (std::size_t i = 15; i + 15 < force.size(); i++) {
                    double mean = 0;
                    for (std::size_t k = i - 15; k <= i + 15; k++)
                        mean += force[k] / 31.0;
                    swing += (force[i] - mean) * (force[i] - mean) / static_cast<double>(force.size() - 30);
                }
                feels.push_back(feel / on);
                played.push_back(buzz / on);
                rates.push_back(rate / on);
                shakes.push_back(std::sqrt(swing));
                break;
            }
        }
    }
    const auto at = [](std::vector<double> v, double q) {
        std::sort(v.begin(), v.end());
        return v.empty() ? 0.0 : v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))];
    };
    std::printf("the wheel's shake: median %.1f %%, weakest tenth %.1f %%, strongest %.1f %% of full force\n",
                100 * at(played, 0.5), 100 * at(played, 0.1), 100 * at(played, 1.0));
    std::printf("%3zu kerbs: cue median %.2f, top tenth %.2f, none at %zu; rate %.0f Hz; the steering's own "
                "shake median "
                "%.3f, top tenth %.3f of full\n",
                feels.size(), at(feels, 0.5), at(feels, 0.9),
                static_cast<std::size_t>(
                    std::count_if(feels.begin(), feels.end(), [](double f) { return f < 0.02; })),
                at(rates, 0.5), at(shakes, 0.5), at(shakes, 0.9));
}
