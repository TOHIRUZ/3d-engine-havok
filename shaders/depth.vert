#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec3 inPosition;

// Must compute exactly the same position as mesh.vert.
invariant gl_Position;

void main() {
    vec4 world = instances[gl_InstanceIndex].model * vec4(inPosition, 1.0);
    gl_Position = frame.viewProjection * world;
}
