// =============================================================================
//  lines.frag  -  Owner: Role C
//  One flat colour for everything drawn with lines.vert.
// =============================================================================
#version 330 core

uniform vec3 uColour;

out vec4 fragColour;

void main() {
    fragColour = vec4(uColour, 1.0);
}
