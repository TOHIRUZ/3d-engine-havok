#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 2) in vec2 inUv;

layout(location = 0) out vec2 outUv;
layout(location = 1) flat out uint outInstance;

layout(push_constant) uniform Push {
    layout(offset = 8) uint cascade;
} push;

void main() {
    outUv = inUv;
    outInstance = gl_InstanceIndex;
    gl_Position = frame.shadowViewProjections[push.cascade] * instances[gl_InstanceIndex].model * vec4(inPosition, 1.0);
}
