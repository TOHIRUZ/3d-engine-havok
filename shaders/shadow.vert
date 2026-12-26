#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec3 inPosition;

void main() {
    gl_Position = frame.sunViewProjection * instances[gl_InstanceIndex].model * vec4(inPosition, 1.0);
}
