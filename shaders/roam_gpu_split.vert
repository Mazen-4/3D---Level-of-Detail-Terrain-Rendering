// =============================================================================
//  roam_gpu_split.vert  -  GPU ROAM, refinement pass (Role C, experiment)
//  One "vertex" = one whole triangle: its three grid corners (apex, left, right).
//  Passed straight on to the geometry shader, which decides whether to split it.
// =============================================================================
#version 330 core

layout(location = 0) in ivec2 aApex;
layout(location = 1) in ivec2 aLeft;
layout(location = 2) in ivec2 aRight;

flat out ivec2 vApex;
flat out ivec2 vLeft;
flat out ivec2 vRight;

void main() {
    vApex  = aApex;
    vLeft  = aLeft;
    vRight = aRight;
}
