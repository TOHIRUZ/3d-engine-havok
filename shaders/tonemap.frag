#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(set = 0, binding = 3) uniform sampler2D hdrScene;
layout(set = 0, binding = 6) uniform sampler2D bloom;

layout(push_constant) uniform Push {
    float exposure;
    uint encodeSrgb; // Set when the swapchain format does not convert to sRGB by itself.
} push;

layout(location = 0) out vec4 outColor;

// ACES filmic curve, fitted by Krzysztof Narkowicz.
vec3 acesFilmic(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec3 color = texelFetch(hdrScene, ivec2(gl_FragCoord.xy), 0).rgb;
    // The bloom image is half as large and starts at the corner of the view.
    vec2 position = clamp((gl_FragCoord.xy - frame.viewRect.xy) * 0.5, vec2(0.5), ceil(frame.viewRect.zw * 0.5) - 0.5);
    color = mix(color, textureLod(bloom, position / vec2(textureSize(bloom, 0)), 0.0).rgb, 0.07);
    color = acesFilmic(color * push.exposure);
    if (push.encodeSrgb != 0u) {
        color = mix(1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, color * 12.92, lessThanEqual(color, vec3(0.0031308)));
    }
    outColor = vec4(color, 1.0);
}
