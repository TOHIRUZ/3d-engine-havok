#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;

layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec3 outNormal;
layout(location = 2) flat out vec4 outBaseColorRoughness;
layout(location = 3) flat out vec2 outMetallicGrid;

void main() {
    Instance instance = instances[gl_InstanceIndex];
    vec4 world = instance.model * vec4(inPosition, 1.0);
    mat3 basis = mat3(instance.model);
    // Inverse transpose of a rotation times a scale, without inverting the matrix.
    vec3 scaleSquared = vec3(dot(basis[0], basis[0]), dot(basis[1], basis[1]), dot(basis[2], basis[2]));

    outWorldPosition = world.xyz;
    outNormal = basis * (inNormal / scaleSquared);
    outBaseColorRoughness = instance.baseColorRoughness;
    outMetallicGrid = instance.metallicGrid.xy;
    gl_Position = frame.viewProjection * world;
}
