#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) out vec3 outWorldPosition;

// A flat sea that reaches the horizon around the camera; the waves are in the fragment shader.
void main() {
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(-1, 1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(1, -1));
    vec2 position = frame.cameraPositionExposure.xz + CORNERS[gl_VertexIndex] * 20000.0;
    outWorldPosition = vec3(position.x, frame.terrain.z, position.y);
    gl_Position = frame.viewProjection * vec4(outWorldPosition, 1.0);
}
