#pragma once
// =============================================================================
//  GpuRoamLOD  -  ROAM with the splitting done on the GPU.   Owner: Role C
//                 (an experiment, to compare with Role B's CPU RoamLOD)
//
//  Why: the CPU ROAM spends its frame time re-splitting the tree and uploading
//  the whole mesh every frame.  Here the CPU only uploads 2 root triangles per
//  visible chunk; the GPU does the rest, and the mesh never leaves the GPU.
//
//  How (OpenGL 3.3, so no tessellation or compute shaders):
//    build()   once:  heights, normals and a precomputed "saturated" error and
//                     radius per grid point go into two float textures.
//    update()  every frame: ~14 passes.  Each pass draws the triangle list as
//                     points; a geometry shader splits each triangle in two or
//                     keeps it, and transform feedback writes the result into
//                     the other buffer (ping-pong).
//    draw()    one draw call: a geometry shader turns each stored triangle
//                     into a real one and Role A's terrain.frag colours it.
//
//  No cracks without neighbour links: the split rule uses saturated errors
//  (Lindstrom & Pascucci 2001), so a vertex is only ever used when every vertex
//  it depends on is too.  See shaders/roam_gpu_split.geom.
// =============================================================================
#include <vector>
#include "lod/TerrainLOD.h"

class GpuRoamLOD : public TerrainLOD {
public:
    // (No destructor: like the other LOD classes, GPU objects are freed when the
    //  OpenGL context is destroyed at exit.)
    void build(const TerrainGrid& grid) override;
    void update(const Camera& camera, const Settings& settings,
                const std::vector<Chunk*>& visible) override;
    void draw(Shader& shader, const std::vector<Chunk*>& visible, Stats& stats) override;

private:
    void computeSaturatedErrors(const TerrainGrid& grid, std::vector<float>& data);
    bool loadPrograms();
    void release();

    int m_size = 0;            // grid points per side
    int m_chunksPerSide = 0;

    unsigned int m_dataTexture   = 0;   // RGBA32F: height, saturated error, radius
    unsigned int m_normalTexture = 0;   // RGB32F: normal
    unsigned int m_buffers[2] = {0, 0}; // ping-pong triangle lists (3 x ivec2 each)
    unsigned int m_vaos[2]    = {0, 0};
    unsigned int m_queries[2] = {0, 0}; // primitives generated / written
    unsigned int m_splitProgram = 0;
    unsigned int m_drawProgram  = 0;

    int m_current = 0;         // which buffer holds the finished mesh
    int m_triangleCount = 0;
    std::vector<int> m_roots;  // CPU scratch: 2 root triangles per visible chunk
};
