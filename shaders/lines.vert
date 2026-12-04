// =============================================================================
//  lines.vert  -  Owner: Role C
//  Flat-coloured geometry: occlusion-query boxes and debug lines.
//  world = uOffset + aPosition * uScale
//    - boxes: aPosition is a unit cube (0..1), uOffset = boxMin, uScale = boxMax - boxMin
//    - lines: aPosition is already in world space, uOffset = 0, uScale = 1
// =============================================================================
#version 330 core

layout(location = 0) in vec3 aPosition;

uniform mat4 uViewProj;
uniform vec3 uOffset;
uniform vec3 uScale;

void main() {
    gl_Position = uViewProj * vec4(uOffset + aPosition * uScale, 1.0);
}
