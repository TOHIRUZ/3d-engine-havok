#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// The depth pass has drawn the same triangles before.
invariant gl_Position;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inTangent;

layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec4 outTangent;
layout(location = 3) out vec2 outUv;
layout(location = 4) flat out uint outInstance;

void main() {
    Instance instance = instances[INSTANCE_INDEX];
    vec4 world = instance.model * vec4(inPosition, 1.0);
    if ((instance.more.y & FLAG_FOLIAGE) != 0u) {
        world.xyz += windOffset(world.xyz);
    }
    mat3 basis = mat3(instance.model);
    // Inverse transpose of a rotation times a scale, without inverting the matrix.
    vec3 scaleSquared = vec3(dot(basis[0], basis[0]), dot(basis[1], basis[1]), dot(basis[2], basis[2]));

    outWorldPosition = world.xyz;
    // Normalized here because interpolation weighs longer vectors more.
    outNormal = normalize(basis * (inNormal / scaleSquared));
    vec3 tangent = basis * inTangent.xyz;
    outTangent = vec4(tangent / max(length(tangent), 1e-8), inTangent.w);
    outUv = inUv;
    outInstance = INSTANCE_INDEX;
    gl_Position = frame.viewProjection * world;
}
