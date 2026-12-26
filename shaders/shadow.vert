#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec3 inPosition;

layout(push_constant) uniform Push {
    layout(offset = 8) uint cascade;
} push;

void main() {
    gl_Position = frame.shadowViewProjections[push.cascade] * instances[gl_InstanceIndex].model * vec4(inPosition, 1.0);
}
