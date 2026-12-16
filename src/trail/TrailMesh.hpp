#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace hitboxtrail::trailgeometry
{
    inline constexpr int kCircleSegments = 24;
    static_assert(kCircleSegments >= 4 && kCircleSegments % 2 == 0);
    inline constexpr int kHalfCircleSegments = kCircleSegments / 2;

    // A shape's vertex order depends only on its kind and visible parts.
    // Fill and stroke have separate vertices even where their positions coincide.
    enum class Shape : uint8_t
    {
        RectFill, RectStroke, RectBoth,
        CircleFill, CircleStroke, CircleBoth,
        FirstFan // Followed by one pattern for each larger arc up to a semicircle.
    };

    struct Pattern
    {
        std::array<uint8_t, kCircleSegments * 9> indices{};
        size_t count = 0;
        size_t vertices = 0;

        constexpr void triangle(int a, int b, int c)
        {
            indices[count++] = static_cast<uint8_t>(a);
            indices[count++] = static_cast<uint8_t>(b);
            indices[count++] = static_cast<uint8_t>(c);
        }
    };

    constexpr Pattern rectPattern(bool fill, bool stroke)
    {
        Pattern p;
        if (fill)
        {
            p.triangle(0, 1, 2);
            p.triangle(0, 2, 3);
            p.vertices = 4;
        }
        if (stroke)
        {
            int outer = fill ? 4 : 0;
            int inner = outer + 4;
            for (int i = 0; i < 4; ++i)
            {
                int next = (i + 1) % 4;
                p.triangle(outer + i, outer + next, inner + next);
                p.triangle(outer + i, inner + next, inner + i);
            }
            p.vertices += 8;
        }
        return p;
    }

    constexpr Pattern circlePattern(bool fill, bool stroke)
    {
        Pattern p;
        // Optional centre, then [fill, outer, inner] for each unit-circle entry.
        int stride = int(fill) + 2 * int(stroke);
        p.vertices = int(fill) + (kCircleSegments + 1) * stride;
        for (int i = 0; i < kCircleSegments; ++i)
        {
            int a = int(fill) + i * stride;
            int b = a + stride;
            if (fill)
                p.triangle(0, a, b);
            if (stroke)
            {
                a += int(fill);
                b += int(fill);
                p.triangle(a, b, b + 1);
                p.triangle(a, b + 1, a + 1);
            }
        }
        return p;
    }

    constexpr Shape fanShape(int steps)
    {
        assert(steps >= 1 && steps <= kHalfCircleSegments);
        return static_cast<Shape>(static_cast<int>(Shape::FirstFan) + steps - 1);
    }

    inline constexpr auto kPatterns = []
    {
        std::array<Pattern, static_cast<size_t>(Shape::FirstFan) + kHalfCircleSegments> patterns{
            rectPattern(true, false), rectPattern(false, true), rectPattern(true, true),
            circlePattern(true, false), circlePattern(false, true), circlePattern(true, true)
        };
        for (int steps = 1; steps <= kHalfCircleSegments; ++steps)
        {
            auto &p = patterns[static_cast<size_t>(fanShape(steps))];
            p.vertices = steps + 2;
            for (int i = 0; i < steps; ++i)
                p.triangle(0, i + 1, i + 2);
        }
        return patterns;
    }();
    inline constexpr size_t kMaxShapeVertices = circlePattern(true, true).vertices;
    static_assert(kMaxShapeVertices <= 256);

    class TrailMesh
    {
    public:
        using Color = std::array<uint8_t, 4>;
        struct Vertex
        {
            float x, y;
            Color color;
        };
        static_assert(sizeof(Vertex) == 12);

        struct Chunk
        {
            size_t firstVertex, firstIndex, indexCount;
        };

        void clear()
        {
            m_vertices.clear();
            m_shapes.clear();
        }

        void beginShape(Shape shape) { m_shapes.push_back(shape); }
        void add(float x, float y, Color color) { m_vertices.push_back({x, y, color}); }

        std::span<Vertex const> vertices() const { return m_vertices; }
        std::span<uint16_t const> indices() const { return m_indices; }
        std::span<Chunk const> chunks() const { return m_chunks; }

        // Only compare with the last submitted layout. Several physics ticks
        // may replace the vertex data before the next draw.
        bool prepareIndices()
        {
            if (m_shapes == m_cachedShapes)
                return false;

            m_cachedShapes = m_shapes;
            m_indices.clear();
            m_chunks.clear();
            size_t vertex = 0;
            for (auto shape : m_shapes)
            {
                auto const &p = kPatterns[static_cast<size_t>(shape)];
                // Keep each shape in one draw and avoid the 0xffff restart index.
                constexpr size_t maxVertices = std::numeric_limits<uint16_t>::max();
                if (m_chunks.empty() || vertex - m_chunks.back().firstVertex + p.vertices > maxVertices)
                    m_chunks.push_back({vertex, m_indices.size(), 0});
                auto &chunk = m_chunks.back();
                auto base = vertex - chunk.firstVertex;
                for (size_t i = 0; i < p.count; ++i)
                    m_indices.push_back(static_cast<uint16_t>(base + p.indices[i]));
                chunk.indexCount += p.count;
                vertex += p.vertices;
            }
            assert(vertex == m_vertices.size());
            return true;
        }

    private:
        std::vector<Vertex> m_vertices;
        std::vector<Shape> m_shapes, m_cachedShapes;
        std::vector<uint16_t> m_indices;
        std::vector<Chunk> m_chunks;
    };
}
