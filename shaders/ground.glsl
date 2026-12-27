// The look of the landscape. Needs common.glsl.
#include "noise.glsl"

const int GRASS = 0;
const int SOIL = 1;
const int SAND = 2;
const int ROCK = 3;

struct Ground {
    vec4 cover; // How much of the ground is grass, soil, sand and rock.
    float wet;  // From 0 to 1.
};

// `up` is the vertical part of the normal.
Ground groundAt(vec3 position, float up) {
    float patches = noise(position.xz * 0.06) * 0.6 + noise(position.xz * 0.31) * 0.4;
    float aboveSea = position.y - frame.terrain.z;
    float beach = 1.0 - smoothstep(1.2, 2.6, aboveSea + (patches - 0.5) * 1.6);
    float cliff = 1.0 - smoothstep(0.7, 0.82, up + (patches - 0.5) * 0.12);
    float bare = smoothstep(0.6, 0.76, patches) * 0.85;

    Ground ground;
    ground.cover = vec4((1.0 - bare) * (1.0 - beach) * (1.0 - cliff), bare * (1.0 - beach) * (1.0 - cliff),
                        beach * (1.0 - cliff), cliff);
    ground.wet = 1.0 - smoothstep(0.0, 0.7, aboveSea);
    return ground;
}

// Wet sand and stones are darker.
vec3 wetColor(vec3 color, float wet) { return color * mix(1.0, 0.45, wet); }

// Lighter and darker areas many metres wide.
float groundTint(vec2 position) { return 0.78 + 0.44 * (0.6 * noise(position * 0.045 + 7.0) + 0.4 * noise(position * 0.17 + 40.0)); }

// The color from far away, without details.
vec3 averageGroundColor(Ground ground, vec2 position) {
    vec3 color = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        color += ground.cover[i] * frame.groundColors[i].rgb;
    }
    return wetColor(color, ground.wet) * groundTint(position);
}
