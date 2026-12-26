// The cloud layer. Needs common.glsl.
#include "noise.glsl"

const float CLOUD_HEIGHT = 1600.0;

float cloudThickness(vec2 position, int octaves) {
    vec2 p = position / 1500.0 + frame.time.x * vec2(0.004, 0.0025);
    float sum = 0.0;
    float weight = 0.5;
    for (int i = 0; i < octaves; ++i) {
        sum += weight * noise(p);
        p = mat2(1.6, 1.2, -1.2, 1.6) * p + 11.3;
        weight *= 0.5;
    }
    float amount = frame.time.y;
    return smoothstep(0.78 - 0.55 * amount, 1.05 - 0.4 * amount, sum) * min(amount * 8.0, 1.0);
}

// Fraction of the direct light that clouds let through to a point.
float cloudShadow(vec3 position) {
    if (frame.time.y <= 0.0) {
        return 1.0;
    }
    vec3 toLight = frame.directionToLight.xyz;
    vec2 above = position.xz + toLight.xz / max(toLight.y, 0.15) * CLOUD_HEIGHT;
    return mix(0.2, 1.0, exp(-cloudThickness(above, 4) * 3.0));
}
