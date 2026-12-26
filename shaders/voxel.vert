#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 2) in vec2 inUv;

layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec2 outUv;
layout(location = 2) flat out uint outInstance;
layout(location = 3) flat out uint outAxis;

layout(push_constant) uniform Push {
    layout(offset = 8) uint axis;
} push;

// Looks at the renewed voxel grid along one axis.
void main() {
    vec4 grid = frame.voxelGrids[frame.voxelUpdate.x];
    vec4 world = instances[gl_InstanceIndex].model * vec4(inPosition, 1.0);
    vec3 local = (world.xyz - grid.xyz) / (grid.w * 128.0);
    vec3 turned = push.axis == 0u ? local.yzx : push.axis == 1u ? local.zxy : local.xyz;
    outWorldPosition = world.xyz;
    outUv = inUv;
    outInstance = gl_InstanceIndex;
    outAxis = push.axis;
    gl_Position = vec4(turned.xy * 2.0 - 1.0, turned.z, 1.0);
}
