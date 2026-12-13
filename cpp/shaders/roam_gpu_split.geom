// =============================================================================
//  roam_gpu_split.geom  -  GPU ROAM, refinement pass (Role C, experiment)
//
//  For every triangle: split it in two at the middle M of its long edge, or keep
//  it.  The output is captured with transform feedback and fed into the next
//  pass, so after ~14 passes every triangle is as fine as the rule asks.
//
//  Split rule (Lindstrom & Pascucci 2001):   e(M) > t * (distance(camera, M) - r(M))
//    e(M) = height error at M, "saturated": never smaller than the error of any
//           vertex that depends on M (precomputed on the CPU)
//    r(M) = radius around M that holds every vertex that depends on M
//  Saturation makes the rule nested: if a vertex splits, so does every vertex it
//  depends on.  So each triangle can decide on its own and the mesh still has no
//  cracks, with no neighbour links (which a GPU pass couldn't follow anyway).
// =============================================================================
#version 330 core

layout(points) in;
layout(points, max_vertices = 2) out;

flat in ivec2 vApex[];
flat in ivec2 vLeft[];
flat in ivec2 vRight[];

flat out ivec2 tfApex;    // captured by transform feedback
flat out ivec2 tfLeft;
flat out ivec2 tfRight;

uniform sampler2D uData;       // per grid point: r = height, g = saturated error, b = radius
uniform vec3      uCameraPos;
uniform float     uThreshold;  // t

void emitTriangle(ivec2 apex, ivec2 left, ivec2 right) {
    tfApex  = apex;
    tfLeft  = left;
    tfRight = right;
    EmitVertex();
    EndPrimitive();
}

void main() {
    ivec2 apex = vApex[0], left = vLeft[0], right = vRight[0];

    // Long edge already joins two neighbouring grid points: finest possible.
    ivec2 span = abs(left - right);
    if (max(span.x, span.y) <= 1) {
        emitTriangle(apex, left, right);
        return;
    }

    ivec2 m      = (left + right) / 2;
    vec4  data   = texelFetch(uData, m, 0);
    vec3  mWorld = vec3(float(m.x), data.r, float(m.y));
    float dist   = max(length(uCameraPos - mWorld) - data.b, 1.0);

    if (data.g > uThreshold * dist) {
        emitTriangle(m, apex, left);    // same child order as the CPU RoamLOD
        emitTriangle(m, right, apex);
    } else {
        emitTriangle(apex, left, right);
    }
}
