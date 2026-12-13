// =============================================================================
//  DebugDraw.cpp   -  Owner: Role C
//
//  When Freeze Culling is on, draws on top of the terrain:
//    * every chunk's bounding box, coloured by what culling did with it
//    * the frozen culling camera's frustum (yellow)
// =============================================================================
#include "ui/DebugDraw.h"
#include "core/Camera.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "culling/Frustum.h"
#include "terrain/TerrainGrid.h"

#include <algorithm>
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

static const glm::vec3 COLOUR_VISIBLE  (0.2f, 1.0f, 0.2f);   // green: drawn
static const glm::vec3 COLOUR_FRUSTUM  (0.6f, 0.6f, 0.6f);   // grey: outside the view
static const glm::vec3 COLOUR_OCCLUDED (0.3f, 0.3f, 0.3f);   // dark grey: hidden behind terrain
static const glm::vec3 COLOUR_CAMERA   (1.0f, 0.9f, 0.1f);   // yellow: frozen frustum

void DebugDraw::init() {
    m_shader.load(projectPath("shaders/lines.vert"), projectPath("shaders/lines.frag"));

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glBindVertexArray(0);
}

void DebugDraw::addBoxEdges(const glm::vec3 c[8], std::vector<glm::vec3>& out) {
    // Two corners share an edge when their indices differ in exactly one bit.
    for (int a = 0; a < 8; ++a)
        for (int bit = 1; bit < 8; bit <<= 1)
            if (!(a & bit)) {
                out.push_back(c[a]);
                out.push_back(c[a | bit]);
            }
}

void DebugDraw::draw(const Settings& settings, const TerrainGrid& grid,
                     const Camera& cullCamera, const Camera& viewCamera) {
    if (!settings.freezeCulling)
        return;

    // Same test the frame loop used, so the colours match what was really culled.
    Frustum frustum;
    frustum.extractPlanes(cullCamera.viewProjection());

    // One list of line vertices per colour, drawn as one range each.
    std::vector<glm::vec3> visible, culled, occluded, camera;
    const int n = grid.chunksPerSide();
    for (int gz = 0; gz < n; ++gz)
        for (int gx = 0; gx < n; ++gx) {
            const Chunk& chunk = grid.chunk(gx, gz);
            glm::vec3 corners[8];
            for (int i = 0; i < 8; ++i)
                corners[i] = glm::vec3((i & 1) ? chunk.boxMax.x : chunk.boxMin.x,
                                       (i & 2) ? chunk.boxMax.y : chunk.boxMin.y,
                                       (i & 4) ? chunk.boxMax.z : chunk.boxMin.z);

            if (settings.frustumCulling && frustum.isBoxOutside(chunk.boxMin, chunk.boxMax))
                addBoxEdges(corners, culled);
            else if (settings.occlusionCulling && chunk.occludedLastFrame)
                addBoxEdges(corners, occluded);
            else
                addBoxEdges(corners, visible);
        }

    // Frustum corners: un-project the 8 corners of the NDC cube (-1..1).
    // The far plane is pulled in to the terrain's size, otherwise the lines run off for kilometres.
    const float farDraw = std::min(cullCamera.farPlane, (float)grid.size() * 1.5f);
    const glm::mat4 proj = glm::perspective(glm::radians(cullCamera.fovDegrees), cullCamera.aspectRatio,
                                            cullCamera.nearPlane, farDraw);
    const glm::mat4 inv = glm::inverse(proj * cullCamera.view());
    glm::vec3 fc[8];
    for (int i = 0; i < 8; ++i) {
        const glm::vec4 ndc((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f, 1.0f);
        const glm::vec4 w = inv * ndc;
        fc[i] = glm::vec3(w) / w.w;
    }
    addBoxEdges(fc, camera);

    // Upload everything in one buffer, remembering where each colour starts.
    std::vector<glm::vec3> all;
    all.reserve(visible.size() + culled.size() + occluded.size() + camera.size());
    struct Range { glm::vec3 colour; GLint first; GLsizei count; };
    std::vector<Range> ranges;
    for (auto [list, colour] : { std::pair{&visible, COLOUR_VISIBLE}, std::pair{&culled, COLOUR_FRUSTUM},
                                 std::pair{&occluded, COLOUR_OCCLUDED}, std::pair{&camera, COLOUR_CAMERA} }) {
        ranges.push_back({ colour, (GLint)all.size(), (GLsizei)list->size() });
        all.insert(all.end(), list->begin(), list->end());
    }

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, all.size() * sizeof(glm::vec3), all.data(), GL_STREAM_DRAW);

    m_shader.use();
    m_shader.setMat4("uViewProj", viewCamera.viewProjection());
    m_shader.setVec3("uOffset", glm::vec3(0.0f));
    m_shader.setVec3("uScale",  glm::vec3(1.0f));

    // Draw on top of the terrain, so boxes behind mountains are still visible.
    glDisable(GL_DEPTH_TEST);
    for (const Range& r : ranges) {
        if (r.count == 0) continue;
        m_shader.setVec3("uColour", r.colour);
        glDrawArrays(GL_LINES, r.first, r.count);
    }
    glEnable(GL_DEPTH_TEST);
    glBindVertexArray(0);
}
