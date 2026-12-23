#include "content/car_driver.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr double kPerDegree = std::numbers::pi / 180.0;
/// A frame that took longer counts as this (s)
constexpr double kLongestFrame = 0.1;

/// Mods come from anywhere: what isn't as it should be isn't there
double numberOr(const Json& object, const char* key, double otherwise) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_number())
        return otherwise;
    const double value = object[key].get<double>();
    return std::isfinite(value) ? value : otherwise;
}

std::string textOr(const Json& object, const char* key) {
    return object.is_object() && object.contains(key) && object[key].is_string() ? object[key].get<std::string>()
                                                                                 : std::string();
}

const Json& objectAt(const Json& object, const char* key) {
    static const Json kNone = Json::object();
    return object.contains(key) && object[key].is_object() ? object[key] : kNone;
}

/// The driver's node and what the converter noted on it, if it is one (`portedDriverExtras`)
struct Found {
    std::size_t node;
    Json notes;
};
std::optional<Found> findDriver(const Model& model) {
    const auto node = std::ranges::find(model.nodes, "DRIVER", &Node::name);
    if (node == model.nodes.end())
        return std::nullopt;
    Json notes = Json::parse(node->extras, nullptr, false);
    if (!notes.is_object() || !notes.contains("hide") || !notes["hide"].is_array())
        return std::nullopt;
    return Found{static_cast<std::size_t>(node - model.nodes.begin()), std::move(notes)};
}

/// The node itself and all that hangs from it, as Three.js's `traverse` goes through them
std::vector<std::size_t> under(const Model& model, std::size_t top) {
    std::vector<std::size_t> out;
    std::vector<std::size_t> next{top};
    while (!next.empty()) {
        const std::size_t node = next.back();
        next.pop_back();
        out.push_back(node);
        const auto& children = model.nodes[node].children;
        next.insert(next.end(), children.rbegin(), children.rend());
    }
    return out;
}

std::optional<std::size_t> named(const Model& model, const std::vector<std::size_t>& among, std::string_view name) {
    if (name.empty())
        return std::nullopt;
    const auto found = std::ranges::find_if(among, [&](std::size_t n) { return model.nodes[n].name == name; });
    return found == among.end() ? std::nullopt : std::optional(*found);
}

/// Three.js's Quaternion.slerpFlat
Quaternion slerped(const Quaternion& a, Quaternion b, double t) {
    if (a == b)
        return a;
    double dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0) {
        b = {-b.x, -b.y, -b.z, -b.w};
        dot = -dot;
    }
    double s = 1.0 - t;
    constexpr double kClose = 0.9995;
    if (dot < kClose) {
        const double theta = std::acos(dot);
        const double sine = std::sin(theta);
        s = std::sin(s * theta) / sine;
        t = std::sin(t * theta) / sine;
        return {a.x * s + b.x * t, a.y * s + b.y * t, a.z * s + b.z * t, a.w * s + b.w * t};
    }
    return normalized(Quaternion{a.x * s + b.x * t, a.y * s + b.y * t, a.z * s + b.z * t, a.w * s + b.w * t});
}

/// Takes a value to 0 or 1, which are `wholeMs` apart, in the time there is; what time is over stays in `ms`
/// @returns whether it is there
bool brought(double& value, double to, double wholeMs, double& ms) {
    const double needs = std::abs(to - value) * wholeMs;
    if (ms >= needs) {
        ms -= needs;
        value = to;
        return true;
    }
    value += (to > value ? ms : -ms) / wholeMs;
    return false;
}

/// Writes a clip's values at a time into those of `out` that it has
void sample(const std::vector<AnimationChannel>& channels, double time, Placement& out) {
    for (const AnimationChannel& c : channels) {
        // The first key after it; at either end the nearest key stands
        const auto after = static_cast<std::size_t>(std::ranges::upper_bound(c.times, time) - c.times.begin());
        const std::size_t to = std::min(after, c.times.size() - 1);
        const std::size_t from = after == 0 ? 0 : after - 1;
        const double span = c.times[to] - c.times[from];
        const double t = c.steps || !(span > 0.0) ? 0.0 : (time - c.times[from]) / span;
        const auto at = [&](std::size_t key) { return c.values.data() + key * c.width(); };
        const float* a = at(from);
        const float* b = at(to);
        if (c.path == AnimationChannel::Path::Turn) {
            out.turn = t == 0.0 ? Quaternion{a[0], a[1], a[2], a[3]}
                                : slerped({a[0], a[1], a[2], a[3]}, {b[0], b[1], b[2], b[3]}, t);
            continue;
        }
        const auto mix = [&](std::size_t i) { return double{a[i]} * (1.0 - t) + double{b[i]} * t; };
        (c.path == AnimationChannel::Path::Position ? out.position : out.scale) = Vector3{mix(0), mix(1), mix(2)};
    }
}

} // namespace

void hideDistantDriver(Model& model) {
    if (const auto driver = findDriver(model))
        if (const auto stand = named(model, under(model, driver->node), textOr(objectAt(driver->notes, "lod"), "node")))
            model.nodes[*stand].hidden = true;
}

CarDriver::Clip CarDriver::clipOf(const Model& model, const std::string& name, const std::vector<bool>& moved) {
    Clip clip;
    const auto found = std::ranges::find(model.animations, name, &Animation::name);
    if (name.empty() || found == model.animations.end())
        return clip;
    for (const AnimationChannel& c : found->channels) {
        // The whole clip's length, whatever it moves
        clip.duration = std::max(clip.duration, double{c.times.back()});
        if (!moved[c.node])
            continue;
        auto track = std::ranges::find(clip.tracks, c.node, &Clip::Track::node);
        if (track == clip.tracks.end())
            track = clip.tracks.insert(track, {c.node, {}});
        track->channels.push_back(c);
    }
    return clip;
}

std::size_t CarDriver::jointOf(const Model& model, std::size_t node) {
    const auto known = std::ranges::find(joints_, node, &Joint::node);
    if (known != joints_.end())
        return static_cast<std::size_t>(known - joints_.begin());
    joints_.push_back({node, takenApart(model.nodes[node].local), std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                       std::nullopt});
    return joints_.size() - 1;
}

std::optional<CarDriver> CarDriver::in(const Model& model) {
    const auto found = findDriver(model);
    if (!found)
        return std::nullopt;
    const Json& notes = found->notes;
    const std::vector<std::size_t> nodes = under(model, found->node);
    std::vector<bool> ofDriver(model.nodes.size(), false);
    for (const std::size_t n : nodes)
        ofDriver[n] = true;

    CarDriver out;
    // What is hidden from the driver's eye, and the rest that is drawn
    std::vector<bool> taken(model.nodes.size(), false);
    if (const auto stand = named(model, nodes, textOr(objectAt(notes, "lod"), "node")))
        for (const std::size_t n : under(model, *stand))
            taken[n] = true;
    for (const Json& name : notes["hide"])
        if (const auto hidden = name.is_string() ? named(model, nodes, name.get<std::string>()) : std::nullopt)
            for (const std::size_t n : under(model, *hidden))
                if (!taken[n]) {
                    taken[n] = true;
                    if (model.nodes[n].mesh)
                        out.head_.push_back(n);
                }
    for (const std::size_t n : nodes)
        if (model.nodes[n].mesh && !taken[n])
            out.body_.push_back(n);

    const Json& steer = objectAt(notes, "steer");
    out.clipLockDeg_ = numberOr(steer, "clipLockDeg", 0.0);
    if (out.clipLockDeg_ > 0.0)
        out.steer_ = clipOf(model, textOr(steer, "clip"), ofDriver);
    if (const Json& shift = objectAt(notes, "shift"); !shift.empty()) {
        const auto ms = [&](const char* key) { return std::max(0.0, numberOr(shift, key, 0.0)); };
        out.shift_ = ShiftTimes{ms("blendMs"), ms("positiveMs"), ms("staticMs"), ms("negativeMs")};
        const Json& lever = objectAt(shift, "lever");
        out.lever_ = clipOf(model, textOr(lever, "clip"), ofDriver);
        // A lever or paddles
        if (out.lever_.tracks.empty()) {
            out.up_ = clipOf(model, "shift_up", ofDriver);
            out.down_ = clipOf(model, "shift_dw", ofDriver);
        } else {
            std::vector<bool> ofCar = ofDriver;
            ofCar.flip();
            out.carsLever_ = clipOf(model, textOr(lever, "car"), ofCar);
        }
    }
    const auto join = [&](const Clip& clip, std::optional<std::size_t> Joint::* which) {
        for (std::size_t i = 0; i < clip.tracks.size(); i++)
            out.joints_[out.jointOf(model, clip.tracks[i].node)].*which = i;
    };
    join(out.steer_, &Joint::steer);
    join(out.up_, &Joint::up);
    join(out.down_, &Joint::down);
    join(out.lever_, &Joint::lever);
    join(out.carsLever_, &Joint::carsLever);

    const Json& turn = objectAt(notes, "head");
    if (const auto head = named(model, nodes, textOr(turn, "node")); head && *head != found->node) {
        // Zero stands for the usual, as in the web's `||`
        const auto usual = [&](const char* key, double otherwise) {
            const double value = numberOr(turn, key, 0.0);
            return value == 0.0 ? otherwise : value;
        };
        HeadTurn made{out.jointOf(model, *head),
                      {},
                      usual("filter", 0.15),
                      usual("maxG", 2.0),
                      std::abs(numberOr(turn, "rollDeg", 0.0)),
                      std::abs(numberOr(turn, "pitchDeg", 0.0)),
                      std::abs(numberOr(turn, "yawDeg", 0.0))};
        for (auto at = model.nodes[*head].parent; at && *at != found->node; at = model.nodes[*at].parent)
            made.above.insert(made.above.begin(), out.jointOf(model, *at));
        out.headTurn_ = std::move(made);
    }
    return out;
}

void CarDriver::moveHand(Memory& memory, double seconds) const {
    using Hand = Memory::Hand;
    double ms = seconds * 1000.0;
    if (memory.hand == Hand::Going && brought(memory.offWheel, 1.0, shift_->blendMs, ms) &&
        brought(memory.onLever, 1.0, shift_->forwardMs, ms)) {
        memory.hand = Hand::Holding;
        memory.heldMs = 0.0;
    }
    if (memory.hand == Hand::Holding) {
        const double left = shift_->heldMs - memory.heldMs;
        memory.heldMs += ms;
        ms -= left;
        if (ms >= 0.0)
            memory.hand = Hand::Returning;
    }
    if (memory.hand == Hand::Returning && brought(memory.onLever, 0.0, shift_->backMs, ms) &&
        brought(memory.offWheel, 0.0, shift_->blendMs, ms))
        memory.hand = Hand::OnWheel;
}

std::vector<CarDriver::Posed> CarDriver::pose(Memory& memory, const Frame& frame) const {
    const double seconds = std::clamp(frame.seconds, 0.0, kLongestFrame);
    if (shift_ && frame.movement) {
        const int gear = frame.movement->gear;
        if (memory.lastGear && gear != *memory.lastGear) {
            const bool up = gear > *memory.lastGear;
            // A clip that isn't there leaves the one under way alone
            if (!(up ? up_ : down_).tracks.empty()) {
                memory.shifting = true;
                memory.shiftUp = up;
                memory.shiftSeconds = 0.0;
            }
            // From wherever the hand is: gears that follow quickly are one stay at the lever
            if (!lever_.tracks.empty())
                memory.hand = Memory::Hand::Going;
        }
        memory.lastGear = gear;
    }
    const Clip* shift = nullptr;
    double shiftTime = 0.0;
    if (memory.shifting && shift_) {
        // The animation forward, held, and back
        memory.shiftSeconds += seconds;
        const double ms = memory.shiftSeconds * 1000.0;
        const double held = shift_->forwardMs + shift_->heldMs;
        if (ms >= held + shift_->backMs) {
            memory.shifting = false;
        } else {
            const double share =
                ms < shift_->forwardMs ? ms / shift_->forwardMs : ms < held ? 1.0 : 1.0 - (ms - held) / shift_->backMs;
            shift = memory.shiftUp ? &up_ : &down_;
            shiftTime = std::clamp(share, 0.0, 1.0) * shift->duration;
        }
    }
    if (shift_)
        moveHand(memory, seconds);
    const double share = memory.offWheel * memory.offWheel * (3.0 - 2.0 * memory.offWheel);
    // The clip's times are the wheel's turn: 0.5 straight ahead, 0 and 1 `clipLockDeg_` to either side
    const double steerTime =
        clipLockDeg_ > 0.0
            ? std::min(std::clamp(0.5 + 0.5 * frame.rimDeg / clipLockDeg_, 0.0, 1.0), steer_.duration)
            : 0.0;

    std::vector<Placement> now;
    now.reserve(joints_.size());
    for (const Joint& joint : joints_) {
        Placement& at = now.emplace_back(joint.rest);
        if (joint.steer)
            sample(steer_.tracks[*joint.steer].channels, steerTime, at);
        const auto& track = memory.shiftUp ? joint.up : joint.down;
        if (shift != nullptr && track) {
            // Laid over the pose: the shift clips hold what is to be added
            Placement more{{}, {}, {}};
            sample(shift->tracks[*track].channels, shiftTime, more);
            at.position = at.position + more.position;
            at.turn = at.turn * more.turn;
            at.scale = at.scale + more.scale;
        }
        // In place of the pose: the arm lets go of the wheel however far it is turned
        const auto replace = [&](const Clip& clip, std::optional<std::size_t> which) {
            if (!which || memory.offWheel == 0.0)
                return;
            Placement there = at;
            sample(clip.tracks[*which].channels, memory.onLever * clip.duration, there);
            at.position = at.position + (there.position - at.position) * share;
            at.turn = slerped(at.turn, there.turn, share);
            at.scale = at.scale + (there.scale - at.scale) * share;
        };
        replace(lever_, joint.lever);
        replace(carsLever_, joint.carsLever);
    }

    if (headTurn_ && frame.movement) {
        // Into the corner and leaning out of it, forward under braking: each to its full angle at maxG, filtered
        const HeadTurn& h = *headTurn_;
        const double lateral = std::clamp(frame.movement->lateralG / h.maxG, -1.0, 1.0);
        const double along = std::clamp(frame.movement->longitudinalG / h.maxG, -1.0, 1.0);
        const double k = 1.0 - std::exp(-seconds / std::max(0.02, h.filter));
        memory.yaw += (-lateral * h.yawDeg - memory.yaw) * k;
        memory.roll += (-lateral * h.rollDeg - memory.roll) * k;
        memory.pitch += (-along * h.pitchDeg - memory.pitch) * k;
        // In the car's axes, carried into those of what the head hangs from
        const Quaternion turn =
            fromAngles(memory.pitch * kPerDegree, memory.yaw * kPerDegree, memory.roll * kPerDegree);
        Quaternion above;
        for (const std::size_t joint : h.above)
            above = above * now[joint].turn;
        Quaternion& head = now[h.joint].turn;
        head = inverted(above) * turn * above * head;
    }

    std::vector<Posed> out;
    out.reserve(joints_.size());
    for (std::size_t i = 0; i < joints_.size(); i++)
        out.push_back({joints_[i].node, placement(now[i].position, now[i].turn, now[i].scale)});
    return out;
}

} // namespace lcd
