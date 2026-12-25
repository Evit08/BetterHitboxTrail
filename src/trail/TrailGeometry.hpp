#pragma once

#include "TrailMesh.hpp"
#include "TrailTypes.hpp"
#include <Geode/Geode.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <type_traits>

namespace hitboxtrail::trailgeometry
{
    inline cocos2d::CCRect insetRect(cocos2d::CCRect rect, float inset)
    {
        inset = std::min(inset, std::min(rect.size.width, rect.size.height) / 2.f);
        rect.origin.x += inset;
        rect.origin.y += inset;
        rect.size.width -= inset * 2.f;
        rect.size.height -= inset * 2.f;
        return rect;
    }

    inline cocos2d::CCPoint rotatePointAround(cocos2d::CCPoint point, cocos2d::CCPoint centre,
                                              float cosine, float sine)
    {
        auto x = point.x - centre.x;
        auto y = point.y - centre.y;
        return cocos2d::CCPointMake(
            centre.x + x * cosine - y * sine,
            centre.y + x * sine + y * cosine);
    }

    inline std::array<cocos2d::CCPoint, kCircleSegments + 1> const &unitCircle()
    {
        static auto const table = []
        {
            std::array<cocos2d::CCPoint, kCircleSegments + 1> t{};
            constexpr float kTau = 2.f * std::numbers::pi_v<float>;
            for (int i = 0; i <= kCircleSegments; ++i)
            {
                auto angle = kTau * static_cast<float>(i) / kCircleSegments;
                t[i] = cocos2d::CCPointMake(std::cos(angle), std::sin(angle));
            }
            return t;
        }();
        return table;
    }

    inline TrailMesh::Color packColor(cocos2d::ccColor4F c)
    {
        // Match ccc4BFromccc4F, including truncation of fractional alpha.
        return {uint8_t(c.r * 255), uint8_t(c.g * 255), uint8_t(c.b * 255), uint8_t(c.a * 255)};
    }

    template <class Emit, class Write>
    void appendShape(Emit &emit, Shape shape, cocos2d::ccColor4F fill, cocos2d::ccColor4F outline, Write write)
    {
        if constexpr (std::is_same_v<Emit, TrailMesh>)
        {
            emit.beginShape(shape);
            write([&](cocos2d::CCPoint const &point, TrailMesh::Color color)
            {
                emit.add(point.x, point.y, color);
            }, packColor(fill), packColor(outline));
        }
        else
        {
            // Triangle visitors consume the same layout with unquantized colors.
            struct Vertex { cocos2d::CCPoint point; cocos2d::ccColor4F color; };
            std::array<Vertex, kMaxShapeVertices> vertices;
            size_t count = 0;
            write([&](cocos2d::CCPoint point, cocos2d::ccColor4F color)
            {
                vertices[count++] = {point, color};
            }, fill, outline);
            auto const &p = kPatterns[static_cast<size_t>(shape)];
            for (size_t i = 0; i < p.count; i += 3)
            {
                auto const &a = vertices[p.indices[i]];
                emit(a.point, vertices[p.indices[i + 1]].point, vertices[p.indices[i + 2]].point, a.color);
            }
        }
    }

    template <class Emit>
    void appendRect(Emit &&emit, cocos2d::CCRect rect, float thickness,
                    cocos2d::ccColor4F fill, cocos2d::ccColor4F outline,
                    float rotation = 0.f, RotationCorners const *corners = nullptr)
    {
        if (rect.size.width <= 0.f || rect.size.height <= 0.f)
            return;
        if (fill.a <= 0.f && outline.a <= 0.f)
            return;

        thickness = std::clamp(thickness, 0.f,
                               std::min(rect.size.width, rect.size.height) / 2.f);
        auto rectCorners = [](cocos2d::CCRect const &box) -> RotationCorners
        {
            return {{{box.getMinX(), box.getMinY()}, {box.getMaxX(), box.getMinY()},
                     {box.getMaxX(), box.getMaxY()}, {box.getMinX(), box.getMaxY()}}};
        };
        auto verts = corners ? *corners : rectCorners(rect);
        auto rotated = !corners && rotation != 0.f;
        cocos2d::CCPoint centre{};
        float cosine = 1.f, sine = 0.f;
        if (rotated)
        {
            centre = cocos2d::CCPointMake(rect.getMidX(), rect.getMidY());
            auto radians = -rotation * (std::numbers::pi_v<float> / 180.f);
            cosine = std::cos(radians);
            sine = std::sin(radians);
            for (auto &point : verts)
                point = rotatePointAround(point, centre, cosine, sine);
        }

        bool stroke = outline.a > 0.f;
        auto shape = !stroke ? Shape::RectFill : fill.a > 0.f ? Shape::RectBoth : Shape::RectStroke;
        appendShape(emit, shape, fill, outline, [&](auto add, auto fillColor, auto strokeColor)
        {
            if (!stroke)
            {
                for (auto const &point : verts)
                    add(point, fillColor);
                return;
            }

            RotationCorners innerVerts;
            if (corners)
            {
                // Inset along the OBB's two axes, preserving the engine's exact outer vertices.
                auto insetAxis = [&](size_t i)
                {
                    float dx = verts[i].x - verts[0].x;
                    float dy = verts[i].y - verts[0].y;
                    float length = std::sqrt(dx * dx + dy * dy);
                    float factor = length > 0.f ? std::min(thickness / length, 0.5f) : 0.f;
                    return cocos2d::CCPointMake(dx * factor, dy * factor);
                };
                auto u = insetAxis(1), v = insetAxis(3);
                for (size_t i = 0; i < 4; ++i)
                {
                    float sx = (i == 0 || i == 3) ? 1.f : -1.f;
                    float sy = i < 2 ? 1.f : -1.f;
                    innerVerts[i] = cocos2d::CCPointMake(verts[i].x + sx * u.x + sy * v.x,
                                                        verts[i].y + sx * u.y + sy * v.y);
                }
            }
            else
            {
                innerVerts = rectCorners(insetRect(rect, thickness));
                if (rotated)
                    for (auto &point : innerVerts)
                        point = rotatePointAround(point, centre, cosine, sine);
            }

            if (fill.a > 0.f)
                for (auto const &point : innerVerts)
                    add(point, fillColor);
            for (auto const &point : verts)
                add(point, strokeColor);
            for (auto const &point : innerVerts)
                add(point, strokeColor);
        });
    }

    template <class Emit>
    void appendCircle(Emit &&emit, cocos2d::CCPoint centre, float radius, float thickness,
                      cocos2d::ccColor4F fill, cocos2d::ccColor4F outline)
    {
        if (radius <= 0.f || (fill.a <= 0.f && outline.a <= 0.f))
            return;
        thickness = std::clamp(thickness, 0.f, radius);
        auto const &unit = unitCircle();
        auto at = [&](int index, float distance)
        {
            return cocos2d::CCPointMake(
                centre.x + unit[index].x * distance,
                centre.y + unit[index].y * distance);
        };

        bool stroke = outline.a > 0.f;
        auto shape = !stroke ? Shape::CircleFill : fill.a > 0.f ? Shape::CircleBoth : Shape::CircleStroke;
        auto innerRadius = stroke ? std::max(radius - thickness, 0.f) : radius;
        appendShape(emit, shape, fill, outline, [&](auto add, auto fillColor, auto strokeColor)
        {
            if (fill.a > 0.f)
                add(centre, fillColor);
            // Preserve the original final sample, including its float rounding.
            for (int i = 0; i <= kCircleSegments; ++i)
            {
                auto inner = at(i, innerRadius);
                if (fill.a > 0.f)
                    add(inner, fillColor);
                if (stroke)
                {
                    add(at(i, radius), strokeColor);
                    add(inner, strokeColor);
                }
            }
        });
    }
}
