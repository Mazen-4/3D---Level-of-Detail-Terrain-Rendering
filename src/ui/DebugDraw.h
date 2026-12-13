#pragma once
// =============================================================================
//  DebugDraw  -  draws helper lines on top of the terrain:
//                chunk bounding boxes (grey = frustum-culled, dark grey = occluded)
//                and the frozen culling camera's frustum.
//
//  Owner: Role C.   Uses shaders/lines.vert + shaders/lines.frag (also Role C).
// =============================================================================
#include <vector>
#include <glm/glm.hpp>
#include "core/Shader.h"

class Camera;
class TerrainGrid;
struct Settings;

class DebugDraw {
public:
    void init();

    // cullCamera = the (maybe frozen) camera used for culling, drawn as lines.
    // viewCamera = the camera we are actually looking through.
    void draw(const Settings& settings, const TerrainGrid& grid,
              const Camera& cullCamera, const Camera& viewCamera);

private:
    // Adds the 12 edges of a box (given by its 8 corners) to 'out'.
    // Corner i has bit 0 = +x, bit 1 = +y, bit 2 = +z.
    static void addBoxEdges(const glm::vec3 corners[8], std::vector<glm::vec3>& out);

    Shader   m_shader;
    unsigned m_vao = 0, m_vbo = 0;   // dynamic line buffer, refilled every frame
};
