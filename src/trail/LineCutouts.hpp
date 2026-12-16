#pragma once

#include "TrailMesh.hpp"
#include <Geode/Geode.hpp>
#include <algorithm>
#include <array>
#include <numbers>
#include <span>
#include <vector>

namespace hitboxtrail::trailgeometry
{
    // Clip the filled stroke, including joins and caps. The release ring is
    // drawn on top, so the cut can lie anywhere inside its opaque border.
    class LineCutouts
    {
    public:
        struct Vertex { float x, y; };

    private:
        using Point = cocos2d::CCPoint;
        using Triangle = std::array<Vertex, 3>;
        std::span<Point const> centers;
        float inset;
        std::vector<Triangle> pieces, scratch;

        // An octagon with inradius 1.75 has circumradius ~1.894. Both
        // boundaries fit between the marker's inner and outer edges (1.5, 2).
        static constexpr double diagonal = std::numbers::sqrt2 / 2;
        struct Axis { double x, y; };
        static constexpr std::array<Axis, 8> axes{{
            {1, 0}, {-1, 0}, {0, 1}, {0, -1},
            {diagonal, diagonal}, {-diagonal, -diagonal},
            {diagonal, -diagonal}, {-diagonal, diagonal}
        }};

        std::vector<Vertex> inside, outside, input;

        void subtract(std::span<Vertex const> polygon, Point const &center)
        {
            for (auto axis : axes)
            {
                auto distance = [&](Vertex p)
                {
                    return (double(p.x) - center.x) * axis.x + (double(p.y) - center.y) * axis.y - inset;
                };
                inside.clear();
                outside.clear();
                auto a = polygon.back();
                auto da = distance(a);
                for (auto b : polygon)
                {
                    auto db = distance(b);
                    if ((da < 0 && db > 0) || (da > 0 && db < 0))
                    {
                        auto t = da / (da - db);
                        Vertex intersection{float(a.x + (double(b.x) - a.x) * t),
                                            float(a.y + (double(b.y) - a.y) * t)};
                        inside.push_back(intersection);
                        outside.push_back(intersection);
                    }
                    if (db <= 0)
                        inside.push_back(b);
                    if (db >= 0)
                        outside.push_back(b);
                    a = b;
                    da = db;
                }
                // Outside this plane is already outside the hole. Only the
                // remaining polygon needs to be tested against the next side.
                for (size_t i = 2; i < outside.size(); ++i)
                    pieces.push_back({outside[0], outside[i - 1], outside[i]});
                if (inside.size() < 3)
                    return;
                input.swap(inside);
                polygon = input;
            }
        }

    public:
        LineCutouts(std::span<Point const> sortedCenters, float borderMidpoint)
            : centers(sortedCenters), inset(borderMidpoint) {}

        void append(TrailMesh &mesh, TrailMesh::Color color, Shape shape, std::span<Vertex const> polygon)
        {
            bool clipped = false;
            if (!centers.empty())
            {
                auto [minX, maxX] = std::ranges::minmax(polygon, {}, &Vertex::x);
                auto [minY, maxY] = std::ranges::minmax(polygon, {}, &Vertex::y);
                auto it = std::ranges::lower_bound(centers, minX.x - inset, {}, &Point::x);
                for (; it != centers.end() && it->x <= maxX.x + inset; ++it)
                {
                    if (it->y < minY.y - inset || it->y > maxY.y + inset)
                        continue;
                    if (!clipped)
                    {
                        pieces.clear();
                        subtract(polygon, *it);
                        clipped = true;
                    }
                    else
                    {
                        pieces.swap(scratch);
                        pieces.clear();
                        // A later marker must not subdivide pieces that are
                        // already completely outside one of its sides.
                        for (auto const &triangle : scratch)
                        {
                            bool separate = std::ranges::any_of(axes, [&](Axis axis)
                            {
                                return std::ranges::all_of(triangle, [&](Vertex p)
                                {
                                    return (double(p.x) - it->x) * axis.x + (double(p.y) - it->y) * axis.y >= inset;
                                });
                            });
                            if (separate)
                                pieces.push_back(triangle);
                            else
                                subtract(triangle, *it);
                        }
                    }
                    if (pieces.empty())
                        return;
                }
            }
            if (!clipped)
            {
                mesh.beginShape(shape);
                for (auto p : polygon)
                    mesh.add(p.x, p.y, color);
                return;
            }
            for (auto const &triangle : pieces)
            {
                mesh.beginShape(fanShape(1));
                for (auto p : triangle)
                    mesh.add(p.x, p.y, color);
            }
        }
    };
}
