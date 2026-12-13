// =============================================================================
//  TerrainGrid.cpp   -  Owner: Role B
//
//  Turns the heightmap into the terrain the rest of the program draws and culls:
//    1. heights in world units
//    2. a surface normal at every grid point  (central differences, for lighting)
//    3. one chunk per 128 x 128 quads, each with a TIGHT bounding box so culling
//       (Role C) can reject it as early as possible
// =============================================================================
#include "terrain/TerrainGrid.h"
#include "terrain/Heightmap.h"

#include <algorithm>   // std::clamp, std::min, std::max

void TerrainGrid::build(const Heightmap& map, float heightScale) {
    m_size        = map.size();
    m_heightScale = heightScale;

    // --- 1. Heights: heightmap value (0..1) times the height scale ----------
    m_heights.resize(m_size * m_size);
    for (int z = 0; z < m_size; ++z)
        for (int x = 0; x < m_size; ++x)
            m_heights[z * m_size + x] = map.value(x, z) * heightScale;

    // --- 2. Normals: central differences (plan Section 4.1) ------------------
    // The surface is y = height(x, z).  Its slopes come from the neighbours two
    // samples apart, so the upward normal is (left-right, 2, back-front) made unit
    // length.  height() clamps at the edges, so the borders need no special case.
    m_normals.resize(m_size * m_size);
    for (int z = 0; z < m_size; ++z) {
        for (int x = 0; x < m_size; ++x) {
            float dx = height(x - 1, z) - height(x + 1, z);   // west  - east
            float dz = height(x, z - 1) - height(x, z + 1);   // north - south
            m_normals[z * m_size + x] = glm::normalize(glm::vec3(dx, 2.0f, dz));
        }
    }

    // --- 3. Chunks and their tight bounding boxes ----------------------------
    // Chunk (gx, gz) owns the 129 x 129 grid points from (gx*128, gz*128).  The
    // box's y range is the REAL min/max height of those points, not 0..heightScale.
    const int n = chunksPerSide();
    m_chunks.resize(n * n);
    for (int gz = 0; gz < n; ++gz) {
        for (int gx = 0; gx < n; ++gx) {
            const int startX = gx * CHUNK_QUADS;
            const int startZ = gz * CHUNK_QUADS;

            float minH =  1e30f;
            float maxH = -1e30f;
            for (int z = 0; z <= CHUNK_QUADS; ++z) {
                for (int x = 0; x <= CHUNK_QUADS; ++x) {
                    float hgt = height(startX + x, startZ + z);
                    minH = std::min(minH, hgt);
                    maxH = std::max(maxH, hgt);
                }
            }

            Chunk& c = m_chunks[gz * n + gx];
            c.gx = gx;
            c.gz = gz;
            c.boxMin = glm::vec3((float)startX,                minH, (float)startZ);
            c.boxMax = glm::vec3((float)(startX + CHUNK_QUADS), maxH, (float)(startZ + CHUNK_QUADS));
        }
    }
}

float TerrainGrid::height(int x, int z) const {
    x = std::clamp(x, 0, m_size - 1);
    z = std::clamp(z, 0, m_size - 1);
    return m_heights[z * m_size + x];
}

glm::vec3 TerrainGrid::position(int x, int z) const {
    return glm::vec3((float)x, height(x, z), (float)z);
}

glm::vec3 TerrainGrid::normal(int x, int z) const {
    x = std::clamp(x, 0, m_size - 1);
    z = std::clamp(z, 0, m_size - 1);
    return m_normals[z * m_size + x];
}

std::vector<Chunk*> TerrainGrid::allChunks() {
    std::vector<Chunk*> list;
    list.reserve(m_chunks.size());
    for (Chunk& c : m_chunks)
        list.push_back(&c);
    return list;
}
