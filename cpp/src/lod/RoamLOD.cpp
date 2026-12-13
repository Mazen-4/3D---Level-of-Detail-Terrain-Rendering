// =============================================================================
//  RoamLOD.cpp   -  Owner: Role B      (plan Section 4.3, Fig. 4 and Fig. 5)
//
//  Split-only ROAM, rebuilt from scratch every frame:
//    build()   once:        root neighbour links + variance trees + one dynamic VBO
//    update()  every frame: reset the pool, grow each visible patch's tree
//    draw()    every frame: write every leaf triangle to the VBO, one draw call
//
//  Built in the 5 steps from the plan's "Tip for B":
//    1. one patch, split to a level        -> step handled by tessellate()
//    2. distance-only split rule           -> tessellate(), m_forceFull branch off
//    3. variance (roughness), precomputed  -> computeVariance() in build()
//    4. forced splits (no cracks in patch) -> split()
//    5. many patches, linked neighbours    -> m_rootTemplate in build()
// =============================================================================
#include "lod/RoamLOD.h"

#include <glad/glad.h>

#include <algorithm>   // std::min, std::max
#include <cmath>       // std::fabs, std::abs

#include "core/Camera.h"
#include "core/Settings.h"
#include "core/Shader.h"
#include "core/Stats.h"
#include "lod/TerrainVertex.h"
#include "terrain/TerrainGrid.h"

// --- Named constants (no magic numbers below) --------------------------------
static const int QUADS = TerrainGrid::CHUNK_QUADS;   // 128 quads per patch side

// Depth of the stored variance tree: 2^11 = 2048 entries per root triangle.
// Below this depth the recursion keeps the deepest stored ancestor's value, so
// near the camera the mesh can still refine down to single grid triangles.
static const int VARIANCE_DEPTH = 11;
static const int VARIANCE_NODES = 1 << VARIANCE_DEPTH;

// Safety cap on the whole terrain's ROAM mesh.  Splitting stops when the pool is
// full, so moving the sliders can never run out of memory or crash.
static const int MAX_TRIANGLES = 500000;
static const int MAX_NODES     = 2 * MAX_TRIANGLES;   // a tree with T leaves has < 2T nodes
static const int MAX_VERTICES  = 3 * MAX_TRIANGLES;   // 3 vertices per leaf triangle

// Turns the "LOD Distance" slider into ROAM's split threshold.  A triangle splits
// when  variance > threshold * distanceToCamera, so a BIGGER slider value (keep
// detail further away) must give a SMALLER threshold.  Tune this one number to
// make ROAM denser or sparser overall.
// Measured on test_1025 (height scale 200, LOD Distance 2.5): 1.0 never split at all
// (variance/distance peaks near 0.09), 0.01 -> ~22k triangles, 0.005 -> ~150-215k
// (about half of Chunked LOD, ~65 FPS), 0.0025 -> ~400-500k but under 30 FPS.
static const float ROAM_DETAIL = 0.005f;

// A triangle is "smallest" once its hypotenuse joins two neighbouring grid points:
// its midpoint would be a half-pixel, i.e. not a grid vertex, so we stop there.
static bool hypotenuseIsSmallest(int lx, int lz, int rx, int rz) {
    return std::abs(lx - rx) <= 1 && std::abs(lz - rz) <= 1;
}

// =============================================================================
//  build:  runs at start-up, and again whenever the Height Scale slider moves
//          (heights change, so the variance trees must be recomputed).
// =============================================================================
void RoamLOD::build(const TerrainGrid& grid) {
    releaseGpuBuffers();   // free the previous build's VAO/VBO (ignores id 0)

    m_grid          = &grid;
    m_chunksPerSide = grid.chunksPerSide();
    const int n     = m_chunksPerSide;
    m_rootCount     = 2 * n * n;

    // The node pool and the CPU vertex scratch are sized once for the worst case.
    m_pool.assign(MAX_NODES, TriNode{});
    m_vertices.reserve(MAX_VERTICES);

    // --- Root neighbour links (the same every frame, plan Fig. 5) ------------
    // Each patch is split along its diagonal into a "left" root (apex at the
    // top-left corner) and a "right" root (apex at the bottom-right).  They share
    // the diagonal, so they are each other's base neighbour.  Across a patch
    // border, a root links to the matching root of the next patch; that link is
    // what keeps the mesh watertight BETWEEN patches when they split differently.
    auto L = [n](int gx, int gz) { return 2 * (gz * n + gx);     };
    auto R = [n](int gx, int gz) { return 2 * (gz * n + gx) + 1; };

    m_rootTemplate.assign(m_rootCount, TriNode{});
    for (int gz = 0; gz < n; ++gz) {
        for (int gx = 0; gx < n; ++gx) {
            TriNode& tl = m_rootTemplate[L(gx, gz)];
            TriNode& tr = m_rootTemplate[R(gx, gz)];
            tl.base = R(gx, gz);
            tr.base = L(gx, gz);
            tl.leftNbr  = (gx > 0)     ? R(gx - 1, gz) : -1;   // west edge  <-> west patch's right root
            tl.rightNbr = (gz > 0)     ? R(gx, gz - 1) : -1;   // north edge <-> north patch's right root
            tr.leftNbr  = (gx < n - 1) ? L(gx + 1, gz) : -1;   // east edge  <-> east patch's left root
            tr.rightNbr = (gz < n - 1) ? L(gx, gz + 1) : -1;   // south edge <-> south patch's left root
        }
    }

    // --- Variance trees (roughness of every possible triangle), once ---------
    m_variance.assign((size_t)m_rootCount * VARIANCE_NODES, 0.0f);
    for (int gz = 0; gz < n; ++gz) {
        for (int gx = 0; gx < n; ++gx) {
            const int x0 = gx * QUADS, z0 = gz * QUADS;
            Pt tl{x0, z0}, tr{x0 + QUADS, z0}, bl{x0, z0 + QUADS}, br{x0 + QUADS, z0 + QUADS};
            computeVariance(L(gx, gz), tl, bl, tr, 1);   // left root:  apex TL, hypotenuse BL->TR
            computeVariance(R(gx, gz), br, tr, bl, 1);   // right root: apex BR, hypotenuse TR->BL
        }
    }

    // --- ONE dynamic vertex buffer, refilled every frame (plan 4.3) ----------
    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)MAX_VERTICES * sizeof(TerrainVertex),
                 nullptr, GL_DYNAMIC_DRAW);
    setTerrainVertexLayout();
    glBindVertexArray(0);
}

void RoamLOD::releaseGpuBuffers() {
    glDeleteVertexArrays(1, &m_vao);   // OpenGL ignores id 0, so this is safe the first time
    glDeleteBuffers(1, &m_vbo);
    m_vao = 0;
    m_vbo = 0;
}

// Variance of one triangle = how far the real terrain is from the flat triangle
// at the hypotenuse midpoint, OR the worst of its two children (plan 4.3).
// Stored heap-indexed: the children of node i are 2i and 2i+1.
void RoamLOD::computeVariance(int rootId, Pt apex, Pt left, Pt right, int node) {
    if (node >= VARIANCE_NODES) return;   // deeper than we store

    Pt center{ (left.x + right.x) / 2, (left.z + right.z) / 2 };
    float realH = m_grid->height(center.x, center.z);
    float flatH = 0.5f * (m_grid->height(left.x, left.z) + m_grid->height(right.x, right.z));
    float v = std::fabs(realH - flatH);

    if (!hypotenuseIsSmallest(left.x, left.z, right.x, right.z)) {
        computeVariance(rootId, center, apex, left,  2 * node);
        computeVariance(rootId, center, right, apex, 2 * node + 1);
        const float* base = &m_variance[(size_t)rootId * VARIANCE_NODES];
        if (2 * node     < VARIANCE_NODES) v = std::max(v, base[2 * node]);
        if (2 * node + 1 < VARIANCE_NODES) v = std::max(v, base[2 * node + 1]);
    }
    m_variance[(size_t)rootId * VARIANCE_NODES + node] = v;
}

// =============================================================================
//  The binary-triangle-tree machinery (fixed-size pool, reset every frame)
// =============================================================================

// Grabs two fresh, blank nodes from the pool.  Returns the first one's index,
// or -1 if the pool is full (then the caller stops splitting - the mesh is just
// a little coarser, never broken).
int RoamLOD::allocPair() {
    if (m_poolUsed + 2 > MAX_NODES) return -1;
    int i = m_poolUsed;
    m_poolUsed += 2;
    m_pool[i]     = TriNode{};
    m_pool[i + 1] = TriNode{};
    return i;
}

// Splits triangle t into two children (plan Fig. 5).  If t's base neighbour is
// coarser, we split IT first so the two always form a diamond and never leave a
// crack (T-junction).  This is the one rule that keeps ROAM watertight.
bool RoamLOD::split(int t) {
    if (m_pool[t].leftChild != -1) return true;   // already split

    // 1. Base neighbour not in a diamond with us (coarser)?  Split it first.
    int base = m_pool[t].base;
    if (base != -1 && m_pool[base].base != t) {
        if (!split(base)) return false;
    }

    // 2. Make the two children.
    int c = allocPair();
    if (c == -1) return false;
    const int lc = c, rc = c + 1;
    m_pool[t].leftChild  = lc;
    m_pool[t].rightChild = rc;

    // 3. Children inherit the parent's outer neighbours; they share an inner edge.
    m_pool[lc].base    = m_pool[t].leftNbr;
    m_pool[lc].leftNbr = rc;
    m_pool[rc].base     = m_pool[t].rightNbr;
    m_pool[rc].rightNbr = lc;

    // 4. Point our two outer neighbours at the correct new child.
    int ln = m_pool[t].leftNbr;
    if (ln != -1) {
        if      (m_pool[ln].base     == t) m_pool[ln].base     = lc;
        else if (m_pool[ln].leftNbr  == t) m_pool[ln].leftNbr  = lc;
        else if (m_pool[ln].rightNbr == t) m_pool[ln].rightNbr = lc;
    }
    int rn = m_pool[t].rightNbr;
    if (rn != -1) {
        if      (m_pool[rn].base     == t) m_pool[rn].base     = rc;
        else if (m_pool[rn].rightNbr == t) m_pool[rn].rightNbr = rc;
        else if (m_pool[rn].leftNbr  == t) m_pool[rn].leftNbr  = rc;
    }

    // 5. Stitch the diamond across our hypotenuse.  Re-read the base neighbour:
    //    the forced split in step 1 may have re-pointed it to one of its children.
    base = m_pool[t].base;
    if (base != -1) {
        if (m_pool[base].leftChild != -1) {      // base is split: link the four children
            int bl = m_pool[base].leftChild, br = m_pool[base].rightChild;
            m_pool[lc].rightNbr = br;
            m_pool[rc].leftNbr  = bl;
            m_pool[bl].rightNbr = rc;
            m_pool[br].leftNbr  = lc;
        } else {
            if (!split(base)) return false;      // force it; it will link back to us
        }
    } else {                                     // patch edge: no base neighbour
        m_pool[lc].rightNbr = -1;
        m_pool[rc].leftNbr  = -1;
    }
    return true;
}

// Grows triangle t where the terrain is rough and close to the camera.
// t's corners are (apex, left, right); the hypotenuse is left->right.
void RoamLOD::tessellate(int t, Pt apex, Pt left, Pt right, int node, int rootId,
                         float variance, int& patchTriangles) {
    if (hypotenuseIsSmallest(left.x, left.z, right.x, right.z)) return;  // finest reached
    if (m_poolUsed + 2 > MAX_NODES)      return;                         // pool nearly full
    if (patchTriangles >= m_triangleBudget) return;                      // "Max Triangles"

    Pt center{ (left.x + right.x) / 2, (left.z + right.z) / 2 };

    // Roughness at this node: the stored value inside the variance tree, else the
    // deepest stored ancestor's value passed down.
    float v = (node < VARIANCE_NODES) ? m_variance[(size_t)rootId * VARIANCE_NODES + node]
                                      : variance;

    if (!m_forceFull) {
        // Split rule (plan 4.3): variance / distance > threshold.
        glm::vec3 worldMid = m_grid->position(center.x, center.z);
        float dist = std::max(1.0f, glm::length(m_cameraPos - worldMid));
        if (v <= m_splitThreshold * dist) return;   // flat or far: stay coarse
    }

    if (!split(t)) return;
    ++patchTriangles;   // one split turns 1 triangle into 2 (net +1 leaf)

    // Children keep the same (apex, left, right) ordering as the split topology.
    tessellate(m_pool[t].leftChild,  center, apex,  left,  2 * node,     rootId, v, patchTriangles);
    tessellate(m_pool[t].rightChild, center, right, apex,  2 * node + 1, rootId, v, patchTriangles);
}

// Walks a tree and writes 3 world-space vertices for every leaf triangle.
void RoamLOD::emitLeaves(int t, Pt apex, Pt left, Pt right) {
    if (m_pool[t].leftChild == -1) {                       // leaf: output the triangle
        if (m_vertices.size() + 3 > (size_t)MAX_VERTICES) return;
        const Pt corners[3] = { apex, left, right };
        for (const Pt& p : corners) {
            TerrainVertex v;
            v.position = m_grid->position(p.x, p.z);
            v.normal   = m_grid->normal(p.x, p.z);
            m_vertices.push_back(v);
        }
        return;
    }
    Pt center{ (left.x + right.x) / 2, (left.z + right.z) / 2 };
    emitLeaves(m_pool[t].leftChild,  center, apex,  left);
    emitLeaves(m_pool[t].rightChild, center, right, apex);
}

// =============================================================================
//  update:  throw last frame's mesh away and grow it again for this camera
// =============================================================================
void RoamLOD::update(const Camera& camera, const Settings& settings,
                     const std::vector<Chunk*>& visible) {
    const int n = m_chunksPerSide;

    // 1. Reset the pool to just the roots, with their neighbour links restored.
    for (int i = 0; i < m_rootCount; ++i)
        m_pool[i] = m_rootTemplate[i];
    m_poolUsed = m_rootCount;

    // 2. Cache this frame's split settings.
    m_cameraPos      = camera.position;
    m_triangleBudget = settings.maxTrianglesPerChunk;
    m_forceFull      = !settings.lodEnabled;                       // "Enable LOD" off = brute force
    float lodDistance = std::max(0.1f, settings.lodDistance);
    m_splitThreshold = ROAM_DETAIL / lodDistance;                  // bigger slider -> smaller threshold

    // 3. Grow each VISIBLE patch's two trees.  Forced splits may reach into the
    //    hidden patches next door; that is fine and keeps the seams watertight.
    for (const Chunk* c : visible) {
        const int x0 = c->gx * QUADS, z0 = c->gz * QUADS;
        Pt tl{x0, z0}, tr{x0 + QUADS, z0}, bl{x0, z0 + QUADS}, br{x0 + QUADS, z0 + QUADS};
        const int lRoot = 2 * (c->gz * n + c->gx);
        const int rRoot = lRoot + 1;
        int patchTriangles = 2;   // the two root triangles
        tessellate(lRoot, tl, bl, tr, 1, lRoot, m_variance[(size_t)lRoot * VARIANCE_NODES + 1], patchTriangles);
        tessellate(rRoot, br, tr, bl, 1, rRoot, m_variance[(size_t)rRoot * VARIANCE_NODES + 1], patchTriangles);
    }
}

// =============================================================================
//  draw:  collect leaves -> one glBufferSubData upload -> one glDrawArrays
// =============================================================================
void RoamLOD::draw(Shader& shader, const std::vector<Chunk*>& visible, Stats& stats) {
    const int n = m_chunksPerSide;

    m_vertices.clear();
    for (const Chunk* c : visible) {
        const int x0 = c->gx * QUADS, z0 = c->gz * QUADS;
        Pt tl{x0, z0}, tr{x0 + QUADS, z0}, bl{x0, z0 + QUADS}, br{x0 + QUADS, z0 + QUADS};
        const int lRoot = 2 * (c->gz * n + c->gx);
        emitLeaves(lRoot,     tl, bl, tr);
        emitLeaves(lRoot + 1, br, tr, bl);
    }

    const int vertexCount = (int)m_vertices.size();
    if (vertexCount == 0) return;

    // ROAM reuses Role A's terrain shader (already active, uniforms already set).
    // The only uniform we touch is uLod, which picks the colour in the "LOD
    // colours" debug view; ROAM has no per-chunk LOD, so we use the finest.
    shader.setInt("uLod", 3);

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    (GLsizeiptr)vertexCount * sizeof(TerrainVertex), m_vertices.data());
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    glBindVertexArray(0);

    stats.triangles += vertexCount / 3;
    stats.drawCalls += 1;
}
