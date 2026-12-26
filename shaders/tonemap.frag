#version 460

layout(set = 0, binding = 3) uniform sampler2D hdrScene;

layout(push_constant) uniform Push {
    float exposure;
    uint encodeSrgb; // Set when the swapchain format does not convert to sRGB by itself.
} push;

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

// ACES filmic curve, fitted by Krzysztof Narkowicz.
vec3 acesFilmic(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec3 color = acesFilmic(texture(hdrScene, inNdc * 0.5 + 0.5).rgb * push.exposure);
    if (push.encodeSrgb != 0u) {
        color = mix(1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, color * 12.92, lessThanEqual(color, vec3(0.0031308)));
    }
    outColor = vec4(color, 1.0);
}
