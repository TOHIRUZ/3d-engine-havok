// Must match FrameUniforms and InstanceData in engine/renderer/Renderer.cpp.
const int CASCADES = 4;

layout(set = 0, binding = 0, std140) uniform Frame {
    mat4 viewProjection;
    mat4 shadowViewProjections[CASCADES];
    vec4 shadowTexelSizes;       // World size of a texel in each cascade.
    vec4 cameraPositionExposure;
    vec4 cameraRight;            // Scaled so that ndc.x * right + ndc.y * down + forward is the view ray.
    vec4 cameraDown;
    vec4 cameraForward;
    vec4 directionToLight;       // The sun or the moon, whichever casts shadows; w: height scale of the haze.
    vec4 lightIlluminanceFog;    // At the ground; w: fraction of light lost to fog per metre.
    vec4 directionToSun;
    vec4 sunIlluminance;         // Outside the atmosphere.
    vec4 directionToMoon;
    vec4 moonIlluminance;
    vec4 voxelGrids[4];          // Lowest corner and voxel size, see voxels.glsl.
    vec4 previousVoxelGrids[4];
    uvec4 voxelUpdate;           // Renewed grid, whether global illumination is on, whether it has a past.
    mat4 previousViewProjection;
    vec4 viewRect;               // Offset and size of the scene in the window, in pixels.
    uvec4 frameIndex;
    vec4 terrain;                // Samples per side or zero, their spacing, sea level, amount of grass.
    vec4 time;                   // Seconds since the start, amount of clouds.
    uvec4 groundMaps[4];         // Textures of grass, soil, sand and rock, see MapSet; w: depth of the relief.
    vec4 groundColors[4];        // Their average colors; w: metres after which they repeat.
} frame;

const uint ALPHA_OPAQUE = 0u;
const uint ALPHA_MASK = 1u;
const uint ALPHA_BLEND = 2u;

struct Instance {
    mat4 model;
    vec4 baseColor;
    vec4 emissiveNormalScale;
    vec4 surface;   // Roughness, metallic, occlusion strength, alpha cutoff.
    uvec4 textures; // Base color, normal, metallic-roughness, emissive.
    uvec4 more;     // Occlusion texture, flags, alpha mode, size and depth of projected textures.
};

const uint FLAG_GRID = 1u;
const uint FLAG_TERRAIN = 2u;
const uint FLAG_FOLIAGE = 4u;
const uint FLAG_PROJECTED = 8u;

layout(set = 0, binding = 1, std430) readonly buffer Instances {
    Instance instances[];
};

// Every pass draws only what it can see, so its instances are looked up in a list.
layout(set = 0, binding = 8, std430) readonly buffer VisibleInstances {
    uint visibleInstances[];
};
#define INSTANCE_INDEX visibleInstances[gl_InstanceIndex]

// Leaves tremble in the wind.
vec3 windOffset(vec3 world) {
    float phase = dot(world, vec3(1.3, 0.7, 1.1));
    float gust = 0.5 + 0.5 * sin(frame.time.x * 0.7 + dot(world.xz, vec2(0.05, 0.03)));
    return vec3(sin(frame.time.x * 2.1 + phase), 0.4 * sin(frame.time.x * 2.7 + phase * 1.7), cos(frame.time.x * 1.9 + phase)) *
           (0.02 + 0.05 * gust);
}
