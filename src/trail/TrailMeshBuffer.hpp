#pragma once

#include "TrailMesh.hpp"
#include <Geode/Geode.hpp>

namespace hitboxtrail::trailgeometry
{
    class TrailMeshBuffer
    {
    public:
        TrailMeshBuffer() = default;
        TrailMeshBuffer(TrailMeshBuffer const &) = delete;
        TrailMeshBuffer &operator=(TrailMeshBuffer const &) = delete;

        ~TrailMeshBuffer()
        {
            if (m_buffers[0])
                glDeleteBuffers(2, m_buffers);
        }

        void invalidate() { m_dirty = true; }

        void contextLost()
        {
            // Names in the old context may already refer to unrelated objects.
            m_buffers[0] = m_buffers[1] = 0;
        }

        // The caller binds the node shader, blend mode and position/color attributes.
        void draw(TrailMesh &mesh)
        {
            using Vertex = TrailMesh::Vertex;
            if (mesh.vertices().empty())
                return;

            bool create = !m_buffers[0];
            if (create)
                glGenBuffers(2, m_buffers);

            glBindBuffer(GL_ARRAY_BUFFER, m_buffers[0]);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_buffers[1]);
            if (m_dirty || create)
            {
                glBufferData(GL_ARRAY_BUFFER, mesh.vertices().size_bytes(), mesh.vertices().data(), GL_STREAM_DRAW);
                bool changed = mesh.prepareIndices();
                if (changed || create)
                    glBufferData(GL_ELEMENT_ARRAY_BUFFER, mesh.indices().size_bytes(), mesh.indices().data(),
                                 GL_STATIC_DRAW);
                m_dirty = false;
            }

            for (auto const &chunk : mesh.chunks())
            {
                auto offset = chunk.firstVertex * sizeof(Vertex);
                glVertexAttribPointer(cocos2d::kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                      reinterpret_cast<void const *>(offset));
                glVertexAttribPointer(cocos2d::kCCVertexAttrib_Color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                                      reinterpret_cast<void const *>(offset + offsetof(Vertex, color)));
                glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(chunk.indexCount), GL_UNSIGNED_SHORT,
                               reinterpret_cast<void const *>(chunk.firstIndex * sizeof(uint16_t)));
            }
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }

    private:
        GLuint m_buffers[2]{};
        bool m_dirty = true;
    };
}
