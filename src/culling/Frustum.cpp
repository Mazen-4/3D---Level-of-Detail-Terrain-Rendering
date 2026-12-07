// =============================================================================
//  Frustum.cpp   -  Owner: Role C
//
//  Gribb & Hartmann plane extraction + positive-vertex box test.
// =============================================================================
#include "culling/Frustum.h"
#include "core/Camera.h"

std::vector<Chunk*> Frustum::cull(const std::vector<Chunk*>& chunks, const Camera& camera) {
    extractPlanes(camera.viewProjection());

    std::vector<Chunk*> visible;
    visible.reserve(chunks.size());
    for (Chunk* chunk : chunks)
        if (!isBoxOutside(chunk->boxMin, chunk->boxMax))
            visible.push_back(chunk);
    return visible;
}

void Frustum::extractPlanes(const glm::mat4& m) {
    // GLM is column-major: m[col][row].  Row i of the matrix is (m[0][i], m[1][i], m[2][i], m[3][i]).
    auto row = [&](int i) { return glm::vec4(m[0][i], m[1][i], m[2][i], m[3][i]); };
    const glm::vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);

    // A clip-space point is inside when -w <= x,y,z <= w (OpenGL), e.g. left: x + w >= 0.
    const glm::vec4 eq[6] = {
        r3 + r0,   // left
        r3 - r0,   // right
        r3 + r1,   // bottom
        r3 - r1,   // top
        r3 + r2,   // near
        r3 - r2,   // far
    };

    for (int i = 0; i < 6; ++i) {
        const float len = glm::length(glm::vec3(eq[i]));
        m_planes[i].normal = glm::vec3(eq[i]) / len;
        m_planes[i].d      = eq[i].w / len;
    }
}

bool Frustum::isBoxOutside(const glm::vec3& boxMin, const glm::vec3& boxMax) const {
    for (const Plane& p : m_planes) {
        // Positive vertex: the box corner furthest along the plane's normal.
        const glm::vec3 pv(p.normal.x >= 0.0f ? boxMax.x : boxMin.x,
                           p.normal.y >= 0.0f ? boxMax.y : boxMin.y,
                           p.normal.z >= 0.0f ? boxMax.z : boxMin.z);
        if (glm::dot(p.normal, pv) + p.d < 0.0f)
            return true;   // even the most-inside corner is behind this plane
    }
    return false;
}
