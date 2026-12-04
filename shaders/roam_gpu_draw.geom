// =============================================================================
//  roam_gpu_draw.geom  -  GPU ROAM, drawing (Role C, experiment)
//  Turns each stored triangle (three grid corners) into a real triangle, reading
//  heights and normals from textures, and hands it to Role A's terrain.frag
//  with the same outputs terrain.vert gives it.  (Vertex shader: roam_gpu_split.vert.)
// =============================================================================
#version 330 core

layout(points) in;
layout(triangle_strip, max_vertices = 3) out;

flat in ivec2 vApex[];
flat in ivec2 vLeft[];
flat in ivec2 vRight[];

uniform sampler2D uData;      // r = height
uniform sampler2D uNormals;   // xyz = surface normal
uniform mat4      uViewProj;

out vec3 vWorldPos;           // the inputs of terrain.frag
out vec3 vNormal;

void emitCorner(ivec2 g) {
    vec3 p      = vec3(float(g.x), texelFetch(uData, g, 0).r, float(g.y));
    vWorldPos   = p;
    vNormal     = texelFetch(uNormals, g, 0).xyz;
    gl_Position = uViewProj * vec4(p, 1.0);
    EmitVertex();
}

void main() {
    emitCorner(vApex[0]);
    emitCorner(vLeft[0]);
    emitCorner(vRight[0]);
    EndPrimitive();
}
