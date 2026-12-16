#pragma once

#include <vector>

namespace hitboxtrail::collisiongeometry
{
    struct Point
    {
        double x, y;
    };

    using Polygon = std::vector<Point>;

    struct Box
    {
        double left, bottom, right, top;
        Polygon corners() const;
    };

    struct Circle
    {
        Point center;
        double radius;
    };

    inline constexpr double kMinimumArea = 1e-8;

    Polygon overlap(Box a, Box b);
    Polygon overlap(Polygon subject, Polygon const &clip);
    Polygon overlap(Circle a, Circle b);
    Polygon overlap(Box box, Circle circle);
}
