// =============================================================================
//  GpuRoamLOD.cpp   -  Owner: Role C   (experiment: ROAM with the splitting on the GPU)
//  See GpuRoamLOD.h for the idea, shaders/roam_gpu_split.geom for the split rule.
// =============================================================================
#include "lod/GpuRoamLOD.h"

#include <glad/glad.h>

#include <algorithm>   // std::max
#include <cmath>       // std::fabs
#include <cstdio>      // std::printf
#include <fstream>
#include <sstream>
#include <string>

#include "core/Camera.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Shader.h"
#include "core/Stats.h"
#include "terrain/TerrainGrid.h"

// --- Named constants ----------------------------------------------------------
static const int QUADS = TerrainGrid::CHUNK_QUADS;   // 128 quads per chunk side

// Split threshold t = GPU_ROAM_DETAIL / LOD Distance (same idea as RoamLOD's
// ROAM_DETAIL).  Tuned so both ROAMs draw about as many triangles on the same
// benchmark flight, for a fair comparison.  Measured on test_1025 (height scale
// 200, LOD Distance 2.5): 0.005 -> ~57k triangles, 0.002 -> ~170k (CPU ROAM:
// ~178k), 0.001 -> ~314k, 0.0006 -> ~455k.  It needs a smaller constant than the
// CPU version because RoamLOD reuses a coarser triangle's (bigger) error below
// the depth it stores, while this one has an exact error for every grid point.
static const float GPU_ROAM_DETAIL = 0.002f;

// Room in each ping-pong buffer.  If a pass would overflow it, refining stops
// and the last complete mesh is drawn, so a huge LOD Distance can't break it.
static const int MAX_TRIANGLES   = 2000000;
static const int TRIANGLE_INTS   = 6;                          // apex, left, right: 3 x ivec2
static const int TRIANGLE_BYTES  = TRIANGLE_INTS * sizeof(int);
static const int MAX_PASSES      = 2 * 7 + 2;                  // 14 halvings from root to finest (+ spare)

struct GridPt { int x, z; };

static GridPt midpoint(GridPt a, GridPt b) { return { (a.x + b.x) / 2, (a.z + b.z) / 2 }; }

// Same test as RoamLOD: the long edge joins two neighbouring grid points.
static bool hypotenuseIsSmallest(GridPt l, GridPt r) {
    return std::abs(l.x - r.x) <= 1 && std::abs(l.z - r.z) <= 1;
}

// =============================================================================
//  Shader loading (vertex + geometry [+ fragment]; Shader::load only does 2 stages)
// =============================================================================
static std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

static unsigned int compileStage(GLenum type, const std::string& file) {
    const std::string source = readFile(projectPath(file));
    const char* src = source.c_str();
    unsigned int id = glCreateShader(type);
    glShaderSource(id, 1, &src, nullptr);
    glCompileShader(id);
    int ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(id, sizeof(log), nullptr, log);
        std::printf("[GpuRoam] %s failed to compile:\n%s\n", file.c_str(), log);
    }
    return id;
}

// Links the stages.  If 'captured' is given, those outputs are written to a
// buffer by transform feedback (must be named before linking).
static unsigned int linkProgram(const std::vector<unsigned int>& stages,
                                const std::vector<const char*>& captured = {}) {
    unsigned int program = glCreateProgram();
    for (unsigned int s : stages) glAttachShader(program, s);
    if (!captured.empty())
        glTransformFeedbackVaryings(program, (GLsizei)captured.size(), captured.data(), GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(program);
    int ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        std::printf("[GpuRoam] link failed:\n%s\n", log);
        glDeleteProgram(program);
        program = 0;
    }
    for (unsigned int s : stages) glDeleteShader(s);
    return program;
}

bool GpuRoamLOD::loadPrograms() {
    if (m_splitProgram && m_drawProgram) return true;
    m_splitProgram = linkProgram({ compileStage(GL_VERTEX_SHADER,   "shaders/roam_gpu_split.vert"),
                                   compileStage(GL_GEOMETRY_SHADER, "shaders/roam_gpu_split.geom") },
                                 { "tfApex", "tfLeft", "tfRight" });
    m_drawProgram  = linkProgram({ compileStage(GL_VERTEX_SHADER,   "shaders/roam_gpu_split.vert"),
                                   compileStage(GL_GEOMETRY_SHADER, "shaders/roam_gpu_draw.geom"),
                                   compileStage(GL_FRAGMENT_SHADER, "shaders/terrain.frag") });
    return m_splitProgram && m_drawProgram;
}

// =============================================================================
//  build: textures + saturated errors (start-up, and when the height scale changes)
// =============================================================================

// Visits every triangle exactly 'target' halvings below the two roots of every
// chunk and calls fn(apex, left, right) on it.
template <typename Fn>
static void visitDepth(int depth, int target, GridPt a, GridPt l, GridPt r, Fn& fn) {
    if (depth == target) { fn(a, l, r); return; }
    if (hypotenuseIsSmallest(l, r)) return;
    GridPt m = midpoint(l, r);
    visitDepth(depth + 1, target, m, a, l, fn);
    visitDepth(depth + 1, target, m, r, a, fn);
}

// For every grid point M that is the middle of some triangle's long edge:
//   e(M) = max( own error at M, e of M's children )
//   r(M) = max( |M - C| + r(C) over M's children C )
// "Children" = the middles of the long edges of the two halves of each triangle
// split at M.  Filled from the finest level up, so a child is final before its
// parents read it.  (Lindstrom & Pascucci, "Visualization of large terrains made easy", 2001)
void GpuRoamLOD::computeSaturatedErrors(const TerrainGrid& grid, std::vector<float>& data) {
    const int n = m_size;
    auto at = [&](GridPt p) { return (size_t)(p.z * n + p.x) * 4; };
    auto world = [&](GridPt p) { return glm::vec3((float)p.x, grid.height(p.x, p.z), (float)p.z); };

    auto saturate = [&](GridPt a, GridPt l, GridPt r) {
        if (hypotenuseIsSmallest(l, r)) return;
        const GridPt m = midpoint(l, r);
        float& e = data[at(m) + 1];
        float& rad = data[at(m) + 2];
        e = std::max(e, std::fabs(grid.height(m.x, m.z) - 0.5f * (grid.height(l.x, l.z) + grid.height(r.x, r.z))));
        const GridPt halves[2][2] = { { a, l }, { r, a } };   // long edges of the two halves
        for (const auto& edge : halves) {
            if (hypotenuseIsSmallest(edge[0], edge[1])) continue;
            const GridPt c = midpoint(edge[0], edge[1]);
            e   = std::max(e, data[at(c) + 1]);
            rad = std::max(rad, glm::length(world(m) - world(c)) + data[at(c) + 2]);
        }
    };

    // Deepest level that still has a middle point: 14 halvings from a 128-quad
    // root to single grid triangles, the last of which have no middle.
    int maxDepth = 0;
    for (int q = QUADS; q > 1; q /= 2) maxDepth += 2;
    maxDepth -= 1;

    for (int depth = maxDepth; depth >= 0; --depth) {
        for (int gz = 0; gz < m_chunksPerSide; ++gz) {
            for (int gx = 0; gx < m_chunksPerSide; ++gx) {
                const int x0 = gx * QUADS, z0 = gz * QUADS;
                GridPt tl{x0, z0}, tr{x0 + QUADS, z0}, bl{x0, z0 + QUADS}, br{x0 + QUADS, z0 + QUADS};
                visitDepth(0, depth, tl, bl, tr, saturate);   // same roots as RoamLOD
                visitDepth(0, depth, br, tr, bl, saturate);
            }
        }
    }
}

void GpuRoamLOD::release() {
    glDeleteTextures(1, &m_dataTexture);
    glDeleteTextures(1, &m_normalTexture);
    glDeleteBuffers(2, m_buffers);
    glDeleteVertexArrays(2, m_vaos);
    glDeleteQueries(2, m_queries);
    m_dataTexture = m_normalTexture = 0;
    m_buffers[0] = m_buffers[1] = m_vaos[0] = m_vaos[1] = m_queries[0] = m_queries[1] = 0;
}

void GpuRoamLOD::build(const TerrainGrid& grid) {
    release();
    loadPrograms();

    m_size          = grid.size();
    m_chunksPerSide = grid.chunksPerSide();
    const int n     = m_size;

    // 1. Per grid point: height, saturated error, radius (RGBA) and normal (RGB).
    std::vector<float> data((size_t)n * n * 4, 0.0f);
    std::vector<float> normals((size_t)n * n * 3);
    for (int z = 0; z < n; ++z) {
        for (int x = 0; x < n; ++x) {
            const size_t i = (size_t)z * n + x;
            data[i * 4] = grid.height(x, z);
            const glm::vec3 nrm = grid.normal(x, z);
            normals[i * 3] = nrm.x; normals[i * 3 + 1] = nrm.y; normals[i * 3 + 2] = nrm.z;
        }
    }
    computeSaturatedErrors(grid, data);

    // 2. Textures, read with texelFetch (exact grid points, no filtering).
    auto makeTexture = [&](unsigned int& tex, GLint internal, GLenum format, const float* pixels) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);   // no mipmaps needed
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, internal, n, n, 0, format, GL_FLOAT, pixels);
    };
    makeTexture(m_dataTexture,   GL_RGBA32F, GL_RGBA, data.data());
    makeTexture(m_normalTexture, GL_RGB32F,  GL_RGB,  normals.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    // 3. Two triangle buffers (ping-pong) and a VAO to read each as 3 ivec2 per triangle.
    glGenBuffers(2, m_buffers);
    glGenVertexArrays(2, m_vaos);
    for (int b = 0; b < 2; ++b) {
        glBindVertexArray(m_vaos[b]);
        glBindBuffer(GL_ARRAY_BUFFER, m_buffers[b]);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)MAX_TRIANGLES * TRIANGLE_BYTES, nullptr, GL_DYNAMIC_COPY);
        for (int a = 0; a < 3; ++a) {
            glEnableVertexAttribArray(a);
            glVertexAttribIPointer(a, 2, GL_INT, TRIANGLE_BYTES, (void*)(size_t)(a * 2 * sizeof(int)));
        }
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glGenQueries(2, m_queries);
}

// =============================================================================
//  update: refine on the GPU, ~14 passes of split-or-keep
// =============================================================================
void GpuRoamLOD::update(const Camera& camera, const Settings& settings,
                        const std::vector<Chunk*>& visible) {
    m_triangleCount = 0;
    if (!m_splitProgram || visible.empty()) return;

    // 1. Two root triangles per visible chunk (same corners as RoamLOD).
    m_roots.clear();
    for (const Chunk* c : visible) {
        const int x0 = c->gx * QUADS, z0 = c->gz * QUADS, x1 = x0 + QUADS, z1 = z0 + QUADS;
        m_roots.insert(m_roots.end(), { x0, z0,  x0, z1,  x1, z0 });   // apex tl, left bl, right tr
        m_roots.insert(m_roots.end(), { x1, z1,  x1, z0,  x0, z1 });   // apex br, left tr, right bl
    }
    int count = (int)m_roots.size() / TRIANGLE_INTS;
    glBindBuffer(GL_ARRAY_BUFFER, m_buffers[0]);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)m_roots.size() * sizeof(int), m_roots.data());
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // 2. Split rule uniforms.  "Enable LOD" off = brute force: split everything.
    const float lodDistance = std::max(0.1f, settings.lodDistance);
    const float threshold   = settings.lodEnabled ? GPU_ROAM_DETAIL / lodDistance : -1.0f;
    glUseProgram(m_splitProgram);
    glUniform1i(glGetUniformLocation(m_splitProgram, "uData"), 0);
    glUniform3fv(glGetUniformLocation(m_splitProgram, "uCameraPos"), 1, &camera.position.x);
    glUniform1f(glGetUniformLocation(m_splitProgram, "uThreshold"), threshold);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_dataTexture);

    // 3. Ping-pong passes.  Nothing is drawn: the rasterizer is switched off and
    //    the geometry shader's output goes into the other buffer.
    glEnable(GL_RASTERIZER_DISCARD);
    int src = 0;
    for (int pass = 0; pass < MAX_PASSES; ++pass) {
        const int dst = 1 - src;
        glBindVertexArray(m_vaos[src]);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, m_buffers[dst]);
        glBeginQuery(GL_PRIMITIVES_GENERATED, m_queries[0]);
        glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, m_queries[1]);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS, 0, count);
        glEndTransformFeedback();
        glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
        glEndQuery(GL_PRIMITIVES_GENERATED);

        // Reading the counts waits for the GPU; the next pass needs them anyway.
        GLuint generated = 0, written = 0;
        glGetQueryObjectuiv(m_queries[0], GL_QUERY_RESULT, &generated);
        glGetQueryObjectuiv(m_queries[1], GL_QUERY_RESULT, &written);
        if (generated > written) break;           // buffer full: keep the last complete mesh
        src = dst;
        if ((int)written == count) break;          // nothing split: finished
        count = (int)written;
    }
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glDisable(GL_RASTERIZER_DISCARD);
    glBindVertexArray(0);

    m_current       = src;
    m_triangleCount = count;
}

// =============================================================================
//  draw: one draw call, Role A's terrain.frag does the colouring
// =============================================================================

// The terrain shader's uniforms were just set by main.cpp; copy them across so
// GPU ROAM is lit, fogged and coloured exactly like the other two methods.
static void copyTerrainUniforms(unsigned int from, unsigned int to) {
    float v[16];
    int   i = 0;
    for (const char* name : { "uHeightScale", "uFogStart", "uFogEnd" }) {
        glGetUniformfv(from, glGetUniformLocation(from, name), v);
        glUniform1f(glGetUniformLocation(to, name), v[0]);
    }
    for (const char* name : { "uSunDirection", "uCameraPos", "uFogColour" }) {
        glGetUniformfv(from, glGetUniformLocation(from, name), v);
        glUniform3fv(glGetUniformLocation(to, name), 1, v);
    }
    glGetUniformfv(from, glGetUniformLocation(from, "uViewProj"), v);
    glUniformMatrix4fv(glGetUniformLocation(to, "uViewProj"), 1, GL_FALSE, v);
    glGetUniformiv(from, glGetUniformLocation(from, "uDebugMode"), &i);
    glUniform1i(glGetUniformLocation(to, "uDebugMode"), i);
}

void GpuRoamLOD::draw(Shader& shader, const std::vector<Chunk*>& /*visible*/, Stats& stats) {
    if (m_triangleCount == 0 || !m_drawProgram) return;

    glUseProgram(m_drawProgram);
    copyTerrainUniforms(shader.id, m_drawProgram);
    glUniform1i(glGetUniformLocation(m_drawProgram, "uLod"), 3);   // no per-chunk LOD: finest colour
    glUniform1i(glGetUniformLocation(m_drawProgram, "uData"), 0);
    glUniform1i(glGetUniformLocation(m_drawProgram, "uNormals"), 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_dataTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_normalTexture);

    glBindVertexArray(m_vaos[m_current]);
    glDrawArrays(GL_POINTS, 0, m_triangleCount);   // each point becomes one triangle
    glBindVertexArray(0);

    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(shader.id);

    stats.triangles += m_triangleCount;
    stats.drawCalls += 1;
}
