#include "sim/car_outline.hpp"

#include "core/jsmath.hpp"
#include "sim/walls.hpp"

namespace lcd {

std::vector<GroundPoint> carOutline(const CarData& car, const Compound& tyres) {
    const ChassisData& body = car.chassis;
    const double front = body.wheelbase * (1.0 - body.frontWeight);
    const double rear = body.wheelbase * body.frontWeight;
    const TyreSize& frontTyre = tyres.front.size;
    const TyreSize& rearTyre = tyres.rear.size;
    const double frontHalf = car.front.track * 0.5 + 0.5 * frontTyre.width;
    const double rearHalf = car.rear.track * 0.5 + 0.5 * rearTyre.width;
    std::vector<GroundPoint> points;
    if (!body.plan.empty()) {
        const double middle = 0.5 * (front - rear);
        for (const BodyPlanPoint& point : body.plan) {
            points.push_back({point.halfWidth, point.forwards + middle});
            if (point.halfWidth > 0.0)
                points.push_back({-point.halfWidth, point.forwards + middle});
        }
        for (const double side : {1.0, -1.0}) {
            points.push_back({side * frontHalf, front + frontTyre.radius});
            points.push_back({side * frontHalf, front - frontTyre.radius});
            points.push_back({side * rearHalf, -rear + rearTyre.radius});
            points.push_back({side * rearHalf, -rear - rearTyre.radius});
        }
        std::vector<GroundPoint> outside;
        for (const std::size_t i : convexHull(points))
            outside.push_back(points[i]);
        return outside;
    }
    double nose = front;
    double tail = -rear;
    for (const WingData& wing : car.aero.wings) {
        nose = js::max(nose, wing.forwards);
        tail = js::min(tail, wing.forwards);
    }
    for (const double side : {1.0, -1.0}) {
        points.push_back({side * frontHalf, nose + 0.3});
        points.push_back({side * frontHalf, front});
        points.push_back({side * 0.85, 0.0});
        points.push_back({side * rearHalf, -rear});
        points.push_back({side * 0.5, tail - 0.3});
    }
    return points;
}

} // namespace lcd
