#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "textures.glsl"

layout(location = 0) in vec2 inUv;
layout(location = 1) flat in uint inInstance;

void main() {
    Instance instance = instances[inInstance];
    if (instance.baseColor.a * sampleMaterial(instance.textures.x, inUv).a < instance.surface.w) {
        discard;
    }
}
