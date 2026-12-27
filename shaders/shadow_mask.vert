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
    outInstance = INSTANCE_INDEX;
    Instance instance = instances[INSTANCE_INDEX];
    vec4 world = instance.model * vec4(inPosition, 1.0);
    if ((instance.more.y & FLAG_FOLIAGE) != 0u) {
        world.xyz += windOffset(world.xyz);
    }
    gl_Position = frame.shadowViewProjections[push.cascade] * world;
}
