#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "terrain.glsl"
#include "ground.glsl"

layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec3 outColor;

// Must match recordGrass() in engine/renderer/Renderer.cpp.
const int TILES = 8;
const int CLUMPS = 25; // Along the side of a tile.
const float TILE_SIZE = 10.0;
const int BLADE_VERTICES = 9;
const float FARTHEST = 38.0;

// Every instance is a clump of blades that grows at a fixed place in the world, so nothing has
// to be stored for them.
void main() {
    gl_Position = vec4(0.0, 0.0, -1.0, 1.0); // Outside of the view.
    outWorldPosition = vec3(0.0);
    outNormal = vec3(0.0, 1.0, 0.0);
    outColor = vec3(0.0);

    int tile = gl_InstanceIndex / (CLUMPS * CLUMPS);
    int clump = gl_InstanceIndex % (CLUMPS * CLUMPS);
    vec3 camera = frame.cameraPositionExposure.xyz;
    vec2 cell = (floor(camera.xz / TILE_SIZE) + vec2(tile % TILES, tile / TILES) - float(TILES / 2)) * float(CLUMPS) +
                vec2(clump % CLUMPS, clump / CLUMPS);
    int blade = gl_VertexIndex / BLADE_VERTICES;
    vec2 seed = cell * 4.0 + vec2(blade & 1, blade >> 1);
    vec2 random = vec2(hash(seed), hash(seed + 7919.0));
    vec2 root = (cell + vec2(blade & 1, blade >> 1) * 0.5 + random * 0.5) * TILE_SIZE / float(CLUMPS);
    float away = distance(root, camera.xz);
    if (away > FARTHEST) {
        return;
    }
    float ground = terrainHeight(root);
    vec3 normal = terrainNormal(root);
    vec3 position = vec3(root.x, ground, root.y);
    Ground look = groundAt(position, normal.y);
    float chance = hash(seed + 104729.0);
    if (chance > look.grass * frame.terrain.w) {
        return;
    }

    // Two quads and a tip.
    const vec2 SHAPE[9] = vec2[](vec2(-1, 0), vec2(1, 0), vec2(-0.7, 0.5), vec2(-0.7, 0.5), vec2(1, 0), vec2(0.7, 0.5),
                                 vec2(-0.7, 0.5), vec2(0.7, 0.5), vec2(0, 1));
    vec2 shape = SHAPE[gl_VertexIndex % BLADE_VERTICES];
    float height = mix(0.22, 0.6, random.x * random.x + 0.3 * noise(root * 0.4)) * smoothstep(FARTHEST, FARTHEST * 0.6, away);
    float angle = random.y * 6.2831853;
    vec2 side = vec2(cos(angle), sin(angle));
    vec2 lean = vec2(-side.y, side.x) * (0.15 + 0.35 * random.x);
    float gust = noise(root * 0.15 - frame.time.x * vec2(1.1, 0.7));
    lean += vec2(0.8, 0.5) * (gust * 0.7 + 0.12 * sin(frame.time.x * 5.0 + random.y * 20.0)) * 0.5;
    // Far blades are wider, so that fewer of them still cover the ground.
    float width = 0.012 + 0.0009 * away;
    position.xz += side * shape.x * width + lean * height * shape.y * shape.y;
    position.y += height * shape.y;

    outWorldPosition = position;
    // Lit like the ground, with a little variation between blades.
    outNormal = normalize(normal + 0.35 * vec3(lean.x, 0.0, lean.y));
    outColor = look.color * mix(0.55, 1.9, shape.y) * mix(0.8, 1.25, chance / max(look.grass, 0.01));
    gl_Position = frame.viewProjection * vec4(position, 1.0);
}
