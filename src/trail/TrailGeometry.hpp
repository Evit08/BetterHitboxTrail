#pragma once

#include <Geode/Geode.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace hitboxtrail::trailgeometry
{
    inline constexpr int kCircleSegments = 24;

    template <class Draw>
    void drawOutsideCircles(cocos2d::CCPoint from, cocos2d::CCPoint to, float radius,
                            std::span<cocos2d::CCPoint const> centersByX,
                            std::vector<std::pair<double, double>> &cuts, Draw &&draw)
    {
        cuts.clear();
        double dx = static_cast<double>(to.x) - from.x;
        double dy = static_cast<double>(to.y) - from.y;
        auto lengthSquared = dx * dx + dy * dy;
        if (lengthSquared == 0.0)
            return;

        auto minX = std::min(from.x, to.x) - radius;
        auto maxX = std::max(from.x, to.x) + radius;
        auto minY = std::min(from.y, to.y) - radius;
        auto maxY = std::max(from.y, to.y) + radius;
        auto first = std::ranges::lower_bound(centersByX, minX, {}, &cocos2d::CCPoint::x);
        for (auto center = first; center != centersByX.end() && center->x <= maxX; ++center)
        {
            if (center->y < minY || center->y > maxY)
                continue;
            double x = static_cast<double>(center->x) - from.x;
            double y = static_cast<double>(center->y) - from.y;
            auto projection = (x * dx + y * dy) / lengthSquared;
            auto cross = x * dy - y * dx;
            auto distanceSquared = cross * cross / lengthSquared;
            auto halfWidthSquared = (static_cast<double>(radius) * radius - distanceSquared) / lengthSquared;
            if (halfWidthSquared <= 0.0)
                continue;
            auto halfWidth = std::sqrt(halfWidthSquared);
            auto start = std::max(0.0, projection - halfWidth);
            auto end = std::min(1.0, projection + halfWidth);
            if (start < end)
                cuts.emplace_back(start, end);
        }

        if (cuts.empty())
        {
            draw(from, to);
            return;
        }

        std::ranges::sort(cuts);
        auto pointAt = [&](double t)
        {
            return cocos2d::CCPointMake(static_cast<float>(from.x + dx * t),
                                       static_cast<float>(from.y + dy * t));
        };
        double next = 0.0;
        for (auto const &[start, end] : cuts)
        {
            if (next < start)
                draw(pointAt(next), pointAt(start));
            next = std::max(next, end);
        }
        if (next < 1.0)
            draw(pointAt(next), to);
    }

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

    template <class Emit>
    void appendRect(Emit &&emit, cocos2d::CCRect rect, float thickness,
                    cocos2d::ccColor4F fill, cocos2d::ccColor4F outline,
                    float rotation = 0.f)
    {
        if (rect.size.width <= 0.f || rect.size.height <= 0.f)
            return;
        if (fill.a <= 0.f && outline.a <= 0.f)
            return;

        thickness = std::clamp(thickness, 0.f,
                               std::min(rect.size.width, rect.size.height) / 2.f);
        cocos2d::CCPoint verts[4] = {
            {rect.getMinX(), rect.getMinY()},
            {rect.getMaxX(), rect.getMinY()},
            {rect.getMaxX(), rect.getMaxY()},
            {rect.getMinX(), rect.getMaxY()},
        };
        auto centre = cocos2d::CCPointMake(rect.getMidX(), rect.getMidY());
        auto rotated = rotation != 0.f;
        float cosine = 1.f, sine = 0.f;
        if (rotated)
        {
            auto radians = -rotation * (std::numbers::pi_v<float> / 180.f);
            cosine = std::cos(radians);
            sine = std::sin(radians);
            for (auto &point : verts)
                point = rotatePointAround(point, centre, cosine, sine);
        }

        if (outline.a <= 0.f)
        {
            emit(verts[0], verts[1], verts[2], fill);
            emit(verts[0], verts[2], verts[3], fill);
            return;
        }

        auto inner = insetRect(rect, thickness);
        cocos2d::CCPoint innerVerts[4] = {
            {inner.getMinX(), inner.getMinY()},
            {inner.getMaxX(), inner.getMinY()},
            {inner.getMaxX(), inner.getMaxY()},
            {inner.getMinX(), inner.getMaxY()},
        };
        if (rotated)
        {
            for (auto &point : innerVerts)
                point = rotatePointAround(point, centre, cosine, sine);
        }

        if (fill.a > 0.f)
        {
            emit(innerVerts[0], innerVerts[1], innerVerts[2], fill);
            emit(innerVerts[0], innerVerts[2], innerVerts[3], fill);
        }

        for (int i = 0; i < 4; ++i)
        {
            int next = (i + 1) % 4;
            emit(verts[i], verts[next], innerVerts[next], outline);
            emit(verts[i], innerVerts[next], innerVerts[i], outline);
        }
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

        if (outline.a <= 0.f)
        {
            for (int i = 0; i < kCircleSegments; ++i)
                emit(centre, at(i, radius), at(i + 1, radius), fill);
            return;
        }

        auto innerRadius = std::max(radius - thickness, 0.f);
        for (int i = 0; i < kCircleSegments; ++i)
        {
            auto innerPoint0 = at(i, innerRadius);
            auto innerPoint1 = at(i + 1, innerRadius);
            if (fill.a > 0.f)
                emit(centre, innerPoint0, innerPoint1, fill);

            auto outerPoint0 = at(i, radius);
            auto outerPoint1 = at(i + 1, radius);
            emit(outerPoint0, outerPoint1, innerPoint1, outline);
            emit(outerPoint0, innerPoint1, innerPoint0, outline);
        }
    }
}
