// Noise and the look of the landscape. Needs common.glsl.
float hash(vec2 cell) {
    uvec2 q = uvec2(ivec2(cell));
    uint h = q.x * 1597334677u ^ q.y * 3812015801u;
    h = (h ^ h >> 16) * 0x45d9f3bu;
    h ^= h >> 16;
    return float(h & 0xffffffu) / 16777215.0;
}

float noise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = p - cell;
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(cell), hash(cell + vec2(1, 0)), f.x), mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1, 1)), f.x), f.y);
}

// Two layers at different angles, so that the grid of the noise does not show.
float roughNoise(vec2 p) {
    return 0.55 * noise(mat2(0.8, 0.6, -0.6, 0.8) * p) + 0.45 * noise(mat2(0.6, -0.8, 0.8, 0.6) * p * 2.37 + 19.7);
}

struct Ground {
    vec3 color;
    float roughness;
    float grass; // How much of the ground grass covers, from 0 to 1.
    float bumps;
};

// `up` is the vertical part of the normal.
Ground groundAt(vec3 position, float up) {
    float patches = noise(position.xz * 0.06) * 0.6 + noise(position.xz * 0.31) * 0.4;
    float aboveSea = position.y - frame.terrain.z;
    float beach = 1.0 - smoothstep(1.2, 2.6, aboveSea + (patches - 0.5) * 1.6);
    float cliff = 1.0 - smoothstep(0.7, 0.82, up + (patches - 0.5) * 0.12);
    float bare = smoothstep(0.62, 0.78, patches) * 0.7;

    vec3 grass = mix(vec3(0.055, 0.085, 0.02), vec3(0.13, 0.14, 0.035), noise(position.xz * 0.11 + 40.0));
    vec3 soil = vec3(0.16, 0.115, 0.07);
    vec3 sand = vec3(0.46, 0.38, 0.26);
    vec3 rock = mix(vec3(0.17, 0.16, 0.15), vec3(0.3, 0.28, 0.25), noise(vec2(position.x + position.z, position.y * 3.0) * 0.4));

    Ground ground;
    ground.color = mix(grass, soil, bare);
    ground.color = mix(ground.color, sand * mix(0.45, 1.0, smoothstep(0.0, 0.7, aboveSea)), beach); // Wet at the water.
    ground.color = mix(ground.color, rock, cliff);
    ground.grass = (1.0 - bare) * (1.0 - beach) * (1.0 - cliff);
    ground.roughness = mix(0.95, mix(0.35, 0.9, smoothstep(0.0, 0.5, aboveSea)), beach * (1.0 - cliff));
    ground.bumps = mix(mix(0.5, 0.18, beach), 1.4, cliff);
    return ground;
}
