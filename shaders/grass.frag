#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "common.glsl"
#include "lighting.glsl"

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;

layout(location = 0) out vec4 outColor;

void main() {
    vec3 normal = normalize(inNormal);
    vec3 color = shade(inWorldPosition, normal, normal, inColor, 0.0, 0.8, 1.0, 0.5, false);
    outColor = vec4(applyFog(color, inWorldPosition - frame.cameraPositionExposure.xyz, skyCube), 1.0);
}
