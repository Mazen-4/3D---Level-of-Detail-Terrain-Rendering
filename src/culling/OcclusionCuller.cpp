// =============================================================================
//  OcclusionCuller.cpp   -  Owner: Role C
//
//  GPU occlusion queries on each chunk's bounding box.  The CPU never waits:
//  each chunk keeps its latest answer until a newer one is ready.
// =============================================================================
#include "culling/OcclusionCuller.h"
#include "core/Camera.h"
#include "core/Paths.h"
#include "terrain/TerrainGrid.h"

#include <glad/glad.h>

void OcclusionCuller::init(const TerrainGrid& grid) {
    m_perSide = grid.chunksPerSide();
    const int count = m_perSide * m_perSide;
    m_queries.assign(count, 0);
    m_pending.assign(count, false);
    m_occluded.assign(count, false);
    m_cameraInside.assign(count, false);
    glGenQueries(count, m_queries.data());

    m_shader.load(projectPath("shaders/lines.vert"), projectPath("shaders/lines.frag"));

    // Unit cube: 8 corners, 12 triangles.
    const float corners[8 * 3] = {
        0,0,0,  1,0,0,  1,1,0,  0,1,0,    // z = 0
        0,0,1,  1,0,1,  1,1,1,  0,1,1,    // z = 1
    };
    const unsigned char tris[36] = {
        0,1,2, 0,2,3,   4,6,5, 4,7,6,     // back, front
        0,4,5, 0,5,1,   3,2,6, 3,6,7,     // bottom, top
        0,3,7, 0,7,4,   1,5,6, 1,6,2,     // left, right
    };
    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glGenBuffers(1, &m_ebo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(tris), tris, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glBindVertexArray(0);
}

std::vector<Chunk*> OcclusionCuller::cull(const std::vector<Chunk*>& chunks) {
    std::vector<Chunk*> visible;
    visible.reserve(chunks.size());
    for (Chunk* chunk : chunks) {
        const int i = index(*chunk);
        const bool occluded = m_occluded[i] && !m_cameraInside[i];
        chunk->occludedLastFrame = occluded;
        if (!occluded)
            visible.push_back(chunk);
    }
    return visible;
}

void OcclusionCuller::issueQueries(const std::vector<Chunk*>& chunks, const Camera& camera) {
    // 1. Collect every answer the GPU has finished (never wait for one that isn't).
    for (Chunk* chunk : chunks) {
        const int i = index(*chunk);
        if (!m_pending[i])
            continue;
        GLuint available = 0;
        glGetQueryObjectuiv(m_queries[i], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
            continue;                  // still on its way: keep the previous answer
        GLuint anyPassed = 1;
        glGetQueryObjectuiv(m_queries[i], GL_QUERY_RESULT, &anyPassed);
        m_occluded[i] = (anyPassed == 0);
        m_pending[i]  = false;
    }

    // 2. Draw the boxes invisibly: depth TEST on, but no colour or depth WRITES.
    GLint polygonMode[2];
    glGetIntegerv(GL_POLYGON_MODE, polygonMode);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);   // wireframe boxes would cover too few pixels
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);

    m_shader.use();
    m_shader.setMat4("uViewProj", camera.viewProjection());
    m_shader.setVec3("uColour", glm::vec3(1.0f));
    glBindVertexArray(m_vao);

    // A box around the camera gets clipped by the near plane and may report 0 pixels,
    // so chunks the camera is in (or very close to) are always treated as visible.
    const glm::vec3 margin(camera.nearPlane * 2.0f);

    for (Chunk* chunk : chunks) {
        const int i = index(*chunk);
        const glm::vec3 lo = chunk->boxMin - margin, hi = chunk->boxMax + margin;
        const glm::vec3& p = camera.position;
        m_cameraInside[i] = p.x >= lo.x && p.y >= lo.y && p.z >= lo.z &&
                            p.x <= hi.x && p.y <= hi.y && p.z <= hi.z;
        if (m_cameraInside[i] || m_pending[i])
            continue;                  // no query needed, or the last one isn't answered yet

        m_shader.setVec3("uOffset", chunk->boxMin);
        m_shader.setVec3("uScale",  chunk->boxMax - chunk->boxMin);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, m_queries[i]);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_BYTE, nullptr);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        m_pending[i] = true;
    }

    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, polygonMode[0]);
}
