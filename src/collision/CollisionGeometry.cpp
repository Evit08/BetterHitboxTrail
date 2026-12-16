#include "CollisionGeometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <utility>

namespace hitboxtrail::collisiongeometry
{
    using std::size_t;

    namespace
    {
        constexpr double kTau = 2.0 * std::numbers::pi;

        Point operator-(Point a, Point b)
        {
            return {a.x - b.x, a.y - b.y};
        }

        Point operator+(Point a, Point b)
        {
            return {a.x + b.x, a.y + b.y};
        }

        double cross(Point a, Point b)
        {
            return a.x * b.y - a.y * b.x;
        }

        double signedArea(Polygon const &polygon)
        {
            double twiceArea = 0.0;
            for (size_t i = 2; i < polygon.size(); ++i)
                twiceArea += cross(polygon[i - 1] - polygon.front(), polygon[i] - polygon.front());
            return twiceArea * 0.5;
        }

        Polygon finish(Polygon polygon, double area)
        {
            if (polygon.size() < 3 || area < kMinimumArea)
                return {};
            return polygon;
        }

        // Measure the circular segment between a chord and its counterclockwise arc.
        double segmentArea(double radius, double angle)
        {
            double difference = angle - std::sin(angle);
            if (angle < 0.01)
            {
                // Avoid cancellation for a near-tangent hit.
                double square = angle * angle;
                difference = angle * square * (1.0 / 6.0 - square / 120.0 + square * square / 5040.0);
            }
            return 0.5 * radius * radius * difference;
        }

        // The next boundary piece supplies the endpoint. Only the mesh is approximated.
        void appendArc(Polygon &mesh, Point center, Point startRadius, double angle)
        {
            const int steps = std::max(32, static_cast<int>(std::ceil(angle * 96.0 / kTau)));
            mesh.reserve(mesh.size() + steps);
            const double cosine = std::cos(angle / steps);
            const double sine = std::sin(angle / steps);
            auto radius = startRadius;
            for (int i = 0; i < steps; ++i)
            {
                mesh.push_back(center + radius);
                radius = {radius.x * cosine - radius.y * sine, radius.x * sine + radius.y * cosine};
            }
        }

        Polygon fullCircle(Circle circle)
        {
            Polygon mesh;
            appendArc(mesh, circle.center, {circle.radius, 0.0}, kTau);
            return finish(std::move(mesh), std::numbers::pi * circle.radius * circle.radius);
        }
    }

    Polygon Box::corners() const
    {
        if (right <= left || top <= bottom)
            return {};
        return {{left, bottom}, {right, bottom}, {right, top}, {left, top}};
    }

    Polygon overlap(Box a, Box b)
    {
        Box intersection{std::max(a.left, b.left), std::max(a.bottom, b.bottom),
                         std::min(a.right, b.right), std::min(a.top, b.top)};
        double width = std::max(0.0, intersection.right - intersection.left);
        double height = std::max(0.0, intersection.top - intersection.bottom);
        return finish(intersection.corners(), width * height);
    }

    Polygon overlap(Polygon subject, Polygon const &clip)
    {
        if (subject.size() < 3 || clip.size() < 3)
            return {};
        const auto winding = signedArea(clip);
        if (winding == 0.0)
            return {};
        const auto origin = subject.front();
        for (auto &point : subject)
            point = point - origin;

        Polygon scratch;
        for (size_t i = 0; i < clip.size() && !subject.empty(); ++i)
        {
            auto a = clip[i] - origin;
            auto b = clip[(i + 1) % clip.size()] - origin;
            auto edge = winding > 0.0 ? b - a : a - b;
            auto side = [edge, a](Point point)
            {
                auto delta = point - a;
                double value = cross(edge, delta);
                // Bound roundoff in the two products independently of the area cutoff.
                double scale = std::abs(edge.x * delta.y) + std::abs(edge.y * delta.x);
                return std::abs(value) <= 8.0 * std::numeric_limits<double>::epsilon() * scale ? 0.0 : value;
            };
            scratch.clear();
            auto previous = subject.back();
            auto previousSide = side(previous);
            for (auto current : subject)
            {
                auto currentSide = side(current);
                // Strictly opposite signs guarantee a nonzero denominator and an interior crossing.
                if ((previousSide < 0 && currentSide > 0) || (previousSide > 0 && currentSide < 0))
                {
                    auto t = previousSide / (previousSide - currentSide);
                    scratch.push_back({std::lerp(previous.x, current.x, t), std::lerp(previous.y, current.y, t)});
                }
                if (currentSide >= 0)
                    scratch.push_back(current);
                previous = current;
                previousSide = currentSide;
            }
            subject.swap(scratch);
        }
        const double area = std::abs(signedArea(subject));
        for (auto &point : subject)
            point = point + origin;
        return finish(std::move(subject), area);
    }

    Polygon overlap(Circle a, Circle b)
    {
        auto delta = b.center - a.center;
        double distance = std::hypot(delta.x, delta.y);
        double sum = a.radius + b.radius;
        double difference = a.radius - b.radius;
        if (a.radius <= 0.0 || b.radius <= 0.0 || distance >= sum)
            return {};
        if (distance <= std::abs(difference))
            return fullCircle(a.radius <= b.radius ? a : b);

        // The common chord splits the lens into two circular segments. Factoring
        // the radicand preserves the small gap near internal and external tangency.
        double halfChord = std::sqrt((sum - distance) * (sum + distance) *
                                     (distance - difference) * (distance + difference)) / (2.0 * distance);
        double offsetA = 0.5 * (distance + difference * sum / distance);
        double offsetB = distance - offsetA;
        double angleA = 2.0 * std::atan2(halfChord, offsetA);
        double angleB = 2.0 * std::atan2(halfChord, offsetB);
        double area = segmentArea(a.radius, angleA) + segmentArea(b.radius, angleB);
        Point axis{delta.x / distance, delta.y / distance};
        Point perpendicular{-axis.y * halfChord, axis.x * halfChord};
        Polygon mesh;
        appendArc(mesh, a.center, Point{axis.x * offsetA, axis.y * offsetA} - perpendicular, angleA);
        appendArc(mesh, b.center, Point{-axis.x * offsetB, -axis.y * offsetB} + perpendicular, angleB);
        return finish(std::move(mesh), area);
    }

    Polygon overlap(Box box, Circle circle)
    {
        double radius = circle.radius;
        if (radius <= 0.0 || box.right <= box.left || box.top <= box.bottom)
            return {};

        // Keep the part of each box edge inside the disk, in boundary order.
        double left = box.left - circle.center.x, right = box.right - circle.center.x;
        double bottom = box.bottom - circle.center.y, top = box.top - circle.center.y;
        struct Segment
        {
            Point start, end;
        };
        std::array<Segment, 4> edges;
        size_t count = 0;
        // Classify shared corners by the same radial distance. Independent square
        // roots on its two edges can turn a rounding gap into a nearly full arc.
        double radiusSquared = radius * radius;
        double tolerance = 8.0 * std::numeric_limits<double>::epsilon() * radiusSquared;
        auto addEdge = [&](double fixed, double low, double high, bool vertical, bool reverse)
        {
            if (std::abs(fixed) >= radius)
                return;
            auto closest = std::clamp(0.0, low, high);
            if (fixed * fixed + closest * closest >= radiusSquared - tolerance)
                return;
            double extent = std::sqrt((radius - fixed) * (radius + fixed));
            if (fixed * fixed + low * low > radiusSquared + tolerance)
                low = -extent;
            if (fixed * fixed + high * high > radiusSquared + tolerance)
                high = extent;
            if (reverse)
                std::swap(low, high);
            edges[count++] = vertical ? Segment{{fixed, low}, {fixed, high}}
                                      : Segment{{low, fixed}, {high, fixed}};
        };
        addEdge(bottom, left, right, false, false);
        addEdge(right, bottom, top, true, false);
        addEdge(top, left, right, false, true);
        addEdge(left, bottom, top, true, true);
        if (count == 0)
        {
            // With no edge through the disk, the center distinguishes containment
            // from separation, including edges tangent within roundoff.
            if (left < 0.0 && right > 0.0 && bottom < 0.0 && top > 0.0)
                return fullCircle(circle);
            return {};
        }

        // Close the straight edges with chords for the polygon area, then add the
        // circular segment beyond each chord. A single edge can bound a major arc.
        Polygon mesh;
        double area = 0.0;
        auto origin = edges.front().start;
        for (size_t i = 0; i < count; ++i)
        {
            auto [start, end] = edges[i];
            auto next = edges[(i + 1) % count].start;
            mesh.push_back(circle.center + start);
            area += 0.5 * cross(start - origin, end - origin);
            if (end.x == next.x && end.y == next.y)
                continue;
            area += 0.5 * cross(end - origin, next - origin);
            double angle = std::atan2(cross(end, next), end.x * next.x + end.y * next.y);
            if (angle < 0.0)
                angle += kTau;
            area += segmentArea(radius, angle);
            appendArc(mesh, circle.center, end, angle);
        }
        return finish(std::move(mesh), area);
    }
}
