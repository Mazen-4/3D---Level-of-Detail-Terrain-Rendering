#pragma once
// =============================================================================
//  OcclusionCuller  -  removes chunks hidden behind mountains (plan Section 4.5, Fig. 7).
//
//  Owner: Role C.
//
//  The idea: after drawing the terrain, draw each chunk's bounding box
//  invisibly inside an OpenGL "occlusion query".  The GPU tells us if ANY pixel
//  of the box passed the depth test.  The CPU never waits for that answer: the
//  GPU usually runs a few frames behind, so each chunk keeps its LATEST known
//  answer, and a chunk gets a new query only once its previous answer is back.
// =============================================================================
#include <vector>
#include "terrain/Chunk.h"
#include "core/Shader.h"

class Camera;
class TerrainGrid;

class OcclusionCuller {
public:
    // Once at start-up: create one query object per chunk, box geometry, shader.
    void init(const TerrainGrid& grid);

    // Every frame, BEFORE drawing: copy the latest answers into chunk->occludedLastFrame
    // and return only the chunks that are not occluded.
    // main.cpp counts how many were removed for stats.chunksOccluded.
    std::vector<Chunk*> cull(const std::vector<Chunk*>& chunks);

    // Every frame, AFTER drawing the terrain: collect the answers that are ready,
    // then draw a box inside a new query for every chunk that isn't still waiting.
    void issueQueries(const std::vector<Chunk*>& chunks, const Camera& camera);

private:
    int index(const Chunk& c) const { return c.gz * m_perSide + c.gx; }

    int m_perSide = 0;                    // chunks per side of the grid (8 for a 1025 map)
    std::vector<unsigned> m_queries;      // one GL query object per chunk, index = gz * perSide + gx
    std::vector<bool>     m_pending;      // true = query sent, answer not read yet
    std::vector<bool>     m_occluded;     // latest answer: true = box was fully hidden
    std::vector<bool>     m_cameraInside; // camera is in (or next to) this chunk: always visible
    unsigned m_vao = 0, m_vbo = 0, m_ebo = 0;   // unit cube (0..1) for the boxes
    Shader   m_shader;                    // shaders/lines.*
};
