// Heights of engine/world/Terrain.h. Needs common.glsl.
layout(set = 0, binding = 7, std430) readonly buffer TerrainHeights {
    float terrainHeights[];
};

float terrainSample(ivec2 cell) {
    int samples = int(frame.terrain.x);
    cell = clamp(cell, ivec2(0), ivec2(samples - 1));
    return terrainHeights[cell.y * samples + cell.x];
}

// Follows the same triangles as the mesh. Far below everything when there is no landscape.
float terrainHeight(vec2 position) {
    if (frame.terrain.x == 0.0) {
        return -1000.0;
    }
    // Beyond the edge the sea bed falls away.
    vec2 outside = max(abs(position) - (frame.terrain.x - 1.0) * 0.5 * frame.terrain.y, 0.0);
    float drop = 0.4 * (outside.x + outside.y);
    vec2 p = position / frame.terrain.y + (frame.terrain.x - 1.0) * 0.5;
    ivec2 cell = ivec2(floor(p));
    vec2 f = p - vec2(cell);
    float h00 = terrainSample(cell);
    float h11 = terrainSample(cell + 1);
    if (f.x > f.y) {
        float h10 = terrainSample(cell + ivec2(1, 0));
        return h00 + (h10 - h00) * f.x + (h11 - h10) * f.y - drop;
    }
    float h01 = terrainSample(cell + ivec2(0, 1));
    return h00 + (h01 - h00) * f.y + (h11 - h01) * f.x - drop;
}

vec3 terrainNormal(vec2 position) {
    float d = frame.terrain.y;
    return normalize(vec3(terrainHeight(position - vec2(d, 0)) - terrainHeight(position + vec2(d, 0)), 2.0 * d,
                          terrainHeight(position - vec2(0, d)) - terrainHeight(position + vec2(0, d))));
}
