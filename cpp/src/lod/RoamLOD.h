#pragma once
// =============================================================================
//  RoamLOD  -  LOD method 2: ROAM, split-only version (plan Section 4.3, Fig. 4, Fig. 5).
//
//  Owner: Role B.
//
//  The idea: start every frame with 2 triangles per chunk ("patch") and keep
//  splitting triangles where the terrain is rough and close to the camera.
//  The mesh is thrown away and rebuilt from scratch every frame (simple version).
//
//  Everything is stored as an INDEX into one flat node pool (-1 = none), so a
//  frame reset is just "set the pool size back to the roots".  No new/delete.
// =============================================================================
#include <vector>
#include <glm/glm.hpp>
#include "lod/TerrainLOD.h"
#include "lod/TerrainVertex.h"   // the vertex format the terrain shader expects

class RoamLOD : public TerrainLOD {
public:
    void build(const TerrainGrid& grid) override;
    void update(const Camera& camera, const Settings& settings,
                const std::vector<Chunk*>& visible) override;
    void draw(Shader& shader, const std::vector<Chunk*>& visible, Stats& stats) override;

private:
    // One triangle node.  Three neighbours (plan Section 4.3): 'base' is across the
    // hypotenuse (our diamond partner); leftNbr/rightNbr are across the two legs.
    struct TriNode {
        int leftChild  = -1;
        int rightChild = -1;
        int base       = -1;   // neighbour across the hypotenuse
        int leftNbr    = -1;   // neighbour across the apex->left edge
        int rightNbr   = -1;   // neighbour across the apex->right edge
    };

    // A corner of a triangle, in heightmap grid coordinates (always integers,
    // because the patch size is a power of two, so every midpoint is a grid point).
    struct Pt { int x = 0, z = 0; };

    // --- made once in build(), reused every frame ----------------------------
    void computeVariance(int rootId, Pt apex, Pt left, Pt right, int node);
    void releaseGpuBuffers();

    const TerrainGrid* m_grid = nullptr;   // ROAM reads heights/normals every frame
    int   m_chunksPerSide = 0;
    int   m_rootCount     = 0;             // 2 root triangles per patch
    std::vector<TriNode> m_rootTemplate;   // the roots' fixed neighbour links
    std::vector<float>   m_variance;       // m_rootCount * VARIANCE_NODES, heap-indexed per root

    // --- the node pool, reset and regrown every frame ------------------------
    std::vector<TriNode> m_pool;
    int m_poolUsed = 0;

    int  allocPair();                      // grabs 2 fresh nodes, or -1 if the pool is full
    bool split(int t);                     // splits t (and forces its base neighbour, see Fig. 5)
    void tessellate(int t, Pt apex, Pt left, Pt right, int node, int rootId,
                    float variance, int& patchTriangles);
    void emitLeaves(int t, Pt apex, Pt left, Pt right);

    // --- cached each frame so the recursion doesn't carry them everywhere ----
    glm::vec3 m_cameraPos{0.0f};
    float     m_splitThreshold = 1.0f;     // from the "LOD Distance" slider
    int       m_triangleBudget = 50000;    // from the "Max Triangles" slider
    bool      m_forceFull      = false;    // true when "Enable LOD" is off

    // --- GPU: ONE dynamic vertex buffer, refilled with glBufferSubData -------
    unsigned int m_vao = 0, m_vbo = 0;
    std::vector<TerrainVertex> m_vertices;
};
