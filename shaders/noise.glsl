#ifndef NOISE_GLSL
#define NOISE_GLSL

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

#endif
