#pragma once

#include "LineCutouts.hpp"
#include "TrailGeometry.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace hitboxtrail::trailgeometry
{
    // Opaque, single-colour stroke. Adjacent bodies may overlap on the inside.
    class LineStroke
    {
        using Point = cocos2d::CCPoint;
        TrailMesh &mesh;
        float radius;
        TrailMesh::Color color;
        LineCutouts cutouts;
        std::optional<Point> last;
        Point normal{};

        using Vertex = LineCutouts::Vertex;
        static Vertex offsetBy(Point p, Point offset)
        {
            return {p.x + offset.x, p.y + offset.y};
        }

        static Point flip(Point v) { return {-v.x, -v.y}; }

        // Counterclockwise, with exact shared end offsets. The intermediate
        // vertices use the same angular steps as the marker circles.
        void arc(Point p, Point start, Point end, int steps)
        {
            std::array<Vertex, kHalfCircleSegments + 2> vertices;
            vertices[0] = {p.x, p.y};
            vertices[1] = offsetBy(p, start);
            for (int i = 1; i < steps; ++i)
            {
                auto u = unitCircle()[i];
                vertices[i + 1] = offsetBy(p, {u.x * start.x - u.y * start.y, u.y * start.x + u.x * start.y});
            }
            vertices[steps + 1] = offsetBy(p, end);
            cutouts.append(mesh, color, fanShape(steps), std::span(vertices).first(steps + 2));
        }

        void join(Point p, Point next)
        {
            auto cross = double(normal.x) * next.y - double(normal.y) * next.x;
            auto dot = double(normal.x) * next.x + double(normal.y) * next.y;
            if (cross == 0 && dot >= 0)
                return;

            // Most adjacent ticks turn less than one arc step.
            auto const &unit = unitCircle()[1];
            int steps = 1;
            if (dot <= 0 || std::abs(cross) * unit.x > dot * unit.y)
            {
                auto angle = std::atan2(std::abs(cross), dot);
                steps = std::clamp(static_cast<int>(std::ceil(angle * kHalfCircleSegments / std::numbers::pi)),
                                   1, kHalfCircleSegments);
            }
            // On a right turn the exposed edge is on the left, and vice versa.
            if (cross < 0)
                arc(p, next, normal, steps);
            else
                arc(p, flip(normal), flip(next), steps);
        }

    public:
        LineStroke(TrailMesh &out, float r, cocos2d::ccColor4F c,
                   std::span<Point const> releaseCenters = {}, float borderMidpoint = 0.f)
            : mesh(out), radius(r), color(packColor(c)), cutouts(releaseCenters, borderMidpoint) {}

        void finish()
        {
            if (last)
                arc(*last, flip(normal), normal, kHalfCircleSegments);
            last.reset();
        }

        void segment(Point a, Point b)
        {
            auto dx = b.x - a.x;
            auto dy = b.y - a.y;
            if (dx == 0 && dy == 0)
                return;
            auto length = std::sqrt(dx * dx + dy * dy);
            if (!std::isfinite(length) || length == 0.f)
            {
                finish();
                return;
            }
            auto scale = radius / length;
            Point next{-dy * scale, dx * scale};
            if (last && last->x == a.x && last->y == a.y)
                join(a, next);
            else
            {
                finish();
                arc(a, next, flip(next), kHalfCircleSegments);
            }
            std::array body{offsetBy(a, flip(next)), offsetBy(b, flip(next)),
                            offsetBy(b, next), offsetBy(a, next)};
            cutouts.append(mesh, color, Shape::RectFill, body);
            normal = next;
            last = b;
        }
    };
}
